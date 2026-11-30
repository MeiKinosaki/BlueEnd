# BlueEnd

Independent Nintendo Wii U emulator project for Windows 10/11 x64, designed with a lightweight native frontend and no AVX2 requirement.

## Milestones
- **v0.0.3b:** Native Win32 window scaffold and 12 menu groups; Windows CI passed.
- **v0.0.4b:** RPX/WUD/WUX discovery backend; Windows CI passed.
- **v0.0.5b:** Favorites, configuration persistence and library tests; Windows CI passed.
- **v0.0.6b:** Win32 library view, folder picker, refresh and favorite toggle; Windows CI passed.
- **v0.0.7b:** Favorites-only filtering, source-directory removal and initial extracted-title name reading from meta.xml; Windows CI validation pending.

## Build and test
Windows 10/11 x64 with Visual Studio C++ Build Tools and CMake 3.20+:
```powershell
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
On non-Windows systems CMake builds the portable library and tests only; the GUI is Windows-specific.

## Current limitations
The library detects RPX/WUD/WUX file extensions and extracted-title folder candidates by checking for `code`, `content` and `meta` subdirectories. For extracted folders it reads the first available `longname_en`, `shortname_en`, `longname` or `shortname` element from `meta/meta.xml`; this is a small metadata reader, not a complete XML/title parser. Favorites filtering and removal of registered source directories are supported. The app does not decrypt WUD/WUX images, load or execute games, or provide compatibility. CPU Espresso, GPU Latte, Cafe OS, audio, input, GamePad and save states are not implemented. No portable release package is available yet.
