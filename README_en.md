<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/flintos-banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="Docs/Images/flintos-banner-light.svg">
    <img alt="FlintOS" src="Docs/Images/flintos-banner-light.svg" width="560">
  </picture>
</p>

<p align="center">
  <a href="./README.md">中文 README</a>
</p>

**FlintOS** is an open-source C++20 operating system and symbolic math environment for graphing calculators (GPL-3.0), derived from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII). The hardware-independent `Core/` layer communicates through a static compile-time PAL; current ports cover **HP 39GII**, **HP Prime G1 Rev.C**, and a desktop **SDL2** runner.

> **Note**: flashing custom firmware rewrites device Flash. Back up important data first.

## Feature overview

Core layer and frontends (`Core/`, `Frontends/`):

- `Gray4bpp`, `Mono1bpp`, and `RGB565` rendering with standard, `131×64` compact, and `320×240` touch frontends (`Apps`, `Files` + text viewer, `Term`, `Sys`, `Set`, `Info`);
- Bilingual (English / Chinese) UI with live switching in Settings, using 12×12 4bpp anti-aliased and 16×16 1bpp CJK glyph tables generated from GNU Unifont at build time;
- Native **Calc**: 2D natural math editing and rendering, `SHIFT+F1` template palette, symbolic CAS, 2D explicit/implicit plotting, $s$-domain plots (Bode / Root Locus / Nyquist), list statistics, and 196 EE formulas;
- Standalone **3D Surface Plotter (`SurfaceApp`)** with hidden-line removal and 2×2 Bayer ordered dithering on 1bpp;
- Unified **FHID v1** USB HID protocol and foreground `RemoteCalc` service for remote evaluation, device info queries, and OTA flashing;
- Dual-slot `SystemConfig` persistence with board-declared contrast bounds, key legends, and capability flags;
- Pruned Giac 1.4.9 and LibTomMath compiled from source via Git submodules;
- **SCons 4.0+** build for firmware, host tools, and host regression tests.

HP 39GII port (`Ports/hp39gii/`):

