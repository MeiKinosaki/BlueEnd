# BlueEnd

Independent Nintendo Wii U emulator project for Windows 10/11 x64.

## Development milestones
- **v0.0.3b:** Native Win32 window scaffold, 12 top-level menus, Exit and About. Emulation commands remain disabled.
- **v0.0.4b (in progress):** Initial game-library backend for discovering RPX, WUD, WUX files and extracted-title directory candidates.

## Build (Windows)
Requires Visual Studio 2022 Build Tools (Desktop development with C++) and CMake 3.20+.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Limitations
The library currently performs file discovery only. It does not parse Wii U title metadata, decrypt images, validate RPX binaries, load games, or emulate them. CPU Espresso execution, GPU Latte, Cafe OS, audio, input and save states remain unimplemented. The Win32 build and library scanner require CI validation.
