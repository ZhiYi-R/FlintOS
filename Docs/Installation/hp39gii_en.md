# HP 39GII Installation and Flashing

> Flashing custom firmware rewrites device Flash. Back up important data first.

This guide covers the **HP 39GII** (STMP3770 / ARM926EJ-S). For other models, see the root [README](../../README_en.md).

## Screenshots

| Bootloader Splash | Desktop Launcher (Apps) |
| :---: | :---: |
| ![Bootloader Splash](../Images/screen_boot.png) | ![Desktop Launcher](../Images/screen_desktop_apps.png) |
| **Calc 2D Natural Symbolic Integration** | **2D Function Plotter (Live Slope)** |
| ![Calc Symbolic Integration](../Images/screen_calc_cas.png) | ![2D Function Plotter](../Images/screen_plot2d.png) |
| **$s$-Domain Bode Plot** | **Standalone 3D Surface Plotter** |
| ![s-Domain Bode Plot](../Images/screen_sysplot_bode.png) | ![3D Surface Plotter](../Images/screen_surface3d.png) |

Additional screenshots are under [`Docs/Images/`](../Images/) and embedded in the Chinese operation manual ([`Docs/manual/`](../manual/)).

## Build outputs

Install the build dependencies listed in the root README, then compile:

```bash
scons -j$(nproc)
```

Default outputs:

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # Bootloader image
build/hp39gii/System/FlintOS-hp39gii.sys              # System image
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # Bootloader debug ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # System debug ELF
```

## Linux udev rule

To access the ROM recovery device `066F:3770` and FlintOS HID device `CAFE:4008` without `sudo`:

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

## Updating firmware

* **Running FlintOS**: hold `F2` or `F3` during boot (or send reboot-to-bootloader from FlintOS Manager) to enter maintenance mode, refresh the device list, and flash `OSLoader.sb` and `FlintOS.sys` from FlintOS Manager.
* **Upgrading from ExistOS or older EDB firmware**:

```bash
scons edb_flash_loader
scons edb_flash_sys
```

## First-time install and recovery

1. Remove all batteries so the calculator is powered off;
2. Hold `ON/C` while plugging in USB and confirm `066F:3770` appears;
3. Run `scons flash` or use BootROM RAM boot in FlintOS Manager to load `OSLoader.sb` into RAM;
4. Hold `F3` as `OSLoader.sb` starts to enter maintenance mode, then refresh and flash `OSLoader.sb` and `FlintOS.sys` from FlintOS Manager.

## First boot

The first boot prompts to format the Flash data partition. Upgrading from ExistOS reads `/existos_config.json` and `.bak`, migrating to `/flintos_config.json` on the next save.

## Shortcuts and file access

```text
ON + F5    erase data / format / recovery menu
ON + +     increase LCD contrast
ON + -     decrease LCD contrast
```

Hold `F2` or `F3` at power-on to enter Bootloader maintenance mode for flashing, NAND backup/restore, and read-only file browsing; press `VIEWS` to reboot. In OS mode, plug in USB and manage files directly in FlintOS Manager.

## USB charging

> **Danger: rechargeable NiMH AAA cells only. Enabling with alkaline, primary lithium, or other non-rechargeable cells can cause leakage, overheating, fire, or device damage.**

USB charging is disabled by default (`usb_charging=0`): `Enable Charge` is hidden in Settings, stale `enable_charge: true` entries are forced off on load and omitted on save, and Bootloader keeps the charger powered down.

If using compatible NiMH cells, build explicitly with:

```bash
scons -j$(nproc) usb_charging=1 build_dir=build-charging
```

## Restoring stock firmware

Erase the full Flash before restoring official firmware so the vendor updater can format cleanly. Select full-chip erase in the `ON + F5` menu (**irreversible, erases all Flash data**), reboot, and run the official updater.