- STMP3770 Bootloader and C++20 typed register drivers with 3-tier DVFS (`131 / 262 / 320 MHz`), brownout/thermal throttling, RTC, and a 100 Hz GPIO keypad ring FIFO;
- Display-off standby on USB 5V power (idle timeout or manual power-off wakes on any key press with app state preserved); battery power-off blanks the LCD before cutting rails;
- 4bpp double-buffered ST7586S LCDIF DMA driver with contrast control;
- NAND/GPMI driver, dhara FTL, and FatFs (`FF_FS_TINY`);
- FreeRTOS multitasking with `vTaskResumeAllFast()`;
- MMU virtual memory, ZRAM compressed swap, and first-24 KB VROM hot-page pinning;
- TinyUSB composite device (`CAFE:4007`): CDC debug console, MSC mass-storage mode, and FHID v1 HID interface;
- Inline C++ LLAPI/SWI system service interface;
- USB NiMH charging is disabled at compile time by default; see [HP 39GII installation guide](./Docs/Installation/hp39gii_en.md#usb-charging).

HP Prime Rev.C port (`Ports/Prime/RevC/`):

- Samsung S3C2416 (ARM926EJ-S) Stage-2 Loader and Stage-3 OS paired with the `320×240 RGB565` touch frontend (`Frontends/prime/`);
- Both stages expose pure USB HID (FHID v1, `CAFE:4005` / `CAFE:4004`), driven by `Scripts/prime_tool.py` (Linux `hidraw`) for device info, RAM boot, OTA flashing, read-only NAND dumps, FAT formatting, and remote evaluation.

## Installation and screenshots

Per-model flashing guides, recovery procedures, and screenshots:

- [HP 39GII](./Docs/Installation/hp39gii_en.md) (EDB flashing, ROM HID recovery, USB charging, and stock restore)
- [HP Prime G1 Rev.C](./Docs/Installation/prime-revc_en.md) (`BXCBOOT0` recovery mode, `Scripts/prime_tool.py` OTA flashing, and stock restore)

## Build

### Dependencies

- SCons 4.0+;
- `arm-none-eabi-gcc` (Arm GNU Toolchain 15.2.rel1 recommended);
- host C/C++ compiler;
- Python 3.10+;
- [`uv`](https://docs.astral.sh/uv/) (for glyph-generation scripts);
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

Arm GNU Toolchain 15.2.rel1 (used by CI):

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

Common options (`scons -h` lists all targets and flags):

- `port=hp39gii|Prime/RevC`: target board port (default `hp39gii`);
- `sdl2_compact=0|1`: build the `131×64 Mono1bpp` compact SDL2 preview (default `0`);
- `sdl2_prime=0|1`: build the `320×240 RGB565` HP Prime touch SDL2 preview (default `0`);
- `usb_charging=0|1`: experimental HP 39GII USB NiMH charging (default `0`);
- `build_stamp="..."`: custom build string shown in the UI;
- `build_dir=build`: output directory (default `build`);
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
```

Build and run the desktop SDL2 port (requires SDL2 development headers):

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
- `check-mmu-asm`: checks OSLoader CP15 c1/c2 read-modify-write sequences and ARM926EJ-S CP15 c1 SBO bits (`[6:3]`);
- `host-tests`: runs 12 host tests covering flash bounds, FatFs mount state, VROM mappings, gray/mono bilingual UI rendering, 2D natural math editing, EE formulas, $s$-domain plots, `TurboGovernor`, `SystemState`, `SurfaceState`, `CalcState`, and FHID v1 / `RemoteCalc`;
- `edb-host` (non-Windows): builds the native EDB flashing tool.

## Basic use

- **Calc**: 2D natural math editor (`SHIFT + F1` templates), symbolic CAS, 2D explicit/implicit plotting, and list statistics; `HOME` returns to the desktop, `SHIFT + ON/C` powers off (enters display-off standby on USB 5V);
- **3D**: `z = f(x, y)` surface plotter with arrow-key rotation and zoom; `APPS` switches to Calc, `HOME` returns to the desktop;
- **Sys / Files / Term / Set / Info**: switch live between English and Chinese under `Set` -> `Language`.

## Developer notes

- **Layout**:
  - `Core/`: hardware-independent layer containing `pal/` (10 static link-time headers: `caps`, `compiler`, `display`, `fs`, `input`, `keymap`, `os`, `power`, `sysinfo`, `touch`), `gfx/`, `input/`, `protocol/`, `services/`, `system/`, and `apps/`;
  - `Frontends/`: UI frontends (`classic/` for 4bpp/1bpp keypad devices, `prime/` for 320×240 RGB565 touch, and shared `common/` assets/fonts);
  - `Ports/hp39gii/`: HP 39GII port (`bootloader/`, `ld/`, `runtime/`, `pal/`);
  - `Ports/Prime/RevC/`: HP Prime G1 Rev.C port (`bootloader/`, `drivers/`, `ld/`, `runtime/`, `pal/`);
  - `Ports/host/`: minimal host PAL linked by `Tests/host/`;
  - `Ports/sdl2/`: optional desktop SDL2 port (`scons sdl2`, `sdl2_compact=1`, `sdl2_prime=1`).
- **Porting a new board**: add `Ports/<board>/pal/` and `SConscript`, declare `Caps` and `DisplaySpec` (pixel format, contrast bounds, layout, palette, flush alignment) in `pal_config.hpp`, declare keypad legends and actions in `pal_keymap.hpp`, and implement the interfaces in `Core/pal/pal.hpp` (plus optional `touch.hpp`). Unsupported capabilities are pruned via `if constexpr`.
- **HP 39GII memory layout**: `0x02000000..0x02006FFF` (28 KB) is reserved for the Giac `tab16`/`tab24`/`tab32` slab pool; System `.data`/`.bss` starts at `0x02007000`. Keep `Ports/hp39gii/ld/sys_ld.script`, `Ports/hp39gii/pal/pal_hp39gii.cpp` (`get_cas_slab()`), and `Scripts/check_memory_layout.py` in sync.
- **Submodules**: third-party sources live under `External/` and `tools/`. Customized forks use the `flint-*` prefix (`flint-giac`, `flint-libtommath`, `flint-freertos`, `flint-fatfs`, `flint-edb`, `flint-sbtools`); unmodified libraries track upstream directly (`dlbeer/dhara`, `hathach/tinyusb`, `mattconte/tlsf`, `RT-Thread-packages/miniLZO`).
- **Tests and Nix**: host tests are defined in `Tests/host/SConscript`; `default.nix` and `shell.nix` declare build dependencies.

## Acknowledgments & Upstream

FlintOS builds on the following open-source projects:

- **[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)** and [original contributors](https://github.com/ExistOS-Team/ExistOS-For-HP39GII/graphs/contributors) for the HP 39GII OS, Bootloader/VM/LLAPI architecture, and `edb-unix`;
- **Bernard Parisse ([parisseb](https://github.com/parisseb))** for Giac / Xcas / KhiCAS;
- **Third-party libraries and tools**: [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel) (MIT), ChaN's [FatFs](https://github.com/abbrev/fatfs) (FatFs License), Ha Thach's [TinyUSB](https://github.com/hathach/tinyusb) (MIT), Daniel Beer's [Dhara FTL](https://github.com/dlbeer/dhara) (ISC), Matt Conte's [TLSF](https://github.com/mattconte/tlsf) (BSD), Markus Oberhumer's [miniLZO](http://www.oberhumer.com/opensource/lzo/) (GPL-2.0+), Tom St Denis's [LibTomMath](https://github.com/libtom/libtommath) (Public Domain), Amaury Pouly & Rockbox (`sbtools`, GPL-2.0+), and GNU Unifont.

## License

[GPL-3.0](./LICENSE)
