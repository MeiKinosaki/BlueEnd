# BlueEnd

Independent Nintendo Wii U emulator project for Windows 10/11 x64, designed with a lightweight native frontend and no AVX2 requirement.

## Milestones
- **v0.0.3b:** Native Win32 window scaffold and 12 menu groups. Exit/About work; emulation actions remain disabled. Windows CI passed.
- **v0.0.4b:** RPX/WUD/WUX discovery backend. Windows CI passed.
- **v0.0.5b:** Library favorites, configuration persistence, improved extracted-title folder detection and automated library tests. Windows CI validation pending.

## Build
Requires Visual Studio 2022 Build Tools (Desktop development with C++) and CMake 3.20+.
```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Scope and limitations
The library discovers RPX/WUD/WUX files and extracted-title directory candidates based on the presence of `code`, `content` and `meta` subdirectories. This is only a structural heuristic, not full title validation. It does not decrypt images, parse title metadata, load or execute games, or provide compatibility. CPU Espresso execution, GPU Latte, Cafe OS, audio, input, GamePad emulation, save states and game execution are not implemented.
