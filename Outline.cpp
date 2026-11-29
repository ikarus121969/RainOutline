#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "Settings.h"

namespace fs = std::filesystem;

struct NameOrder {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

static bool equal(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

static std::wstring trim(const std::wstring& text) {
    const auto first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    return text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
}

static std::wstring decode(const std::string& bytes, UINT page, DWORD flags = 0) {
    const auto size = MultiByteToWideChar(page, flags, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    std::wstring text(size, L'\0');
    if (size) MultiByteToWideChar(page, flags, bytes.data(), static_cast<int>(bytes.size()), text.data(), size);
    return text;
}

static bool readFile(const fs::path& path, std::wstring& text) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    std::string bytes((std::istreambuf_iterator<char>(input)), {});
    if (bytes.starts_with("\xef\xbb\xbf")) {
        text = decode(bytes.substr(3), CP_UTF8);
    } else if (bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff")) {
        const bool bigEndian = static_cast<unsigned char>(bytes[0]) == 0xfe;
        for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
            const auto low = static_cast<unsigned char>(bytes[i + bigEndian]);
            const auto high = static_cast<unsigned char>(bytes[i + !bigEndian]);
            text.push_back(static_cast<wchar_t>(low | (high << 8)));
        }
    } else {
        text = decode(bytes, CP_UTF8, MB_ERR_INVALID_CHARS);
        if (text.empty() && !bytes.empty()) text = decode(bytes, CP_ACP);
    }
    return !input.bad();
}

struct Source {
    fs::path path;
    int line;
};

struct Section {
    std::wstring name;
    Source source;
    std::wstring measure;
    std::wstring meter;
    bool hasLuaScript = false;
};

using Entries = std::multimap<std::wstring, Source, NameOrder>;
using Groups = std::map<std::wstring, Entries, NameOrder>;

struct InterfaceText {
    const wchar_t *show, *update, *settings, *about, *dialogTitle, *grouping, *groupMeasures, *groupMeters, *cancel;
    const wchar_t *saveError, *openFile, *variables, *luaScripts, *warnings, *readError;
    const wchar_t *unresolved, *unreadable, *cycle;
};

static constexpr InterfaceText english{
    L"Show Outline", L"Refresh Outline", L"Settings", L"About", L"RainOutline – Settings",
    L"Grouping", L"Group measures by type", L"Group meters by type", L"Cancel",
    L"Could not save the settings.", L"Open a Rainmeter INI or INC file", L"Variables",
    L"Lua Scripts", L"Include warnings", L"Could not read the outline.",
    L"Unresolved include: ", L"Could not read include: ", L"Circular include: "
};
static constexpr InterfaceText german{
    L"Übersicht anzeigen", L"Übersicht aktualisieren", L"Einstellungen", L"Über", L"RainOutline – Einstellungen",
    L"Gruppierung", L"Measures nach Typ gruppieren", L"Meter nach Typ gruppieren", L"Abbrechen",
    L"Die Einstellungen konnten nicht gespeichert werden.", L"Eine Rainmeter-INI oder -INC öffnen", L"Variablen",
    L"Lua-Skripte", L"Include-Hinweise", L"Die Übersicht konnte nicht gelesen werden.",
    L"Include nicht aufgelöst: ", L"Include nicht lesbar: ", L"Zyklisches Include: "
};
static const InterfaceText* ui = &english;
static constexpr wchar_t pluginName[] = L"RainOutline";
static constexpr wchar_t pluginVersion[] = L"1.0.7";

class Outline {
public:
    Entries variables;
    Groups measures;
    Groups weatherComMeasures;
    Entries luaScripts;
    Groups meters;
    Entries warnings;

    Outline(const fs::path& skin, const std::wstring& text)
        : skinDirectory(skin.parent_path()), rootFile(skin) {
        for (auto dir = skinDirectory; dir != dir.root_path(); dir = dir.parent_path()) {
            if (equal(dir.parent_path().filename().wstring(), L"Skins")) {
                resources = dir / L"@Resources";
                break;
            }
            std::error_code error;
            if (resources.empty() && fs::is_directory(dir / L"@Resources", error)) resources = dir / L"@Resources";
        }
        scan(skin, text, nullptr);
    }

private:
    fs::path skinDirectory;
    fs::path rootFile;
    fs::path resources;
    std::set<std::wstring, NameOrder> active;
    std::map<std::wstring, std::wstring, NameOrder> variableValues;

