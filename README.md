# BlueEnd

Independent Nintendo Wii U emulator project for Windows 10/11 x64, designed with a lightweight native frontend and no AVX2 requirement.

## Milestones
- **v0.0.9b:** Native cover artwork rendering for supported local PNG/JPEG/BMP files and list/grid view toggle; Windows CI validation pending.
- **v0.0.3b:** Native Win32 window scaffold and menu groups; Windows CI passed.
- **v0.0.4b:** RPX/WUD/WUX discovery backend; Windows CI passed.
- **v0.0.5b:** Favorites, configuration persistence and library tests; Windows CI passed.
- **v0.0.6b:** Win32 library view, folder picker, refresh and favorite toggle; Windows CI passed.
- **v0.0.7b:** Favorites-only filtering, source-directory removal and initial meta.xml name reader; Windows CI passed.
- **v0.0.8b:** Title ID extraction, configurable local cover directory and cover-file association; Windows CI validation pending.

## Local cover naming
Place images in a selected cover folder. Supported extensions are `.png`, `.jpg`, `.jpeg` and `.bmp`. Extracted titles are matched by title ID first; disc/container files are matched by filename without extension. The current UI reports whether a matching cover exists; it does not render cover artwork yet.

## Build and test
Windows 10/11 x64 with Visual Studio C++ Build Tools and CMake 3.20+:
```powershell
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
On non-Windows systems CMake builds the library and tests only; the GUI is Windows-specific.

## Current limitations
The extracted-title scanner uses a structural heuristic (`code`, `content`, `meta` directories) and a small XML tag reader, not a full XML parser. WUD/WUX files are identified by extension only: no validation, decryption or mounting is implemented. Cover matching associates existing local image files. v0.0.9b adds GDI+ artwork rendering in the native list view and a grid/details view toggle. Online downloads are not implemented. CPU Espresso, GPU Latte, Cafe OS, game execution, audio, input, GamePad and save states are not implemented. No portable release package is available yet.
