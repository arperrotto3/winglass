# WinGlass

A glass taskbar for Windows 11 with smooth, spring-driven animations. One small program, nothing to install.

**State: 0.6, early.** By default it sits just above the normal taskbar and changes nothing.

## What it does

- Real frosted glass, with a reflection that follows the pointer
- Icons grow under the pointer, sink when pressed and hop when they start something
- Your pinned and open apps: click to open, show or minimize; middle click for a new window; right click for more
- Hover over an icon for live previews of its windows; click one to go there, or close it from the preview
- Drag icons to reorder them; the order is remembered
- Scroll on the bar to change the volume
- A glass Start menu with search, also for files in your own folders
- Quick settings: volume, sound output, Wi-Fi networks and Bluetooth devices to connect and disconnect, and the brightness of monitors that allow it
- Alt+Tab with live pictures of all windows; full-screen games keep the one of Windows
- Updates itself with one click
- An Apps button with a large panel of everything installed: search, groups, suggestions
- Tray icons in a pop-up behind the arrow; middle-click one to keep it on the bar
- Pin and unpin apps with a right click, on the bar or in the Start menu
- Takes its colors from your wallpaper
- PC stats (CPU, memory, GPU, and the temperature of NVIDIA cards) and how much of your Claude plan is used
- One bar on every screen
- Draws only while something moves

Right click an empty spot (or the clock) for the settings: glass, tint, size, bounce, and what is shown.

The Claude numbers come from a file the Claude app keeps on your PC. WinGlass never touches a login. The only thing it asks the internet is whether there is a new version here on GitHub, once a day; *Look for updates* switches that off. Nothing is installed without a click.

For its Alt+Tab, and for the Windows key if you want that to open its Start menu, WinGlass has to watch the keyboard for those keys. Nothing typed is kept. Without both it does not watch at all.

## If something goes wrong

A second tiny copy of WinGlass waits in the background while the taskbar is hidden, and brings it back if WinGlass stops or crashes. By hand: `winglass.exe --restore`.

## Not there yet

- A temperature for the processor: Windows does not offer one without a driver

## How the tray icons work

Windows has no official way to share them. WinGlass puts an invisible window in front of the taskbar that notes every icon and passes everything on, so the Windows taskbar always stays up to date. Icons of programs that run as administrator are shown, but Windows does not let WinGlass click them. Switch it off under *Settings, Tray icons*.

## Building

    cmake -S . -B build -A x64
    cmake --build build --config Release

Every push is built and tested on Windows by GitHub Actions. A tag such as `v0.5.1` also publishes the program under *Releases*, where running copies find it. They check its size and SHA-256 fingerprint, and go back to the old version if the new one does not start.
