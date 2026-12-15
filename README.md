# NovaPS1

An experimental PlayStation 1 emulator with a custom C++ core and a Windows launcher.
<img width="1912" height="967" alt="image" src="https://github.com/user-attachments/assets/4e34c457-3ef7-43e7-b172-f95199ea03c7" />

> **This project is under development.** Game compatibility and performance are not guaranteed; audio output is not available yet. Some games may behave incorrectly or fail to start.

## Screenshots

### Launcher and game library

The launcher and library. The game titles shown in the screenshot are demo entries.

![NovaPS1 launcher and game library](https://github.com/user-attachments/assets/c2a39246-aa0b-427f-bc39-e657682f49bd)

### BIOS and key settings

The BIOS selection and keyboard controls menu.

![NovaPS1 BIOS and keyboard settings](https://github.com/user-attachments/assets/98c48630-fee6-4cb5-894a-7fa2bf6e168a)

## Quick Start on Windows

1. Run `NovaLauncher.exe` from the project root.
2. Open **BIOS and Settings** and select your 512 KiB BIOS.
   If the local file `NovaPS1\Launcher\bios\SCPH1001.BIN` exists, it is used by default.
3. Click **Add Game** or **Import Folder**, select an image, and start the game with the **Launch (Test)** button.

Use only legally obtained BIOS files and games. BIOS files and game images must not be published together with the project.

The launcher starts the custom core at
`NovaPS1\build\bin\nova-ps1.exe`; this file must remain in its expected location.
The **RU / EN** button switches the interface language. The library, language, BIOS path,
and key bindings are saved in `%LOCALAPPDATA%\NovaPS1\library.json`.
Game and cover files themselves are not copied or deleted when they are removed from the library.

Folder import also scans subfolders and adds CUE files, standalone BIN files, and PS-X EXE files.
A BIN referenced by a CUE file is not added separately. The core experimentally supports raw BIN files
with 2352-byte sectors and CUE files with one file and a first MODE2/2352 track.
ISO files and multi-file CUE sheets are not supported. Regular Windows EXE files are not PS-X EXE games.

## Controls

In **BIOS and Settings**, click the button next to the desired action, press a key,
and click **Save Keys**. Changes take effect the next time a game is launched.
The **Reset** button restores the default layout in the editor; click **Save Keys** to save it.

| Default keys | PS1 buttons |
|---|---|
| Arrow keys | D-pad |
| X / C / V / T | Cross / Circle / Square / Triangle |
| Q / W / A / S | L1 / R1 / L2 / R2 |
| Enter / Shift | Start / Select |
| L / N | L3 / R3 |

F8 enables or disables digital mouse steering; the left and right mouse buttons correspond to Cross and Circle.
Escape releases the mouse or closes the game window. This is a digital controller, not an emulation of the PlayStation mouse.

## Building and Testing

The core requires CMake 3.20+ and a compiler with C++20 support:

```powershell
cmake -S NovaPS1 -B NovaPS1/build -DCMAKE_BUILD_TYPE=Release
cmake --build NovaPS1/build --config Release
ctest --test-dir NovaPS1/build -C Release --output-on-failure
```

Building and testing the Windows launcher requires a .NET Framework compiler:

```powershell
.\NovaPS1\Launcher\build.cmd -test
```

The launcher build output is `NovaLauncher.exe` in the project root.

## Test Video

A video demonstration of launching and testing A2 Racer III in NovaPS1:

https://youtu.be/vHLIG7bK75U

## Current Status

The core contains a MIPS interpreter, GTE, software GPU, CD-ROM, DMA, timers,
SPU, and a digital controller. Subsystem implementations and timing are incomplete;
video output and game launching are experimental. In one automated A2 Racer III test,
a track and car were visible, but this does not confirm full compatibility or playable frame rates.
