Nova-PS1

> **Development status:** This is an incomplete experimental emulator, not a
> finished PS1 emulator. Audio output and many GPU drawing commands are not
> implemented. The Windows video window and game support are experimental.
> The feature list below describes intended or partial implementations, not
> confirmed working features.

### Windows launcher

Run `NovaLauncher.exe` from the project root. You can add existing game files,
search the library, mark favorites, assign local cover images, and select a
local BIOS file in settings. A BIOS placed at `NovaPS1/Launcher/bios/SCPH1001.BIN`
is selected by default; a manually selected BIOS takes precedence. The local
BIOS is excluded from version control and should not be redistributed without
the necessary rights. Library entries and settings are stored in
`%LOCALAPPDATA%/NovaPS1/library.json`; game and image files are not copied.
Removing a library entry does not delete the game.

Use **RU / EN** to switch languages. **Import folder** manually scans the
selected folder and its subfolders for CUE, standalone BIN, and PS-X EXE
files; BIN files referenced by a CUE are not added separately. Existing
entries are not duplicated. ISO and multi-file CUE playback remain unsupported.
In **BIOS & settings**, click a controller button, press a key, then select
**Save keys**; bindings apply when the next game starts. **Reset** restores the
default keyboard layout in the editor (save it to keep it). Escape and F8
remain reserved for closing the window and toggling mouse steering. Mouse
buttons and steering remain available independently of keyboard bindings.

Select a game and click **ЗАПУСТИТЬ (ТЕСТ)** for experimental playback.
Keep `NovaPS1/build/bin/nova-ps1.exe` in place alongside the launcher project.
In an automated A2 Racer III test, the race scene displayed the road, car and
buildings, and the speedometer changed while Cross was held. This does not
establish full game compatibility or performance; audio output is not
implemented, and games can still hang or display incorrectly.

To rebuild the launcher with the Windows .NET Framework compiler, run
`NovaPS1\Launcher\build.cmd -test`. The tests use temporary library data.

The CMake project is in `NovaPS1/`. For a local build and its basic core test:

```text
cmake -S NovaPS1 -B NovaPS1/build
cmake --build NovaPS1/build --config Release
ctest --test-dir NovaPS1/build -C Release --output-on-failure
```

The command-line executable can load a 512 KiB BIOS and raw 2352-byte BIN
images or single-file CUE images with a MODE2/2352 first track for experimental
testing. ISO and multi-file CUE images are not supported by this core. It
provides an experimental Windows video window via
`nova-ps1 --video <bios.bin> [game.cue]`. Close the window or press Escape to
stop it. This is diagnostic output, not proof that a game works. Without
`--video`, stop it with Ctrl+C. Supply a legally obtained PS1 BIOS and game
image locally.

Standalone PS-X EXE files can also be loaded for experimental testing. Loading
one starts its code directly without running BIOS initialization first, so
normal game executables may not work.

The core has partial digital-controller serial communication, MDEC video
decoding and DMA interrupts. Disc identification (GetID), GPU commands, timing,
audio and game support remain incomplete. CD-ROM command response timing is approximate.
SPU manual writes and DMA transfers use an approximate immediate RAM transfer;
SPU DMA request timing and audio output are not implemented.
CD audio playback and reads past an artificial CUE pregap are not supported.
The experimental software renderer and interpreter may run games slowly.
Timer blanking and dot-clock timing are approximate, not cycle accurate.
The experimental video output uses the configured vertical display range,
including 256-line PAL frames; display timing and interlacing are approximate.
GTE matrix/vector operations and register behavior have basic regression
coverage, but game geometry remains incomplete.

Nova-PS1 is a Sony PlayStation 1 emulator written from scratch in C++20. The project focuses on low-level emulation: MIPS R3000A, GTE, GPU, SPU, DMA, Timers, CD-ROM, BIOS HLE, and Pad.

Table of Contents

    Overview

    Features

    Architecture

    Project Structure

    Requirements

    Build

    Usage

    Controls

    Save States

    Tech Stack

    Roadmap

    License

Overview

Nova-PS1 is an educational project aimed at understanding how the PlayStation 1 works at every level: from MIPS instructions to GTE 3D geometry and GPU rendering. The emulator is written from scratch without any third-party emulation libraries.

The project is under active development. Core subsystems (CPU, GPU, SPU, DMA, Timers, CD-ROM, BIOS HLE, Pad, Save States) are implemented.
Features
CPU (MIPS R3000A)

    Full MIPS R3000A interpreter

    All core instructions (Arithmetic, Logical, Branch, Load/Store, Shift, Special)

    Delay Slot with correct handling

    COP0 (control, exceptions, TLB)

    COP1 (FPU: ADD.S, SUB.S, MUL.S, DIV.S, SQRT.S, C.EQ.S, C.LT.S, C.LE.S)

    COP2 (GTE)

    Instruction Cache and Data Cache

    Interrupts (VBlank, GPU, CDROM, DMA, Timer0-2, Controller, SPU, PIO)

GTE (Geometry Transformation Engine)

    RTPS / RTPT (3D vertex transformation)

    NCS / NCT / NCDS / NCDT (lighting)

    NCCS / NCCT / CC / CDP (color)

    DPCS / DPCT / DCPL / INTPL (color interpolation)

    DPCL / DPST (depth)

    AVSZ3 / AVSZ4 (Z averaging)

    NCLIP (clipping)

    MVMVA / OP / SQR / GPF / GPL (vector operations)

GPU

    VRAM 1024x512 (2 MB)

    GP0 (rendering commands)

    GP1 (control)

    Rasterizer (triangles, rectangles, lines)

    Flat and Gouraud shading

    Texture (4-bit, 8-bit, 15-bit)

    Texture Cache

    Texture Window

    CLUT (Color Look-Up Table)

    Blending (Half, Add, Subtract, AddQuarter)

    Texture Blend (Modulate, Decal, Highlight, Highlight2)

    Drawing Area (Scissor)

