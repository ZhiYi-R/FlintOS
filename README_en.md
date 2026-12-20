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

**FlintOS** is an open-source, portable C++20 operating system and symbolic math environment for graphing calculators (`ZhiYi-R/FlintOS`), diverged from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) (GPL-3.0). The hardware-independent `Core/` layer is decoupled via a compile-time zero-vtable PAL and currently ships with the **HP 39GII** hardware port and a native desktop **SDL2** port (including a `131×64 1bpp` compact mono preview).

> **Important**: flashing custom firmware carries the risk of data loss or bricking the device. Back up important data and keep a recovery path available.

## Current branch status

Main changes in this fork:

- Layered architecture separating the hardware-independent `Core/` software layer (desktop UI, built-in apps, config service, and zero-vtable static `Core/pal/` interfaces) from platform ports under `Ports/{hp39gii,host,sdl2}/`, enabling stub-free host UI tests and native desktop SDL2 execution (including `sdl2_compact=1` for `131×64 1bpp`);
- HP 39GII Bootloader and HAL use C++20, a type-safe register model, and static driver classes, featuring on-demand 3-tier Turbo DVFS (`131 / 262 / 320 MHz`), brownout/thermal throttling, a 100 Hz keypad ring FIFO, and first-24 KB VROM hot-page pinning;
- System provides a dual-mode `Gray4bpp` / `Mono1bpp` desktop UI with standard and compact adaptive layouts (`Apps` / `Files`+Text Viewer / `Term` / `Sys` / `Set` / `Info`) and live Chinese / English language switching in Settings;
- Build-time scripts generate both 12×12 4bpp anti-aliased and 16×16 1bpp CJK glyph tables from GNU Unifont and embed them in `.rodata`;
- Built-in native **Calc** (HP Prime-style 2D natural math editing & rendering, `SHIFT+F1` visual template palette, symbolic CAS, 2D/implicit plotter, $s$-domain plots, list statistics, and EE formulas) and standalone **3D Surface Plotter (`SurfaceApp`)** (with hidden-line removal and 2×2 Bayer ordered dithering on 1bpp); the pruned 40-file Giac CAS core and LibTomMath are built from source via Git submodules with no prebuilt `.libcpp` archives or GMP dependency;
- Unified **SCons 4.0+** build system for firmware, native host tools, and host regression tests (no CMake/Make required);
- Legacy KhiCAS UI, standalone MicroPython, Emu48, LittleFS, and QuickLZ have been removed.

## Feature overview

Core software layer (`Core/`, hardware-independent):

- Dual-mode `Gray4bpp` / `Mono1bpp` raster backends with standard and compact (`131×64`) adaptive desktop layouts;
- Bilingual (English / Chinese) UI with build-time generated CJK glyph tables;
- Native Calc (2D natural math, CAS, 2D/implicit plot, Bode/Root Locus/Nyquist, stats, EE formulas) and standalone 3D Surface Plotter (with 1bpp Bayer ordered dithering);
- Dual-slot `SystemConfig` persistence (contrast bounds, key legends, and power hints declared by the board PAL at compile time);
- Compile-time static-polymorphic `Core/pal/` interface (9 headers: `caps`, `compiler`, `display`, `fs`, `input`, `keymap`, `os`, `power`, `sysinfo`);
- Unified SCons 4.0+ build (`port=`, `sdl2`, and `sdl2_compact=1`).

HP 39GII port (`Ports/hp39gii/`):

- STMP3770 boot, on-demand 3-tier Turbo DVFS (`131 / 262 / 320 MHz`), UVLO brownout protection, interrupts, timers, RTC, and 100 Hz GPIO keyboard scanning;
- 4bpp double-buffered ST7586S LCDIF DMA grayscale driver with contrast adjustment;
- NAND/GPMI driver and dhara FTL;
- FatFs (`FF_FS_TINY`) filesystem;
- FreeRTOS multitasking with `vTaskResumeAllFast()` fast resume path;
- MMU virtual memory, ZRAM compressed swap, and first-24 KB VROM hot-page pinning;
- USB CDC serial debug console and USB MSC mass-storage mode;
- Inline C++ LLAPI/SWI system service interface.

USB NiMH battery charging is disabled at compile time by default (see “USB charging (HP 39GII)” below).

## Screenshots

Captured directly from the HP 39GII port firmware images via `Scripts/gen_screenshots.py` and `EmuGII.Cli` (256×127 4bpp grayscale, 2× nearest-neighbor upscaled to 512×254). All 10 screenshots live under [`Docs/Images/`](./Docs/Images/) and are embedded in the Chinese operation manual ([`Docs/manual/`](./Docs/manual/)).

