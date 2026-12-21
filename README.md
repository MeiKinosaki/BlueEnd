# BlueEnd

## Latest validated milestone
- **v0.0.35b:** Added host-memory budget reservations to RPX loading and retained the reservation for the lifetime of RPX segments mapped into guest address space. Failed reservations reject loading before materialization; clearing the address space releases the reservation after mapped buffers are cleared. Regression tests cover successful reservation, insufficient budget, lifetime retention and release. Windows and Linux CI builds/tests passed.
- **v0.0.34b:** Expanded Espresso integer execution with addc/subfc/adde/subfe/addze/subfze/neg, additional logical operations, sign extension, and rotate-and-mask instructions (rlwimi/rlwinm/rlwnm). Regression tests cover carry, logical results, rotate masks and instruction dispatch. Windows x64 build and tests passed.
- **v0.0.33b:** Espresso now classifies misaligned data loads/stores as Alignment exceptions, records the effective address in DAR, and clears per-instruction fault diagnostics before each new instruction to avoid stale causes. Virtual instruction-fetch address overflow also has its own fault category. Windows x64 build and tests passed.
- **v0.0.32b:** Virtual data reads/writes now return specific causes (unmapped page, permission denied, missing physical backing, address overflow). Espresso records the cause separately in a diagnostic memory-fault field and DAR; tests cover unmapped loads, read-only stores and overflow. Windows x64 build and tests passed.
- **v0.0.31b:** Espresso instruction fetch and integer load/store operations can use the virtual page table when virtual-memory mode is enabled. Instruction fetch checks execute permission; data loads/stores check virtual permissions and backing memory. Address faults populate DAR/DSISR and route to Instruction Storage or Data Storage exceptions. Windows CI build and tests passed.
- **v0.0.30b:** Added a fixed-size 64-entry translation lookaside buffer (TLB), cached virtual-to-physical translations, hit/miss counters and invalidation on page map/unmap/clear. Tests cover cache hits and stale-entry prevention after remapping. Windows CI build and tests passed.
- **v0.0.29b:** Initial 4 KiB virtual page mappings with virtual-to-physical translation, per-page read/write/execute permissions, unmapping, cross-page reads/writes and regression tests. Windows CI build and tests passed.
- **v0.0.28b:** All guest memory range traversal (lookup, read, write and permission validation) now uses binary search over sorted regions; adjacent-region access and atomic permission rejection are covered by tests. Windows CI build and tests passed.
- **v0.0.27b:** Initial binary-search region lookup and adjacent-region access tests.
- **v0.0.26b:** Guest address-space mapping now has a configurable 512 MiB default budget, mapped-byte accounting, move-aware RPX segment ownership, allocation-failure handling and regression tests. Windows CI build and tests passed.
- **v0.0.25b:** Initial Espresso carry arithmetic (`subfic`, `addic`, `addic.`) integrated with the execution core; Windows CI build and tests passed.

Independent Nintendo Wii U emulator project. The Windows x64 build targets the baseline x86-64/SSE2 instruction set and does not require AVX, AVX2, FMA or AVX-512. The target includes Windows 10/11 x64 and low-memory PCs; Linux currently builds the core and tests, without a native GUI.

## Milestones
- **v0.0.11b:** Search field, sorting and selected-title details panel integrated into Win32 frontend; Windows CI passed.
- **v0.0.3b:** Native Win32 window scaffold and menu groups; Windows CI passed.
- **v0.0.4b:** RPX/WUD/WUX discovery backend; Windows CI passed.
- **v0.0.5b:** Favorites, configuration persistence and library tests; Windows CI passed.
- **v0.0.6b:** Win32 library view, folder picker, refresh and favorite toggle; Windows CI passed.
- **v0.0.7b:** Favorites-only filtering, source-directory removal and initial meta.xml name reader; Windows CI passed.
- **v0.0.8b:** Title ID extraction, configurable local cover directory and cover-file association; Windows CI validation pending.

## Library search and sorting
Use the search field to filter titles by display name or Title ID. The Sort menu switches between name and Title ID ordering.

## Local cover naming
Place images in a selected cover folder. Supported extensions are `.png`, `.jpg`, `.jpeg` and `.bmp`. Extracted titles are matched by title ID first; disc/container files are matched by filename without extension. The Win32 frontend renders supported local cover artwork using GDI+ in icon/grid view.

