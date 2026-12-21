# HP Prime G1 Rev.C Installation and Flashing

> Flashing custom firmware rewrites device Flash. Back up stock firmware and important data first.

This guide covers the **HP Prime G1 Rev.C** (Samsung S3C2416 / ARM926EJ-S, hardware revision C). For other models, see the root [README](../../README_en.md).

## Screenshots

| Desktop Launcher (Apps) | 2D Math Template Palette |
| :---: | :---: |
| ![Prime Desktop Launcher](../Images/prime_desktop_apps.png) | ![Prime 2D Math Templates](../Images/prime_calc_templates.png) |
| **Calc 2D Natural Symbolic Integration** | **2D Function Plotter (Live Slope)** |
| ![Prime Calc Symbolic Integration](../Images/prime_calc_cas.png) | ![Prime 2D Function Plotter](../Images/prime_plot2d.png) |
| **$s$-Domain Bode Plot** | **Standalone 3D Surface Plotter** |
| ![Prime s-Domain Bode Plot](../Images/prime_sysplot_bode.png) | ![Prime 3D Surface Plotter](../Images/prime_surface3d.png) |

## Build outputs

```bash
scons -j$(nproc) port=Prime/RevC
```

Default outputs:

```text
build/Prime/RevC/FlintOS-prime-revc-bootloader.rom    # Stage-2 Loader (1 MiB boot slot)
build/Prime/RevC/FLINTOS.ROM                          # Stage-3 OS image
build/Prime/RevC/FlintOS-prime-revc-loader.elf        # Stage-2 debug ELF
build/Prime/RevC/FlintOS-prime-revc.elf               # Stage-3 debug ELF
```

Relevant build flags:

- `prime_nand_ro=1`: lock NAND read-only at compile time;
- `prime_bl_gpio=1`: drive backlight (`GPB1`) as plain GPIO instead of Timer 1 PWM.

## Flashing tool (`Scripts/prime_tool.py`)

`Scripts/prime_tool.py` is a native Linux USB client:

- Recovery mode (`BXCBOOT0`, `03f0:0441`): uses `usbdevfs` to access only the first 1 MiB boot slot, leaving `PRIME_MASTER.DAT`, `PRIME_APP.DAT`, and `BXCBOOT0` itself untouched;
- FlintOS runtime (FHID v1 over `hidraw`):
  - `cafe:4005`: Stage-2 Loader pure HID interface;
  - `cafe:4004`: Stage-3 OS pure HID interface.

If your user lacks access to `/dev/hidraw*` or USB devices, run with `sudo` or add udev rules for `03f0:0441`, `cafe:4004`, and `cafe:4005`.

## First-time installation

### 1. Enter BXCBOOT0 recovery mode and probe

Connect USB, hold `Symb`, and press the rear `Reset` pinhole to enter recovery mode (`03f0:0441` in `lsusb`). Start with a read-only probe:

```bash
python3 Scripts/prime_tool.py rec-probe
```

### 2. Flash Stage-2 Loader

Validate the image locally (`--dry-run`), then write the 1 MiB boot slot:

```bash
python3 Scripts/prime_tool.py rec-flash build/Prime/RevC/FlintOS-prime-revc-bootloader.rom --dry-run
python3 Scripts/prime_tool.py rec-flash build/Prime/RevC/FlintOS-prime-revc-bootloader.rom
```

The device reboots into Stage-2 Loader (`cafe:4005`). If a valid Stage-3 image is present it boots automatically; hold `Symb` or `Apps` during boot to stay in the Stage-2 Loader menu.

### 3. (Optional) Format FAT16 volume

If the FAT16 volume (`0x00502000+`) is unformatted, run from Stage-2 Loader (**erases user data**):

```bash
python3 Scripts/prime_tool.py format-fat --yes
```

### 4. Flash Stage-3 OS

```bash
python3 Scripts/prime_tool.py ota build/Prime/RevC/FLINTOS.ROM
```

When run against Stage-3 OS, `ota` automatically reboots into Stage-2, flashes the image, verifies CRC32, and boots the updated OS.

## Updates and common commands

```bash
# Query device telemetry (clocks, memory, NAND, FAT16, battery)
python3 Scripts/prime_tool.py info

# Load Stage-3 into DDR RAM without writing Flash
python3 Scripts/prime_tool.py boot build/Prime/RevC/FLINTOS.ROM

# Evaluate an expression on foreground Calc over HID
python3 Scripts/prime_tool.py calc "integrate(sin(x)^2, x)"

# Reboot running FlintOS into Stage-2 Loader
python3 Scripts/prime_tool.py bootloader

# Read-only dump of virtual NAND (example: first 1 MiB)
python3 Scripts/prime_tool.py dump-nand backup_boot.bin --offset 0x0 --size 0x100000

# Non-destructive RW/ECC self-test on the last virtual NAND block
python3 Scripts/prime_tool.py nand-test
```

## Restoring stock firmware

Enter `BXCBOOT0` recovery mode (`03f0:0441`) and restore from the official HP Prime G1 firmware `.zip` or `PRIME_OS.ROM`:

```bash
python3 Scripts/prime_tool.py rec-restore /path/to/official_firmware.zip --dry-run
python3 Scripts/prime_tool.py rec-restore /path/to/official_firmware.zip
```
