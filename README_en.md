<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/flintos-banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="Docs/Images/flintos-banner-light.svg">
    <img alt="FlintOS" src="Docs/Images/flintos-banner-light.svg" width="560">
  </picture>
</p>

<p align="center">
  <a href="./LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/License-GPL--3.0-blue.svg"></a>
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg">
  <a href="https://github.com/ZhiYi-R/FlintOS/actions/workflows/build.yml"><img alt="Nightly Build" src="https://github.com/ZhiYi-R/FlintOS/actions/workflows/build.yml/badge.svg"></a>
</p>

<p align="center">
  <a href="./README.md">中文 README</a> ·
  <a href="./Docs/Guide/README.md">User Guide &amp; Reference (ZH)</a>
</p>

**FlintOS** is an open-source C++20 operating system and symbolic math environment for graphing calculators, licensed under GPL-3.0 and derived from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII). The hardware-independent `Core/` layer communicates through a static compile-time PAL; current ports cover **HP 39GII**, **HP Prime G1 Rev.C**, and a desktop **SDL2** runner.

> **Note**: flashing custom firmware rewrites device Flash. Back up important data first.

## Supported devices and installation

| Model | Installation Guide | Preview |
| :---: | :---: | :---: |
| **HP 39GII** | [HP 39GII Guide](./Docs/Installation/hp39gii_en.md) | <img src="./Docs/Images/screen_desktop_apps.png" width="320" alt="HP 39GII preview"> |
| **HP Prime G1 Rev.C** | [HP Prime G1 Rev.C Guide](./Docs/Installation/prime-revc_en.md) | <img src="./Docs/Images/prime_desktop_apps.png" width="320" alt="HP Prime G1 Rev.C preview"> |

## Feature overview

Core layer and frontends under `Core/` and `Frontends/`:

- `Gray4bpp`, `Mono1bpp`, and `RGB565` rendering with standard, `131×64` compact, and `320×240` touch frontends; 2×4 desktop launcher for 7 standalone apps plus `Files`, text viewer, `Term`, `Sys`, `Set`, and `Info`;
- Bilingual English / Chinese UI with live switching in Settings, using 12×12 4bpp anti-aliased and 16×16 1bpp CJK glyph tables generated from GNU Unifont at build time;
- Native **Calc**: 2D natural math editing and rendering, `SHIFT+F1` template palette, symbolic CAS, `F<>D` rectangular/polar complex toggle, 2D explicit/implicit plotting, and list statistics;
- Standalone **3D Surface Plotter (`SurfaceApp`)** with hidden-line removal and 2×2 Bayer ordered dithering on 1bpp;
- Standalone **EE Workbench (`EeApp`)**: 196 EE formulas with reverse solver, 8th-order $s$-domain Bode/Root Locus/Nyquist + 2nd-order step metrics, Mason's gain formula block diagram reducer (8 exam presets + node-equation fallback), and zero-CAS circuit/phasor/RLC/transmission-line tools;
- Standalone **Solver (`SolverApp`)** & **Matrix (`MatrixApp`)**: degree 2–8 polynomial complex roots, 2×2–5×5 complex AC linear systems, nonlinear & ODE/RK4 solving; `M1–M9` real/complex/symbolic `s` matrix editor with 10 operations including state-space resolvent `(sI-A)^-1`;
- Standalone **Probability & Stats (`ProbApp`)** & **Engineering Reference (`RefApp`)**: 9 distributions (including comm $Q(x)/Q^{-1}(p)$), 5 hypothesis tests with CIs, 1/2-var CSV stats & regression; 8–64 bit base/bit ops, IEEE-754 float32 codec, UART/timer divider, dBm/wavelength/dB converters, and 16 EE constants, all linked via `AppHandoff`;
- USB HID **FHID v2** protocol and foreground `RemoteCalc` service for remote evaluation, telemetry, file management, flashing, and backups; see [Docs/FHID.md](./Docs/FHID.md);
- Dual-slot `SystemConfig` persistence with board-declared contrast bounds, key legends, and capability flags;
- Pruned Giac 1.4.9 and LibTomMath compiled from source via Git submodules;
- **SCons 4.0+** build for firmware, host tools, and host regression tests.

HP 39GII port under `Ports/hp39gii/`:

