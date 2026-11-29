# RainOutline for Notepad++

RainOutline adds a dockable panel for navigating Rainmeter skins and include files in Notepad++.

## Features

- Browse variables, measures, and meters alphabetically. Double-click an entry to open its source and bring the definition into view.
- See live totals in the Variables, Measures, and Meter headings. Counts of 1,000 or more follow the Windows regional format.
- Find measures with a `ScriptFile` ending in `.lua` under **Measures → Lua Scripts**, immediately after **Measures WeatherCom** when that group is present.
- Check the installed plugin version under **Plugins → RainOutline → About**.
- Follow nested `@Include` directives, including relative paths and the Rainmeter resource and current-directory path variables. The panel reports includes it cannot resolve or read.
- Use previously defined variables in include paths, including definitions from earlier includes. RainOutline supports `#Name#`, `[#Name]`, and nested names such as `[#Folder[#Variant]]`.
- Group measures and meters by type independently. Both options are off by default. Measures from includes whose filenames begin with `WeatherComJSON` always appear under **Measures WeatherCom** and follow the measure grouping setting within that branch.
- Keep expanded groups open as the outline refreshes while editing the same file.
- Use the German interface when Notepad++ is set to German. Other interface languages use English.

## Install

Download and run `RainOutlineSetup.exe` from [Releases](../../releases). Confirm the detected Notepad++ installation folder, enter a different path, or select a folder with **Browse...**. Click **OK** to install the matching DLL. Restart Notepad++ to load the plugin.

### Manual installation

1. Download the DLL for your Notepad++ architecture from [Releases](../../releases). Use `RainOutline.dll` for x64 or `RainOutline-x86.dll` for 32-bit Notepad++. Rename the x86 download to `RainOutline.dll` before installing it.
2. Close Notepad++ and copy the DLL into `plugins\RainOutline\` inside your Notepad++ installation. The resulting path should end in `plugins\RainOutline\RainOutline.dll`.
3. Start Notepad++, open a Rainmeter `.ini` or `.inc`, and select **Plugins → RainOutline → Show Outline**. Use **Settings** in the same menu to change grouping.

## Build from source

In an x64 or x86 Native Tools Command Prompt for Visual Studio with the Windows SDK installed, run the following from the repository directory. Choose the prompt that matches your Notepad++ architecture.

```bat
rc /nologo /fo OutlineSettings.res Settings.rc
cl /nologo /std:c++20 /EHsc /utf-8 /W4 /O2 /MT /LD Outline.cpp OutlineSettings.res /FeRainOutline.dll /link user32.lib
```

To build the installer, first produce both DLLs and name them `RainOutline.dll` (x64) and `RainOutline-x86.dll` (x86). Then run the following from the repository directory.

```bat
"%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe" /nologo /target:winexe /platform:anycpu /optimize+ /out:RainOutlineSetup.exe /win32manifest:Installer.manifest /win32icon:Rainmeter.ico /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /resource:RainOutline.dll,RainOutline.x64 /resource:RainOutline-x86.dll,RainOutline.x86 Installer.cs
```

The installer icon is from the [Rainmeter project](https://github.com/rainmeter/rainmeter/blob/master/Application/Rainmeter.ico). The included copy was extracted from the Rainmeter executable. See [Rainmeter's GPL version 2 license](LICENSE-Rainmeter-icon.txt).