SPU

    24 voices

    ADPCM decoding

    ADSR envelope

    Main Volume

    Reverb (basic)

    Sample Buffer (4096 samples)

DMA

    7 channels (MDEC In, MDEC Out, GPU, CDROM, SPU, PIO, OTC)

    Block Transfer

    Linked List Transfer

    Sync Mode 0/1/2

    Interrupt

Timers

    3 timers (Timer0, Timer1, Timer2)

    Clock Source (System, DotClock, HBlank, System/8)

    Target / Overflow IRQ

    Repeat / Pulse mode

CD-ROM

    ISO / BIN / CUE loading

    Commands: GetStat, GetID, SetLoc, Seek, ReadN, ReadS, Pause, Init, GetlocL, GetlocP, Setmode, Getmode, Test

    Parameter FIFO

    Response FIFO

    IRQ

BIOS HLE

    Syscall A0 (PutChar, PutString, LoadExe, FlushCache, Event functions)

    Syscall B0 (stubs)

    Syscall C0 (stubs)

    Kernel Table

    Syscall Table

Pad

    2 ports

    All buttons (Select, L3, R3, Start, D-Pad, L1/R1, L2/R2, Triangle, Circle, Cross, Square)

    Key Mapper

    IRQ

Save States

    Serialization of CPU / GPU / SPU / DMA / Timers / CDROM / Pad

    Magic + Version

    Validator

    Compressor (RLE)

    Save Manager (10 slots)

Emulator

    Main Loop (CPU + Sync Components)

    Load BIOS

    Load Disk (ISO/BIN/CUE)

    Load EXE (PS-X EXE)

    Framebuffer Access

    Key Input

Architecture
text

+---------------------------------------------+
|                 Emulator                    |
|                                             |
|  +----------+    +----------+    +-------+  |
|  |  MIPS    |<-->|   Bus    |<-->|  GPU  |  |
|  | (CPU)    |    | (Memory) |    |(VRAM) |  |
|  +----+-----+    +----+-----+    +-------+  |
|       |               |                     |
|  +----v-----+    +----v-----+    +-------+  |
|  |   GTE    |    |   DMA    |    |  SPU  |  |
|  +----------+    +----------+    +-------+  |
|                                             |
|  +----------+    +----------+    +-------+  |
|  | Timers   |    | CDROM    |    |  Pad  |  |
|  +----------+    +----------+    +-------+  |
|                                             |
|  +----------+    +----------+               |
|  |  BIOS    |    |SaveState |               |
|  |  (HLE)   |    |          |               |
|  +----------+    +----------+               |
+---------------------------------------------+

Project Structure
text

Nova-PS1/
├── CMakeLists.txt
├── README.md
├── src/
│   ├── main.cpp
│   └── Core/
│       ├── Emulator.hpp
│       ├── Emulator.cpp
│       ├── Bus/
│       ├── CPU/
│       │   ├── MIPS.hpp
│       │   ├── MIPS.cpp
│       │   ├── Registers.hpp
│       │   ├── Registers.cpp
│       │   ├── Arithmetic/
│       │   ├── Logical/
│       │   ├── Branch/
│       │   ├── Shift/
│       │   ├── LoadStore/
│       │   ├── Special/
│       │   ├── FPU/
│       │   ├── GTE/
│       │   ├── TLB/
│       │   ├── Cache/
│       │   └── Interrupts/
│       ├── GPU/
│       ├── SPU/
│       ├── DMA/
│       ├── Timers/
│       ├── CDROM/
│       ├── BIOS/
│       ├── Pad/
│       └── SaveState/

Requirements

    Compiler: C++20 (MSVC 2019+, GCC 10+, Clang 11+)

    Build System: CMake 3.20+

    OS: Windows 10+, Linux, macOS 10.15+

    RAM: 512 MB+

    Storage: 50 MB

Build
bash

git clone https://github.com/your-username/Nova-PS1.git
cd Nova-PS1
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

Executable will be in build/bin/nova-ps1.
Windows (MSVC)
bash

cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release

Usage
bash

nova-ps1 [--video] <bios.bin> [game.exe|game.bin|game.cue]

Examples
bash

nova-ps1 scph1001.bin
nova-ps1 scph1001.bin crash.exe
nova-ps1 --video scph1001.bin game.cue

Controls
Keyboard	PS1 Button
Arrow Keys	D-Pad
X	Cross
C	Circle
V	Square
T	Triangle
Q	L1
W	R1
A	L2
S	R2
Enter	Start
Shift	Select
L	L3
N	R3
ESC	Exit

F8 toggles mouse steering in the game window. Move the mouse horizontally to
steer; the left and right mouse buttons map to Cross and Circle. Press F8 or
Escape to release the mouse. These are digital controller inputs, not an
emulated PlayStation mouse; their in-game effect depends on the game.
Save States

    10 slots

    Format: .state

    Path: saves/slot<N>.state

    Compressor (RLE) for size reduction

    Validator for integrity check

Tech Stack
Component	Technology
Language	C++20
Build	CMake
Platforms	Windows, Linux, macOS
Dependencies	None (currently)
Roadmap
Version	Features
v0.1	✅ CPU + GTE + Bus
v0.2	✅ GPU + SPU
v0.3	✅ DMA + Timers + CDROM
v0.4	✅ BIOS HLE + Pad
v0.5	✅ Save States
v1.0	🔜 GUI (SDL2)
v1.1	🔜 JIT (Dynamic Recompiler)
v1.2	🔜 Netplay
License

MIT License. See LICENSE for details.
