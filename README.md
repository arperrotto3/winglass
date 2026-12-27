# WinGlass

A glass taskbar for Windows 11 with smooth, spring-driven animations. One small program, nothing to install.

**State: 0.2, early.** By default it sits just above the normal taskbar and changes nothing.

## What it does

- Real frosted glass, with a reflection that follows the pointer
- Icons grow under the pointer, sink when pressed and hop when they start something
- Your pinned and open apps: click to open, show or minimize; middle click for a new window; right click for more
- Hover over an icon for live previews of its windows; click one to go there, or close it from the preview
- Drag icons to reorder them; the order is remembered
- Scroll on the bar to change the volume
- Start, quick settings and notifications open the Windows ones
- Draws only while something moves

Right click an empty spot (or the clock) for the settings: glass style, start with Windows, and **Hide the Windows taskbar**.

## If something goes wrong

A second tiny copy of WinGlass waits in the background while the taskbar is hidden, and brings it back if WinGlass stops or crashes. By hand: `winglass.exe --restore`.

## Not there yet

- Icons in the notification area (Discord, Steam and so on)
- More than one screen
- Pinned Microsoft Store apps show up only while they are open

## Building

    cmake -S . -B build -A x64
    cmake --build build --config Release

Every push is built and tested on Windows by GitHub Actions; the program is under *Artifacts* of the latest run.