## Build and test
Windows 10/11 x64 with Visual Studio C++ Build Tools and CMake 3.20+:
```powershell
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
On non-Windows systems CMake builds the library and tests only; the GUI is Windows-specific. The x86-64 GNU/Clang build explicitly disables AVX-family extensions and uses the generic x86-64 baseline. MSVC x64 does not enable `/arch:AVX` or `/arch:AVX2`.

## Current limitations
The extracted-title scanner uses a structural heuristic (`code`, `content`, `meta` directories) and a small XML tag reader, not a full XML parser. WUD/WUX files are identified by extension only: no validation, decryption or mounting is implemented. Cover matching associates existing local image files. v0.0.9b adds GDI+ local cover rendering and a grid/details view toggle. v0.0.10b adds name/Title ID search and sorting. Online downloads are not implemented. CPU Espresso, GPU Latte, Cafe OS, game execution, audio, input, GamePad and save states are not complete. The Win32 frontend is not yet available on Linux. Windows ZIP and Linux TGZ/DEB packaging are generated by GitHub Actions; Linux packages currently contain the core library and headers only, not a graphical application. These packages are development builds, not a playable emulator release.


## RPX inspection (v0.0.13b)
The RPX inspector validates the ELF32 big-endian Cafe OS executable header, PowerPC machine type, section-table and payload bounds, and section-name string table. Synthetic tests cover a valid minimal file, invalid magic, truncated headers, an out-of-range section table and an out-of-range section. The Windows CI build succeeds, but the migration regression test exposed a Windows-path fixture that did not escape backslashes. The legacy-format fixture now uses the quoted-path serialization expected by the configuration reader; validation is pending. It does not decompress sections, resolve imports, map memory, execute code or boot games. A structurally valid RPX is not proof of game compatibility.


## RPX load planning (v0.0.14b)
The RPX parser now records section type, flags, virtual address, file offset, size and alignment. The load-plan builder selects non-empty SHF_ALLOC sections, checks 32-bit address bounds, power-of-two alignment, executable entry-point coverage and a configurable memory budget. SHT_NOBITS sections are represented as zero-fill segments. This is a validated layout plan only: it does not decompress RPX sections, apply relocations, resolve imports, allocate emulator memory or execute instructions. Tests use synthetic ELF/RPX fixtures and do not establish compatibility with commercial titles.

### RPX segment materialization
The loader can now materialize the validated allocatable section plan into independent host buffers: file-backed section bytes are read and SHT_NOBITS regions are zero-filled. The operation is bounded by a configurable memory budget (256 MiB default). These buffers are not yet mapped into a Wii U guest address space. RPX compression/decompression, relocations, imports, guest memory protection and CPU execution remain unsupported.


## Guest memory mapping (v0.0.26b)
The guest address space enforces a configurable mapped-memory budget (512 MiB by default), tracks mapped bytes, rejects over-budget mappings before changing the live map, and reports host allocation failures. An rvalue RPX mapping overload transfers loaded segment buffers into guest regions to avoid an additional full payload copy. The const-reference overload remains available and copies segment bytes. Tests cover budget rejection, preservation of existing mappings, move ownership and memory accounting. This budget applies to mapped guest memory only; it is not a cap on total process RAM. It does not yet implement the complete Wii U memory map, MMU, page tables or demand paging.


## Address-space access optimization (v0.0.27b)
Guest memory regions are kept sorted and located with binary search instead of scanning the full region vector for each region lookup. Range reads and writes can cross adjacent mapped regions. A write validates the entire target range and write permissions before changing any byte, so a rejected cross-region write leaves memory unchanged. Regression tests cover adjacent-region reads/writes and rejection when one adjacent region is not writable. This remains a basic segmented address space, not a complete Cafe OS virtual-memory/MMU implementation.


## Complete binary-search memory traversal (v0.0.28b)
The final linear scans in guest memory read and write-permission validation were replaced with the sorted-region binary-search helper. This makes region discovery logarithmic in the number of mapped regions for these paths too. Sequential access still visits each crossed region, as expected. Windows CI validates compilation and regression tests. No performance benchmark has yet been run, so the expected complexity improvement is not a measured speedup.


## Cafe OS virtual-page mapping (v0.0.29b)
The address-space layer now offers a preliminary 4 KiB virtual page table. Virtual pages map to page-aligned physical backing in the existing guest address space and carry read, write and execute permission flags. The API supports translation, mapping, unmapping, and virtual reads/writes across page boundaries. Cross-page writes validate all pages and backing permissions before modifying memory. This is a software page-map scaffold, not the Wii U Espresso MMU: hardware page tables, TLB, privilege/segment translation, page faults delivered as CPU exceptions, and Cafe OS process isolation are still missing.


## Espresso-side translation cache groundwork (v0.0.30b)
The preliminary guest page table now uses a fixed 64-entry direct-mapped translation lookaside buffer. Repeated virtual page translations can be served from the cache; hit and miss counters are exposed for diagnostics. Mapping, unmapping and clearing the address space invalidate cached entries to prevent stale translations. Tests verify cache hits and that remapping a virtual page returns data from the new physical backing. This is an emulator-side software TLB scaffold only; it is not yet the Espresso hardware MMU or a cycle-accurate implementation.


## Espresso virtual memory integration (v0.0.31b)
Espresso state has an explicit virtual-memory execution flag, reset to disabled. When enabled, instruction fetch uses virtual executable-page translation; load/store D-form instructions use virtual reads/writes. Instruction fetch failures record the faulting virtual address in DAR and the preliminary access-fault code in DSISR, then raise Instruction Storage. Failed data accesses record DAR and a preliminary read/write indicator in DSISR, then raise Data Storage. The tests exercise an actual synthetic addi instruction through virtual fetch, a virtual lwz/stw sequence, and unmapped/execute-protection failures. This is initial integration only: DSISR bit definitions and all fault classes still need hardware-accurate Espresso semantics; floating-point, cache, MMU segment registers, privilege domains, and full Cafe OS process contexts remain incomplete.


## Detailed virtual access-fault diagnostics (v0.0.32b)
The virtual memory API now offers checked read/write variants that report a typed fault reason without changing the existing simple boolean API. Causes distinguish unmapped virtual pages, virtual permission denial, missing physical backing and 32-bit guest-address overflow. Espresso records the faulting effective address in DAR and stores this internal diagnostic category in `memory_fault`, separately from DSISR. Tests cover an unmapped load, a store through a read-only mapping and address overflow. The diagnostic category is not claimed to be a hardware-accurate DSISR encoding; exact Espresso exception syndrome bits and privileged MMU behavior remain future work.


## Alignment and per-instruction fault state (v0.0.33b)
The D-form integer load/store decoder now marks misaligned halfword/word accesses with the internal Alignment diagnostic and records the effective address in DAR. The execution core routes these failures to the Alignment exception rather than Data Storage. At the beginning of each instruction, the diagnostic memory-fault field is reset so a previous failed access cannot incorrectly classify a later instruction. Virtual instruction fetch reports 32-bit address-range overflow distinctly. Regression coverage includes an actual virtual lwz with a misaligned effective address, asserting the Alignment exception and DAR. The diagnostic enum remains an internal classification and does not claim exact hardware DSISR syndrome encoding.


## Expanded Espresso integer instruction set (v0.0.34b)
The X-form executor adds carry-aware add/subtract families (addc, subfc, adde, subfe, addze, subfze), negation, additional boolean operations (andc, eqv, nand), and sign-extension operations (extsb, extsh). The M-form executor adds rlwimi, rlwinm and rlwnm with PowerPC MSB-first mask numbering and optional CR0 recording. Tests exercise carry set/clear and carry-in behavior, logical results, sign extension, rotate/mask output, and the instruction path. This is still a subset of Espresso's PowerPC instruction set: overflow variants, many integer instructions, floating point, vector/paired-single operations, and full architectural corner cases remain unimplemented.


## Portable and installable build packages

GitHub Actions builds and tests Windows x64 and Linux x64, then creates:
- **Windows x64 ZIP:** portable development package containing the Win32 application, core library and headers.
- **Linux x64 TGZ:** portable core-library development package.
- **Linux x64 DEB:** installable core-library development package.

The Windows package does not require AVX or AVX2. The Linux package currently has no GUI because the only implemented frontend is Win32. These packages do not mean that commercial Wii U games can boot yet.


## Host memory budget groundwork

A separate thread-safe `HostMemoryBudget` counter supports bounded reservations for emulator-owned host allocations. `HostMemoryReservation` adds move-only RAII ownership so a reserved amount is returned automatically when a buffer/cache owner leaves scope. Tests cover limit enforcement, recovery after release, peak tracking, zero-byte operations, rejected reservations and move ownership. This is an accounting primitive only: existing subsystems have not yet been migrated to reserve/release through it, so it does not currently cap the entire process working set or guarantee recovery from system-wide out-of-memory conditions.