    static std::wstring unquote(const std::wstring& value) {
        if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
            return value.substr(1, value.size() - 2);
        return value;
    }

    std::optional<std::wstring> expandIncludeVariables(const std::wstring& input, unsigned depth = 0) const {
        if (depth >= 32) return std::nullopt;
        std::wstring result;
        for (size_t start = 0; start < input.size();) {
            if (input.compare(start, 2, L"[&") == 0 || input.compare(start, 2, L"[$") == 0)
                return std::nullopt;
            const bool nested = input.compare(start, 2, L"[#") == 0;
            if (!nested && input[start] != L'#') {
                result += input[start++];
                continue;
            }
            const auto nameStart = start + (nested ? 2 : 1);
            auto end = input.find(L'#', nameStart);
            if (nested) {
                unsigned brackets = 1;
                for (end = nameStart; end < input.size(); ++end) {
                    if (input[end] == L'[') ++brackets;
                    if (input[end] == L']' && --brackets == 0) break;
                }
            }
            if (end >= input.size()) return std::nullopt;

            const auto name = expandIncludeVariables(input.substr(nameStart, end - nameStart), depth + 1);
            if (!name || name->empty()) return std::nullopt;
            if (equal(*name, L"@") && !resources.empty()) {
                result += resources.wstring() + L"\\";
            } else if (equal(*name, L"CURRENTPATH")) {
                result += skinDirectory.wstring() + L"\\";
            } else {
                const auto variable = variableValues.find(*name);
                if (variable == variableValues.end()) return std::nullopt;
                const auto replacement = expandIncludeVariables(unquote(variable->second), depth + 1);
                if (!replacement) return std::nullopt;
                result += *replacement;
            }
            if (result.size() > 32767) return std::nullopt;
            start = end + 1;
        }
        return result;
    }

    void finish(const Section& section) {
        if (!section.measure.empty()) {
            const std::wstring prefix = L"WeatherComJSON";
            const auto filename = section.source.path.filename().wstring();
            const bool weatherComInclude = section.source.path != rootFile &&
                equal(filename.substr(0, prefix.size()), prefix);
            auto& groups = weatherComInclude ? weatherComMeasures : measures;
            groups[section.measure].emplace(section.name, section.source);
            if (section.hasLuaScript) luaScripts.emplace(section.name, section.source);
        }
        if (!section.meter.empty()) meters[section.meter].emplace(section.name, section.source);
    }

    void include(const fs::path& path, int line, const std::wstring& value, Section* section) {
        const auto original = unquote(value);
        const auto expanded = expandIncludeVariables(original);
        if (!expanded || expanded->empty()) {
            warnings.emplace(ui->unresolved + original, Source{path, line});
            return;
        }
        const auto target = (skinDirectory / *expanded).lexically_normal();
        std::wstring contents;
        if (!readFile(target, contents)) {
            warnings.emplace(ui->unreadable + original, Source{path, line});
            return;
        }
        if (active.contains(target.wstring())) {
            warnings.emplace(ui->cycle + original, Source{path, line});
            return;
        }
        scan(target, contents, section);
    }