| Bootloader Splash | Desktop Launcher (Apps) |
| :---: | :---: |
| ![Bootloader Splash](./Docs/Images/screen_boot.png) | ![Desktop Launcher](./Docs/Images/screen_desktop_apps.png) |
| **Calc 2D Natural Symbolic Integration** | **2D Function Plotter (Live Slope)** |
| ![Calc Symbolic Integration](./Docs/Images/screen_calc_cas.png) | ![2D Function Plotter](./Docs/Images/screen_plot2d.png) |
| **$s$-Domain Bode Plot** | **Standalone 3D Surface Plotter** |
| ![s-Domain Bode Plot](./Docs/Images/screen_sysplot_bode.png) | ![3D Surface Plotter](./Docs/Images/screen_surface3d.png) |

## Build

### Dependencies

You need:

- SCons 4.0 or newer (via `apt`/`dnf` or `uv tool install scons`);
- the ARM bare-metal toolchain `arm-none-eabi-gcc` (Arm GNU Toolchain 15.2.rel1 recommended);
- a host C/C++ compiler;
- Python 3.10+;
- [`uv`](https://docs.astral.sh/uv/) for the glyph-generation scripts;
- `pkg-config`;
- libusb 1.0 development files;
- Crypto++ development files.

Debian/Ubuntu example:

```bash
sudo apt-get update
sudo apt-get install -y scons g++ gcc-arm-none-eabi pkg-config \
  libusb-1.0-0-dev libcrypto++-dev python3 python3-pip wget xz-utils
python3 -m pip install --user uv
```

Fedora example:

```bash
sudo dnf install scons gcc-c++ arm-none-eabi-gcc pkgconf-pkg-config \
  libusb1-devel cryptopp-devel python3 uv
```

On Windows, install ARM GCC, Python 3.10+, SCons (`uv tool install scons` or `pip install scons`), and uv, and make sure they are on `PATH`. Windows builds use the prebuilt `edb.exe`, `elftosb.exe`, and `sb_loader.exe` in this repository. On non-Windows hosts, SCons builds the host-side `edb` and `sbtools` inside the build tree automatically.

Recommended Arm GNU Toolchain 15.2.rel1 download:

```text
https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-eabi.tar.xz
```

Add its `bin` directory to `PATH`. CI builds with Arm GNU Toolchain 15.2.rel1, and GCC 15.2 is the validated toolchain baseline for hardware testing.

### Get the source

```bash
git clone https://github.com/ZhiYi-R/FlintOS.git
cd FlintOS
# Initialize top-level submodules only; do NOT pass --recursive (TinyUSB nests 39 unrelated MCU SDKs)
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

Common build options (run `scons -h` to list all targets and options):

- `port=hp39gii`: select the target board port (defaults to `hp39gii`);
- `sdl2_compact=0|1`: build the `131×64 Mono1bpp` compact desktop SDL2 preview (default `0`);
- `usb_charging=0|1`: enable experimental HP 39GII USB NiMH battery charging (default `0` / disabled);
- `build_stamp="..."`: custom build stamp displayed in the System UI;
- `build_dir=build`: output directory for all artifacts (defaults to `build`; keeps source tree and submodules clean);
- `V=1`: print full compiler and linker commands.

Main output files:

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # HP 39GII bootloader / low-level service image
build/hp39gii/System/FlintOS-hp39gii.sys              # HP 39GII main system image
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # debug ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # debug ELF
build/compile_commands.json                           # clangd compilation database
build/sdl2/flintos-sdl2                               # optional desktop SDL2 binary (scons sdl2)
build/sdl2-compact/flintos-sdl2                       # 131×64 1bpp compact preview (scons sdl2 sdl2_compact=1)
```

To build and run the optional native desktop port (requires SDL2 development headers):

```bash
scons -j$(nproc) sdl2
./build/sdl2/flintos-sdl2 --data-dir ./flintos_data

# 131×64 Mono1bpp compact layout preview
scons -j$(nproc) sdl2 sdl2_compact=1
./build/sdl2-compact/flintos-sdl2 --data-dir ./flintos_data_compact
```

`sdl2` is excluded from default ARM targets so headless CI environments without SDL2 are unaffected.

### Build-time checks

Run all build-time checks and host regression tests in one command:

```bash
scons -j$(nproc) check
```

Or run individual checks:

```bash
scons reg_verify
scons check-memory-layout
scons check-mmu-asm
scons host-tests
scons edb-host
```

Where:

- `reg_verify` compiles the `static_assert` checks for the typed register model;
- `check-memory-layout` verifies that `sys.elf` `.data`/`.bss` does not overlap the fixed Giac slab range `0x02000000..0x02006FFF` and that `sys.elf` has no writable+executable (`RWX`) `LOAD` segment;
- `check-mmu-asm` verifies the OSLoader CP15 c1/c2 read-modify-write sequences and ARM926EJ-S CP15 c1 SBO bits (`[6:3]`);
- `host-tests` builds and runs all 8 native host regression tests covering flash bounds, FatFs mount state, VROM mappings, dual-mode `Gray4bpp`/`Mono1bpp` bilingual UI rendering, the 2D natural math editor, EE formulas, $s$-domain plots, and `TurboGovernor`;
- `edb-host` (non-Windows) builds the native host EDB flashing utility.

## Flashing/installation (HP 39GII)

The following operations modify calculator Flash memory. Back up important data first.

### Linux permissions

Most Linux systems need the udev rule:

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

### FlintOS or ExistOS is already installed

Connect the calculator, then run:

```bash
scons edb_flash_loader
scons edb_flash_sys
```

These targets flash the new OSLoader and the main FlintOS image respectively (`flint-edb` accepts both FlintOS and legacy ExistOS USB MSC devices).

### No working FlintOS / ExistOS on the calculator

1. Remove all batteries so the calculator is fully powered off;
2. hold `ON/C` while connecting USB;
3. the host should detect a HID device with VID:PID `066F:3770`;
4. run:

   ```bash
   scons flash
   ```

   This uses `sbloader` to download `OSLoader.sb` into RAM and run it;
5. after OSLoader starts, use `edb_flash_loader` and `edb_flash_sys` as above to write Flash.

## Basic use

### First boot

On the first boot, the system asks to format the Flash data area. Confirming the format erases FlintOS user data and then enters the main UI. When upgrading from ExistOS, `/existos_config.json` (or `.bak`) is read automatically and migrated to `/flintos_config.json` on the next save.

### System shortcuts

These shortcuts are available in most screens:

```text
ON + F5    erase data / format / recovery menu
ON + +     increase LCD contrast
ON + -     decrease LCD contrast
```

### Accessing internal storage

Hold `F2` before or immediately after power-on to enter USB MSC mode, then connect the calculator to a computer over USB. The internal storage appears as a USB drive. Always safely eject it before disconnecting to avoid filesystem corruption.

### Built-in apps & bilingual UI

From the `Apps` screen you can launch:

- **Calc**: native calculator featuring HP Prime-style 2D natural math editing & rendering (`SHIFT + F1` template palette for fractions, roots, integrals, sums, etc.), symbolic CAS (simplify/differentiate/integrate/solve), 2D explicit & implicit function plotting, and list statistics; press `HOME` to return to the desktop or `SHIFT + ON/C` to power off;
- **3D**: standalone 3D `z = f(x, y)` surface plotter with interactive rotation and zoom; press `APPS` to jump to Calc or `HOME` to return to the desktop;
- **Sys** / **Files** (+ Text Viewer) / **Term** / **Set** / **Info**: open `Set` -> `Language` to switch live between English and Chinese with persistent configuration storage.

## USB charging (HP 39GII)

> **Danger: this feature is only for rechargeable NiMH AAAA cells. Never enable it with alkaline cells, non-rechargeable lithium cells, or any other non-rechargeable battery. Incorrect use can cause leakage, overheating, fire, or device damage.**

USB charging is now disabled at compile time by default:

```bash
usb_charging=0
```

When disabled:

- the settings UI does not show `Enable Charge`;
- a stale `enable_charge: true` in the configuration file is forced to false while loading;
- saving the configuration never writes `enable_charge: true`;
- the Bootloader charging-control API keeps the hardware in the safe charging-disabled state.

If you fully understand the risk, have confirmed that suitable NiMH cells are installed, and accept responsibility for the experiment, you can explicitly build a charging-enabled firmware:

```bash
scons -j$(nproc) usb_charging=1 build_dir=build-charging
```

Do not distribute charging-enabled builds to users who may not understand this risk.

## Uninstalling and restoring the stock firmware (HP 39GII)

Before restoring the official firmware, the whole Flash usually needs to be erased; otherwise the vendor flashing tool may stop during formatting.

Enter the `ON + F5` menu in OSLoader or FlintOS and choose full-chip erase. **This operation is irreversible and erases all data in Flash.** Afterwards power the device on again and restore the official firmware with the vendor tool.

## Developer notes

- **Layered architecture**:
  - `Core/`: 100% hardware-independent layer (zero FreeRTOS / FatFs / LLAPI / fixed physical address dependencies), containing `Core/pal/*.hpp` (9 static link-time, zero-vtable PAL headers: `caps`, `compiler`, `display`, `fs`, `input`, `keymap`, `os`, `power`, `sysinfo`), `Core/ui/` (dual-mode `Gray4bpp`/`Mono1bpp` adaptive desktop UI and bilingual strings), `Core/services/` (dual-slot persistent config), and `Core/apps/` (native Calc and 3D Surface Plotter).
  - `Ports/hp39gii/`: HP 39GII board port containing `bootloader/` (OSLoader), `ld/` (linker scripts and `.bd`), `runtime/` (FreeRTOS, FatFs, CrashLog, VROM, and LLAPI runtime), and `pal/` (`pal_hp39gii.cpp` and `pal_hp39gii_keys.cpp` isolating the hardware matrix key enum).
  - `Ports/host/`: minimal host PAL linked by `Tests/host/` (`test_uicore`, `test_natural_edit`).
  - `Ports/sdl2/`: optional native desktop SDL2 port (`scons sdl2` / `sdl2_compact=1`), compiling `External/giac` (headless Giac CAS core) directly on x86_64 with no shim header.
- **Porting to a new board (e.g. modded HP 39gs with 2 MB Flash + SD NAND)**: add `Ports/<board>/pal/` with a `pal_config.hpp` defining board capabilities and `DisplaySpec` (`PixelFormat` `Mono1bpp`/`Gray4bpp`, contrast bounds, `Layout`, `Palette`, and `flush_x_align`, queried via `consteval caps()` and pruned via `if constexpr`), a `pal_keymap.hpp` defining compile-time keypad legends, help text, and semantic actions (`alpha_char`, `term_text`, `CalcAction`, `shortcut_hints`, `UiKeyLabels`, `calc_help`), map semantic `IndicatorState` to board annunciators, implement the 9 PAL headers (`caps`, `compiler`, `display`, `fs`, `input`, `keymap`, `os`, `power`, `sysinfo`), and wire a `Ports/<board>/SConscript`. The UI renderer specializes at compile time and automatically prunes or labels unsupported hardware features (e.g. `has_zram=false`, `has_swap=false`, `has_usb_charge=false`, `has_contrast=false`) with no changes to `Core/`.
- The fixed memory layout is part of the HP 39GII System/Giac ABI: `0x02000000..0x02006FFF` (28 KB) is reserved for the giac `tab16`/`tab24`/`tab32` slab pool, and System `.data`/`.bss` starts at `0x02007000`. Keep `Ports/hp39gii/ld/sys_ld.script`, `Ports/hp39gii/pal/pal_hp39gii.cpp` (`get_cas_slab()`), and `Scripts/check_memory_layout.py` aligned when changing these ranges.
- `Scripts/check_memory_layout.py` validates the ELF memory layout on the build host.
- All third-party dependencies are tracked as Git submodules under `External/` and `tools/`: customized forks use the `flint-*` prefix (`flint-giac`, `flint-libtommath`, `flint-freertos`, `flint-fatfs`, `flint-edb`, `flint-sbtools`), while unmodified dependencies point directly to upstream (`dlbeer/dhara`, `hathach/tinyusb`, `mattconte/tlsf`, `RT-Thread-packages/miniLZO`), all built from source via SCons.
- `Tests/host/SConscript` defines all native host regression tests and is run via `scons host-tests` or `scons check`.
- `default.nix` and `shell.nix` declare the current build dependencies for Nix.

## Acknowledgments & Upstream

FlintOS builds upon the work of many open-source projects:

- **[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)** and all [original contributors](https://github.com/ExistOS-Team/ExistOS-For-HP39GII/graphs/contributors) for the original HP 39GII OS, Bootloader/VM/LLAPI foundation, and `edb-unix`;
- **Bernard Parisse ([parisseb](https://github.com/parisseb))** for the Giac / Xcas / KhiCAS CAS engine;
- **Third-party libraries and tools**: [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel) (MIT), ChaN's [FatFs](https://github.com/abbrev/fatfs) (FatFs License), Ha Thach's [TinyUSB](https://github.com/hathach/tinyusb) (MIT), Daniel Beer's [Dhara FTL](https://github.com/dlbeer/dhara) (ISC), Matt Conte's [TLSF](https://github.com/mattconte/tlsf) (BSD), Markus Oberhumer's [miniLZO](http://www.oberhumer.com/opensource/lzo/) (GPL-2.0+), Tom St Denis's [LibTomMath](https://github.com/libtom/libtommath) (Public Domain), Amaury Pouly & Rockbox (`sbtools`, GPL-2.0+), and GNU Unifont.

## License

[GPL-3.0](./LICENSE)
