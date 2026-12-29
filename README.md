# WinGlass

An app launcher for Windows 11, made of glass. Press **Alt+Space**, type a few letters, press Enter.

It is one small program. There is nothing to install, and it leaves your taskbar and everything else in Windows alone.

## What it does

- Opens in the middle of the screen the pointer is on; Alt+Space, Esc or a click elsewhere closes it
- Shows every installed app: your pinned ones first, then those you use most, then all of them, or by group
- Finds apps by name or first letters (`vsc` finds Visual Studio Code) and files by name in your own folders
- Goes to an app that is open already (it has a dot) instead of starting it twice; Shift+Enter starts another one
- Right click to pin, to open a new window, or to show a file in its folder
- Enter searches the web when nothing was found
- Takes its colors from your wallpaper

| Key | |
| --- | --- |
| Alt+Space | open and close |
| Arrows, Enter | choose and open |
| Shift+Enter | open a new window |
| Tab | next group |
| Esc | clear the search, then close |

The button in the top right corner opens the settings: shortcut, glass, tint, size, what is searched, and *Start with Windows*. WinGlass also has an icon next to the clock.

## If Alt+Space does nothing

Only one program can have a shortcut. Copilot, PowerToys Run and ChatGPT like this one too. Change it there, or choose another one in the settings; start `winglass.exe` again to get there. WinGlass takes the shortcut by itself as soon as it is free.

## What it does not do

It does not watch the keyboard: Windows itself tells it when the shortcut is pressed. It sends nothing anywhere; only a web search you ask for opens your browser. File names are read into memory while it runs and never written down.

Settings and pins are in `%LOCALAPPDATA%\WinGlass`.

## The taskbar

Up to version 0.6 WinGlass was a whole taskbar. That version lives on in the branch [`taskbar`](https://github.com/arperrotto3/winglass/tree/taskbar).

## Building

    cmake -S . -B build -A x64
    cmake --build build --config Release

Every push is built, tested and scanned with Microsoft Defender on Windows by GitHub Actions.