    void scan(const fs::path& path, const std::wstring& text, Section* inherited) {
        active.insert(path.wstring());
        Section local{};
        Section* current = inherited;
        std::wistringstream input(text);
        std::wstring line;
        for (int number = 0; std::getline(input, line); ++number) {
            line = trim(line);
            if (line.empty() || line.front() == L';') continue;
            if (line.front() == L'[') {
                const auto end = line.find(L']');
                if (end == std::wstring::npos) continue;
                if (current == &local) finish(local);
                local = {trim(line.substr(1, end - 1)), {path, number}, {}, {}};
                current = &local;
                continue;
            }
            const auto separator = line.find(L'=');
            if (separator == std::wstring::npos) continue;
            const auto key = trim(line.substr(0, separator));
            const auto value = trim(line.substr(separator + 1));
            if (key.size() >= 8 && equal(key.substr(0, 8), L"@Include")) {
                include(path, number, value, current);
            } else if (current && equal(current->name, L"Variables")) {
                variables.emplace(key, Source{path, number});
                variableValues[key] = value;
            } else if (current && equal(key, L"Measure")) {
                current->measure = value;
            } else if (current && equal(key, L"ScriptFile")) {
                const auto script = value.size() >= 2 && value.front() == L'"' && value.back() == L'"'
                    ? trim(value.substr(1, value.size() - 2)) : value;
                current->hasLuaScript = script.size() >= 4 && equal(script.substr(script.size() - 4), L".lua");
            } else if (current && equal(key, L"Meter")) {
                current->meter = value;
            }
        }
        if (current == &local) finish(local);
        active.erase(path.wstring());
    }
};

#ifndef OUTLINE_TEST
// Notepad++ plugin and docking ABI.
struct NppData { HWND window, mainEditor, secondEditor; };
struct FuncItem { wchar_t name[64]; void (*invoke)(); int command; bool checked; void* shortcut; };
struct DockData {
    HWND client;
    const wchar_t* title;
    int id;
    UINT mask;
    HICON icon;
    const wchar_t* info;
    RECT floating;
    int previous;
    const wchar_t* module;
};

constexpr UINT npp = WM_USER + 1000;
constexpr UINT getFullPath = WM_USER + 3001;
constexpr UINT sciGetLength = 2006, sciGetText = 2182, sciGetCodePage = 2137, sciGotoLine = 2024;
constexpr UINT sciEnsureVisible = 2232, sciVisibleFromDocLine = 2220;
constexpr UINT sciLinesOnScreen = 2370, sciSetFirstVisibleLine = 2613;
constexpr UINT_PTR refreshTimer = 1;
static NppData host{};
static HWND panel{}, counts{}, tree{};
static std::vector<Source> locations;
static bool groupMeasures = false, groupMeters = false;
static void showPanel();
static void refresh();
static void showSettings();
static void showAbout();
static FuncItem commands[] = {
    {L"Show Outline", showPanel},
    {L"Refresh Outline", refresh},
    {L"Settings", showSettings},
    {L"About", showAbout}
};

static const InterfaceText* currentLanguage() {
    char language[MAX_PATH]{};
    SendMessageW(host.window, npp + 116, std::size(language), reinterpret_cast<LPARAM>(language));
    const std::string filename = fs::path(language).filename().string();
    return lstrcmpiA(filename.c_str(), "german.xml") == 0 ? &german : &english;
}

static void applyLanguage() {
    ui = currentLanguage();
    const auto menu = reinterpret_cast<HMENU>(SendMessageW(host.window, npp + 25, 0, 0));
    const wchar_t* labels[]{ui->show, ui->update, ui->settings, ui->about};
    static_assert(std::size(labels) == std::size(commands));
    for (size_t index = 0; index < std::size(commands); ++index) {
        auto& command = commands[index];
        wcscpy_s(command.name, labels[index]);
        if (menu && command.command > 0) {
            MENUITEMINFOW item{sizeof(item)};
            item.fMask = MIIM_STRING;
            item.dwTypeData = command.name;
            SetMenuItemInfoW(menu, command.command, FALSE, &item);
        }
    }
    DrawMenuBar(host.window);
}

static HMODULE ownModule() {
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&panel), &module);
    return module;
}

static fs::path settingsPath() {
    std::wstring directory(32768, L'\0');
    SendMessageW(host.window, npp + 46, directory.size(), reinterpret_cast<LPARAM>(directory.data()));
    if (directory.front() == L'\0') return {};
    return fs::path(directory.c_str()) / L"RainmeterOutline.ini";
}

static void loadSettings() {
    const auto path = settingsPath();
    if (path.empty()) return;
    groupMeasures = GetPrivateProfileIntW(L"Outline", L"GroupMeasures", 0, path.c_str()) != 0;
    groupMeters = GetPrivateProfileIntW(L"Outline", L"GroupMeters", 0, path.c_str()) != 0;
}

