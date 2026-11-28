# Rainmeter Outline for Notepad++

Rainmeter Outline adds a dockable panel for navigating Rainmeter skins and include files in Notepad++.

## Features

- Browse variables, measures, and meters alphabetically. Double-click an entry to open its source and bring the definition into view.
- Follow nested `@Include` directives, including relative paths and the Rainmeter resource and current-directory path variables. The panel reports includes it cannot resolve or read.
- Group measures and meters by type independently. Both options are off by default. Measures from includes whose filenames begin with `WeatherComJSON` always appear under **Measures WeatherCom** and follow the measure grouping setting within that branch.
- Keep expanded groups open as the outline refreshes while editing the same file.
- Use the German interface when Notepad++ is set to German. Other interface languages use English.

## Install

1. Download the DLL for your Notepad++ architecture from [Releases](../../releases). Use `RainmeterOutline.dll` for x64 or `RainmeterOutline-x86.dll` for 32-bit Notepad++. Rename the x86 download to `RainmeterOutline.dll` before installing it.
2. Close Notepad++ and copy the DLL into `plugins\RainmeterOutline\` inside your Notepad++ installation. The resulting path should end in `plugins\RainmeterOutline\RainmeterOutline.dll`.
3. Start Notepad++, open a Rainmeter `.ini` or `.inc`, and select **Plugins → Rainmeter Outline → Show Outline**. Use **Settings** in the same menu to change grouping.

## Build from source

In an x64 or x86 Native Tools Command Prompt for Visual Studio with the Windows SDK installed, run the following from the repository directory. Choose the prompt that matches your Notepad++ architecture.

```bat
rc /nologo /fo OutlineSettings.res Settings.rc
cl /nologo /std:c++20 /EHsc /utf-8 /W4 /O2 /MT /LD Outline.cpp OutlineSettings.res /FeRainmeterOutline.dll /link user32.lib
```
