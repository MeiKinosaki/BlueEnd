# BlueEnd v0.0.3b

Independent Nintendo Wii U emulator project for Windows 10/11 x64.

## This milestone
- Adds a native Win32 desktop window.
- Adds 12 top-level menu groups: File, Emulation, Options, CPU, Graphics, Audio, Input, GamePad, System, Tools, Debug and Help.
- Implements Exit and About.
- Keeps unavailable emulation commands disabled.
- Uses C++20 and does not require AVX2.

## Build (Windows)
Requires Visual Studio 2022 Build Tools (Desktop development with C++) and CMake 3.20+.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

Output: `build/Release/BlueEnd.exe`.

## Honest implementation status
This is a GUI milestone only, not a working Wii U emulator. CPU Espresso instruction execution, GPU Latte, Cafe OS, RPX/WUD/WUX loading, audio, input backends, save states and game compatibility are not implemented. Windows compilation has not yet been validated.