static INT_PTR CALLBACK settingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM) {
    if (message == WM_INITDIALOG) {
        const auto* language = currentLanguage();
        SetWindowTextW(dialog, language->dialogTitle);
        SetDlgItemTextW(dialog, IDC_GROUPING, language->grouping);
        SetDlgItemTextW(dialog, IDC_GROUP_MEASURES, language->groupMeasures);
        SetDlgItemTextW(dialog, IDC_GROUP_METERS, language->groupMeters);
        SetDlgItemTextW(dialog, IDCANCEL, language->cancel);
        CheckDlgButton(dialog, IDC_GROUP_MEASURES, groupMeasures ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_GROUP_METERS, groupMeters ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wParam) != IDOK) return FALSE;

    const bool measures = IsDlgButtonChecked(dialog, IDC_GROUP_MEASURES) == BST_CHECKED;
    const bool meters = IsDlgButtonChecked(dialog, IDC_GROUP_METERS) == BST_CHECKED;
    const auto path = settingsPath();
    std::wstring options = measures ? L"GroupMeasures=1" : L"GroupMeasures=0";
    options.push_back(L'\0');
    options.append(meters ? L"GroupMeters=1" : L"GroupMeters=0");
    options.push_back(L'\0');
    std::error_code directoryError;
    if (!path.empty()) fs::create_directories(path.parent_path(), directoryError);
    if (path.empty() || directoryError || !WritePrivateProfileSectionW(L"Outline", options.c_str(), path.c_str())) {
        MessageBoxW(dialog, currentLanguage()->saveError, pluginName, MB_OK | MB_ICONERROR);
        return TRUE;
    }
    groupMeasures = measures;
    groupMeters = meters;
    EndDialog(dialog, IDOK);
    return TRUE;
}

static void showAbout() {
    const auto text = std::wstring(pluginName) + L"\nVersion " + pluginVersion;
    MessageBoxW(host.window, text.c_str(), currentLanguage()->about, MB_OK | MB_ICONINFORMATION);
}

static void showSettings() {
    if (DialogBoxParamW(ownModule(), MAKEINTRESOURCEW(IDD_SETTINGS), host.window, settingsProc, 0) == IDOK)
        refresh();
}

static HWND editor() {
    int view = 0;
    SendMessageW(host.window, npp + 4, 0, reinterpret_cast<LPARAM>(&view));
    return view == 1 ? host.secondEditor : host.mainEditor;
}

static HTREEITEM add(HTREEITEM parent, const std::wstring& label, LPARAM data = 0) {
    TVINSERTSTRUCTW item{};
    item.hParent = parent;
    item.hInsertAfter = TVI_LAST;
    item.item.mask = TVIF_TEXT | TVIF_PARAM;
    item.item.pszText = const_cast<wchar_t*>(label.c_str());
    item.item.lParam = data;
    return TreeView_InsertItem(tree, &item);
}

static void addEntries(HTREEITEM branch, const Entries& entries) {
    for (const auto& [name, source] : entries) {
        locations.push_back(source);
        const auto label = entries.count(name) > 1
            ? name + L"  (" + source.path.filename().wstring() + L":" + std::to_wstring(source.line + 1) + L")"
            : name;
        add(branch, label, static_cast<LPARAM>(locations.size()));
    }
}

static void addTypedEntries(HTREEITEM root, const Groups& groups, bool grouped) {
    if (grouped) {
        for (const auto& [type, entries] : groups) addEntries(add(root, type), entries);
        return;
    }
    Entries sorted;
    for (const auto& group : groups) sorted.insert(group.second.begin(), group.second.end());
    addEntries(root, sorted);
}

using BranchStates = std::map<std::vector<std::wstring>, bool>;
static fs::path displayedPath;

static void visitBranches(HTREEITEM branch, std::vector<std::wstring>& ancestry,
                          BranchStates& states, bool restore) {
    for (; branch; branch = TreeView_GetNextSibling(tree, branch)) {
        wchar_t label[1024]{};
        TVITEMW item{};
        item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE;
        item.hItem = branch;
        item.pszText = label;
        item.cchTextMax = static_cast<int>(std::size(label));
        item.stateMask = TVIS_EXPANDED;
        if (!TreeView_GetItem(tree, &item) || item.lParam != 0) continue;
        ancestry.emplace_back(label);
        if (restore) {
            const auto saved = states.find(ancestry);
            if (saved != states.end() && saved->second) TreeView_Expand(tree, branch, TVE_EXPAND);
        } else {
            states[ancestry] = (item.state & TVIS_EXPANDED) != 0;
        }
        visitBranches(TreeView_GetChild(tree, branch), ancestry, states, restore);
        ancestry.pop_back();
    }
}