- STMP3770 Bootloader and C++20 typed register drivers with `131 / 262 / 320 MHz` 3-tier DVFS, brownout/thermal throttling, RTC, and a 100 Hz GPIO keypad ring FIFO;
- Display-off standby on USB 5V power where idle timeout or manual power-off wakes on any key press with app state preserved; battery power-off blanks the LCD before cutting rails;
- 4bpp double-buffered ST7586S LCDIF DMA driver with contrast control;
- NAND/GPMI driver, dhara FTL, and FatFs `FF_FS_TINY`;
- FreeRTOS multitasking with `vTaskResumeAllFast()`;
- MMU virtual memory, ZRAM compressed swap, and first-24 KB VROM hot-page pinning;
- TinyUSB HID interface `CAFE:4008`: telemetry, remote evaluation, and file read/write in OS mode; flashing, read-only file browsing, and NAND backup/restore in maintenance mode; kernel logs on hardware UART;
- Inline C++ LLAPI/SWI system service interface;
- USB NiMH charging is disabled at compile time by default; see the [HP 39GII installation guide](./Docs/Installation/hp39gii_en.md#usb-charging).

HP Prime Rev.C port under `Ports/Prime/RevC/`:

- Samsung S3C2416 Stage-2 Loader and Stage-3 OS paired with the `320×240 RGB565` touch frontend under `Frontends/prime/`;
- Both Stage-2 Loader (`CAFE:400A`) and Stage-3 OS (`CAFE:4009`) use USB HID, driven by FlintOS Manager or `Scripts/prime_tool.py` for flashing, RAM boot, NAND dumps, FAT16 formatting, file management, and remote evaluation.

## Build

### Dependencies

- SCons 4.0+;
- `arm-none-eabi-gcc`, Arm GNU Toolchain 15.2.rel1 recommended;
- host C/C++ compiler;
- Python 3.10+;
- [`uv`](https://docs.astral.sh/uv/) for glyph-generation scripts;
- `pkg-config`, libusb 1.0 dev headers, Crypto++ dev headers.

Debian/Ubuntu:

```bash
sudo apt-get update
sudo apt-get install -y scons g++ gcc-arm-none-eabi pkg-config \
  libusb-1.0-0-dev libcrypto++-dev python3 python3-pip wget xz-utils
python3 -m pip install --user uv
```

Fedora:

```bash
sudo dnf install scons gcc-c++ arm-none-eabi-gcc pkgconf-pkg-config \
  libusb1-devel cryptopp-devel python3 uv
```

On Windows, install ARM GCC, Python 3.10+, SCons, and uv on `PATH`; builds use the prebuilt `edb.exe`, `elftosb.exe`, and `sb_loader.exe` in `tools/`. Linux/macOS compile host-side `edb` and `sbtools` automatically in the build tree.

Arm GNU Toolchain 15.2.rel1 used by CI:

```text
https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-eabi.tar.xz
```

### Get the source

```bash
git clone https://github.com/ZhiYi-R/FlintOS.git
cd FlintOS
# Initialize top-level submodules only; TinyUSB nests 39 unrelated MCU SDK submodules
git submodule update --init --depth 1
```

### Compile

Linux/macOS:

```bash
scons -j$(nproc)
```

Windows:

```powershell
scons -j$env:NUMBER_OF_PROCESSORS
```

Common options; run `scons -h` for the full list:

- `port=hp39gii|Prime/RevC`: target board port, default `hp39gii`;
- `sdl2_compact=0|1`: build the `131×64 Mono1bpp` compact SDL2 preview, default `0`;
- `sdl2_prime=0|1`: build the `320×240 RGB565` HP Prime touch SDL2 preview, default `0`;
- `usb_charging=0|1`: experimental HP 39GII USB NiMH charging, default `0`;
- `build_stamp="..."`: custom build string shown in the UI;
- `build_dir=build`: output directory, default `build`;
- `V=1`: print full compiler and linker commands.

Main outputs:

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # HP 39GII Bootloader image
build/hp39gii/System/FlintOS-hp39gii.sys              # HP 39GII System image
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # Bootloader debug ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # System debug ELF
build/Prime/RevC/FlintOS-prime-revc-bootloader.rom    # HP Prime Rev.C Stage-2 Loader
build/Prime/RevC/FLINTOS.ROM                          # HP Prime Rev.C Stage-3 OS image
build/compile_commands.json                           # clangd compilation database
build/sdl2/flintos-sdl2                               # optional desktop SDL2 binary
build/sdl2-compact/flintos-sdl2                       # 131×64 1bpp compact preview
build/sdl2-prime/flintos-sdl2                         # 320×240 RGB565 touch preview
build/manual/FlintOS-Operation-Manual.pdf             # optional Chinese Operation Manual PDF (`scons manual`)
build/manual/FlintOS-Function-Manual.pdf              # optional Chinese Function Manual PDF (`scons manual`)
```

Build and run the desktop SDL2 port; requires SDL2 development headers:

```bash
scons -j$(nproc) sdl2
./build/sdl2/flintos-sdl2 --data-dir ./flintos_data

# 131×64 Mono1bpp compact layout preview
scons -j$(nproc) sdl2 sdl2_compact=1
./build/sdl2-compact/flintos-sdl2 --data-dir ./flintos_data_compact

# 320×240 RGB565 HP Prime touch preview
scons -j$(nproc) sdl2 sdl2_prime=1
./build/sdl2-prime/flintos-sdl2 --data-dir ./flintos_data_prime
```

### Build-time checks

```bash
scons -j$(nproc) check
```

Individual targets: `reg_verify`, `check-memory-layout`, `check-mmu-asm`, `host-tests`, `edb-host`.

- `reg_verify`: compiles `static_assert` checks for the typed register model;
- `check-memory-layout`: verifies `sys.elf` `.data`/`.bss` stays clear of the Giac slab range `0x02000000..0x02006FFF` and contains no `RWX` `LOAD` segments;
- `check-mmu-asm`: checks OSLoader CP15 c1/c2 read-modify-write sequences and ARM926EJ-S CP15 c1 SBO bits `[6:3]`;
- `host-tests`: runs 20 host tests covering flash bounds, FatFs mount state, VROM mappings, bootloader codecs, gray/mono bilingual UI rendering, 2D natural math editing, EE formulas, $s$-domain plots, Mason block diagram reduction, `EE`/`Solver`/`Matrix`/`Prob`/`Ref`/`Surface`/`Calc`/`System` state machines, `TurboGovernor`, FHID v2, and `RemoteCalc`;
- `edb-host`: builds the legacy EDB tool on non-Windows hosts.

## Basic use

See the Chinese [User Guide](./Docs/Guide/README.md) for desktop navigation, Calc 2D natural math editing, 2D plotting, $s$-domain plots, list statistics, EE formulas, and the 3D surface plotter.

## Developer notes

- **Layout**:
  - `Core/`: hardware-independent layer with `gfx/`, `input/`, `protocol/`, `services/`, `system/`, `apps/`, and 10 static link-time headers in `pal/`: `caps`, `compiler`, `display`, `fs`, `input`, `keymap`, `os`, `power`, `sysinfo`, and `touch`;
  - `Frontends/`: UI frontends comprising `classic/` for 4bpp/1bpp keypad devices, `prime/` for 320×240 RGB565 touch, and shared `common/` assets and fonts;
  - `Ports/hp39gii/`: HP 39GII port with `bootloader/`, `ld/`, `runtime/`, and `pal/`;
  - `Ports/Prime/RevC/`: HP Prime G1 Rev.C port with `bootloader/`, `drivers/`, `ld/`, `runtime/`, and `pal/`;
  - `Ports/host/`: minimal host PAL linked by `Tests/host/`;
  - `Ports/sdl2/`: optional desktop SDL2 port supporting `sdl2`, `sdl2_compact=1`, and `sdl2_prime=1`.
- **Porting a new board**: add `Ports/<board>/pal/` and `SConscript`, declare `Caps` and `DisplaySpec` pixel format, contrast bounds, layout, palette, and flush alignment in `pal_config.hpp`, declare keypad legends and actions in `pal_keymap.hpp`, and implement the interfaces in `Core/pal/pal.hpp` plus optional `touch.hpp`. Unsupported capabilities are pruned via `if constexpr`.
- **HP 39GII memory layout**: `0x02000000..0x02006FFF`, 28 KB, is reserved for the Giac `tab16`/`tab24`/`tab32` slab pool; System `.data`/`.bss` starts at `0x02007000`. Keep `Ports/hp39gii/ld/sys_ld.script`, `get_cas_slab()` in `Ports/hp39gii/pal/pal_hp39gii.cpp`, and `Scripts/check_memory_layout.py` in sync.
- **Submodules**: third-party sources live under `External/` and `tools/`. Customized forks use the `flint-*` prefix: `flint-giac`, `flint-libtommath`, `flint-freertos`, `flint-fatfs`, `flint-edb`, and `flint-sbtools`; unmodified libraries track upstream directly: `dlbeer/dhara`, `hathach/tinyusb`, `mattconte/tlsf`, and `RT-Thread-packages/miniLZO`.
- **Tests and Nix**: host tests are defined in `Tests/host/SConscript`; `default.nix` and `shell.nix` declare build dependencies.

## Acknowledgments & Upstream

FlintOS builds on the following open-source projects:

- **[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)** and [original contributors](https://github.com/ExistOS-Team/ExistOS-For-HP39GII/graphs/contributors) for the HP 39GII OS, Bootloader/VM/LLAPI architecture, and `edb-unix`;
- **Bernard Parisse, [parisseb](https://github.com/parisseb)** for Giac / Xcas / KhiCAS;
- **Third-party libraries and tools**: [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel) — MIT, ChaN's [FatFs](https://github.com/abbrev/fatfs) — FatFs License, Ha Thach's [TinyUSB](https://github.com/hathach/tinyusb) — MIT, Daniel Beer's [Dhara FTL](https://github.com/dlbeer/dhara) — ISC, Matt Conte's [TLSF](https://github.com/mattconte/tlsf) — BSD, Markus Oberhumer's [miniLZO](http://www.oberhumer.com/opensource/lzo/) — GPL-2.0+, Tom St Denis's [LibTomMath](https://github.com/libtom/libtommath) — Public Domain, Amaury Pouly & Rockbox `sbtools` — GPL-2.0+, and GNU Unifont.

## License

[GPL-3.0](./LICENSE)