static size_t countEntries(const Groups& groups) {
    size_t count = 0;
    for (const auto& group : groups) count += group.second.size();
    return count;
}

static void updateCounts(size_t variables, size_t measures, size_t meters) {
    const auto text = std::wstring(ui->variables) + L": " + std::to_wstring(variables) +
        L"\r\nMeasures: " + std::to_wstring(measures) + L"\r\nMeter: " + std::to_wstring(meters);
    SetWindowTextW(counts, text.c_str());
}

static void refresh() {
    if (!tree || !IsWindowVisible(panel)) return;
    SendMessageW(tree, WM_SETREDRAW, FALSE, 0);
    try {
        std::wstring name(32768, L'\0');
        if (!SendMessageW(host.window, getFullPath, name.size(), reinterpret_cast<LPARAM>(name.data())))
            name.clear();
        else name.resize(wcslen(name.c_str()));
        const fs::path path(name);
        BranchStates states;
        std::vector<std::wstring> ancestry;
        if (path == displayedPath)
            visitBranches(TreeView_GetRoot(tree), ancestry, states, false);
        TreeView_DeleteAllItems(tree);
        locations.clear();
        displayedPath = path;
        const auto ext = path.extension().wstring();
        if (!equal(ext, L".ini") && !equal(ext, L".inc")) {
            updateCounts(0, 0, 0);
            add(TVI_ROOT, ui->openFile);
        } else {
            const HWND sci = editor();
            const auto length = SendMessageW(sci, sciGetLength, 0, 0);
            std::string bytes(static_cast<size_t>(length) + 1, '\0');
            SendMessageW(sci, sciGetText, bytes.size(), reinterpret_cast<LPARAM>(bytes.data()));
            bytes.resize(static_cast<size_t>(length));
            const auto codePage = static_cast<UINT>(SendMessageW(sci, sciGetCodePage, 0, 0));
            const Outline outline(path, decode(bytes, codePage));
            updateCounts(outline.variables.size(),
                countEntries(outline.measures) + countEntries(outline.weatherComMeasures), countEntries(outline.meters));
            const auto variables = add(TVI_ROOT, ui->variables);
            const auto measures = add(TVI_ROOT, L"Measures");
            const auto luaScripts = add(TVI_ROOT, ui->luaScripts);
            const auto meters = add(TVI_ROOT, L"Meter");
            addEntries(variables, outline.variables);
            addTypedEntries(measures, outline.measures, groupMeasures);
            if (!outline.weatherComMeasures.empty()) {
                const auto weatherCom = add(measures, L"Measures WeatherCom");
                addTypedEntries(weatherCom, outline.weatherComMeasures, groupMeasures);
            }
            addEntries(luaScripts, outline.luaScripts);
            addTypedEntries(meters, outline.meters, groupMeters);
            for (const auto& [branch, label] : {
                     std::pair{variables, ui->variables}, std::pair{measures, L"Measures"},
                     std::pair{luaScripts, ui->luaScripts}, std::pair{meters, L"Meter"}}) {
                if (!states.contains({label})) TreeView_Expand(tree, branch, TVE_EXPAND);
            }
            if (!outline.warnings.empty()) addEntries(add(TVI_ROOT, ui->warnings), outline.warnings);
            visitBranches(TreeView_GetRoot(tree), ancestry, states, true);
        }
    } catch (...) {
        updateCounts(0, 0, 0);
        TreeView_DeleteAllItems(tree);
        locations.clear();
        add(TVI_ROOT, ui->readError);
    }
    SendMessageW(tree, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(tree, nullptr, TRUE);
}

static void jumpToSelection() {
    TVITEMW item{};
    item.mask = TVIF_PARAM;
    item.hItem = TreeView_GetSelection(tree);
    if (!item.hItem || !TreeView_GetItem(tree, &item) || item.lParam <= 0) return;
    const Source source = locations.at(item.lParam - 1);
    if (!SendMessageW(host.window, npp + 77, 0, reinterpret_cast<LPARAM>(source.path.c_str()))) return;
    const HWND sci = editor();
    SendMessageW(sci, sciEnsureVisible, source.line, 0);
    SendMessageW(sci, sciGotoLine, source.line, 0);
    SetFocus(sci);
    const auto visibleLine = SendMessageW(sci, sciVisibleFromDocLine, source.line, 0);
    const auto pageLines = SendMessageW(sci, sciLinesOnScreen, 0, 0);
    if (visibleLine >= 0 && pageLines > 0)
        SendMessageW(sci, sciSetFirstVisibleLine, (std::max)(LRESULT{0}, visibleLine - pageLines / 2), 0);
}

static void layoutPanel(HWND window) {
    RECT area{};
    GetClientRect(window, &area);
    const auto dpi = GetDpiForWindow(window);
    const int padding = MulDiv(6, dpi, 96);
    const int header = MulDiv(60, dpi, 96);
    if (counts) MoveWindow(counts, padding, padding, std::max(0L, area.right - 2 * padding),
        header - padding, TRUE);
    if (tree) MoveWindow(tree, 0, header, area.right, std::max(0L, area.bottom - header), TRUE);
}

static LRESULT CALLBACK panelProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_SIZE:
        case WM_DPICHANGED_AFTERPARENT:
            layoutPanel(window);
            return 0;
        case WM_TIMER:
            if (wParam == refreshTimer) {
                KillTimer(window, refreshTimer);
                refresh();
            }
            return 0;
        case WM_NOTIFY: {
            const auto notification = reinterpret_cast<const NMHDR*>(lParam);
            if (notification->hwndFrom == tree &&
                (notification->code == NM_DBLCLK || notification->code == NM_RETURN)) jumpToSelection();
            return 0;
        }
        case WM_DESTROY:
            counts = nullptr;
            tree = nullptr;
            panel = nullptr;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static void showPanel() {
    if (!panel) {
        const HMODULE module = ownModule();
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = panelProc;
        windowClass.hInstance = module;
        windowClass.lpszClassName = L"RainOutlinePanel";
        if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        panel = CreateWindowExW(0, windowClass.lpszClassName, pluginName,
            WS_CHILD | WS_CLIPCHILDREN, 0, 0, 300, 500, host.window, nullptr, module, nullptr);
        if (!panel) return;
        counts = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, panel, nullptr, module, nullptr);
        tree = CreateWindowExW(0, WC_TREEVIEWW, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
            0, 0, 300, 500, panel, nullptr, module, nullptr);
        if (!counts || !tree) { DestroyWindow(panel); return; }
        SendMessageW(counts, WM_SETFONT, SendMessageW(tree, WM_GETFONT, 0, 0), FALSE);
        layoutPanel(panel);
        DockData docking{panel, pluginName, 0, 1u << 28, nullptr, nullptr, {}, 0, L"RainOutline.dll"};
        SendMessageW(host.window, npp + 33, 0, reinterpret_cast<LPARAM>(&docking));
    }
    SendMessageW(host.window, npp + 30, 0, reinterpret_cast<LPARAM>(panel));
    refresh();
}

extern "C" __declspec(dllexport) void setInfo(NppData data) { host = data; }
extern "C" __declspec(dllexport) const wchar_t* getName() { return pluginName; }
extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* count) { *count = static_cast<int>(std::size(commands)); return commands; }
extern "C" __declspec(dllexport) BOOL isUnicode() { return TRUE; }
extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) { return TRUE; }
extern "C" __declspec(dllexport) void beNotified(const NMHDR* event) {
    constexpr UINT ready = 1001, fileSaved = 1008, shutdown = 1009, bufferActivated = 1010, modified = 2008;
    if (event->code == ready) {
        loadSettings();
        applyLanguage();
        refresh();
        return;
    }
    if (event->code == 1031) {
        applyLanguage();
        refresh();
        return;
    }
    if (!panel) return;
    if (event->code == shutdown) {
        KillTimer(panel, refreshTimer);
        return;
    }
    if (event->code == bufferActivated || event->code == fileSaved || event->code == modified)
        SetTimer(panel, refreshTimer, 300, nullptr);
}
#endif
