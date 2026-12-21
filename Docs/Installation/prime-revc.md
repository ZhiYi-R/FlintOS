# HP Prime G1 Rev.C 安装与刷写说明

> 刷写自定义固件会改写设备 Flash，操作前请先备份原厂固件与重要数据。

本文适用于 **HP Prime G1 Rev.C**（Samsung S3C2416 / ARM926EJ-S，硬件版本 C）。其他机型请返回根目录 [README](../../README.md) 查看对应说明。

## 界面截图

| 桌面应用（Apps） | 2D 数学模板面板 |
| :---: | :---: |
| ![Prime 桌面应用](../Images/prime_desktop_apps.png) | ![Prime 2D 数学模板](../Images/prime_calc_templates.png) |
| **Calc 2D 自然数学符号积分** | **2D 函数绘图（实时斜率）** |
| ![Prime Calc 符号积分](../Images/prime_calc_cas.png) | ![Prime 2D 函数绘图](../Images/prime_plot2d.png) |
| **$s$ 域控制系统波特图** | **独立 3D 曲面绘图** |
| ![Prime s 域波特图](../Images/prime_sysplot_bode.png) | ![Prime 3D 曲面绘图](../Images/prime_surface3d.png) |

## 构建产物

```bash
scons -j$(nproc) port=Prime/RevC
```

默认输出：

```text
build/Prime/RevC/FlintOS-prime-revc-bootloader.rom    # Stage-2 Loader（1 MiB 引导槽）
build/Prime/RevC/FLINTOS.ROM                          # Stage-3 OS 镜像
build/Prime/RevC/FlintOS-prime-revc-loader.elf        # Stage-2 调试 ELF
build/Prime/RevC/FlintOS-prime-revc.elf               # Stage-3 调试 ELF
```

常用构建选项：

- `prime_nand_ro=1`：编译期将 NAND 锁定为只读；
- `prime_bl_gpio=1`：使用普通 GPIO 驱动背光（`GPB1`），而非 Timer 1 PWM。

## 刷机工具（`Scripts/prime_tool.py`）

`Scripts/prime_tool.py` 是面向 Linux 的原生 USB 工具：

- 恢复模式（`BXCBOOT0`，`03f0:0441`）：通过 `usbdevfs` 读写前 1 MiB 引导槽，不触碰 `PRIME_MASTER.DAT` / `PRIME_APP.DAT` 及 `BXCBOOT0` 本身；
- FlintOS 运行态（FHID v1，`hidraw`）：
  - `cafe:4005`：Stage-2 Loader 纯 HID 接口；
  - `cafe:4004`：Stage-3 OS 纯 HID 接口。

如果当前用户没有 `/dev/hidraw*` 或 USB 设备访问权限，可先用 `sudo` 运行或为 `03f0:0441`、`cafe:4004`、`cafe:4005` 配置 udev 规则。

## 首次安装

### 1. 进入 BXCBOOT0 恢复模式并探测

将计算器通过 USB 连接电脑，按住 `Symb` 并轻按机身背面 `Reset` 复位孔进入恢复模式（`lsusb` 中可见 `03f0:0441`）。先做只读探测：

```bash
python3 Scripts/prime_tool.py rec-probe
```

### 2. 写入 Stage-2 Loader

先做本地校验（`--dry-run`），再刷入 1 MiB 引导槽：

```bash
python3 Scripts/prime_tool.py rec-flash build/Prime/RevC/FlintOS-prime-revc-bootloader.rom --dry-run
python3 Scripts/prime_tool.py rec-flash build/Prime/RevC/FlintOS-prime-revc-bootloader.rom
```

刷入完成后设备会自动重启并进入 Stage-2 Loader（`cafe:4005`）。如已有 Stage-3 镜像则会自动引导；开机时按住 `Symb` 或 `Apps` 可停留在 Stage-2 Loader 菜单。

### 3. （可选）初始化 FAT16 数据区

如果 FAT16 分区（`0x00502000` 起）尚未格式化，在 Stage-2 Loader 下执行（**会清空用户数据**）：

```bash
python3 Scripts/prime_tool.py format-fat --yes
```

### 4. 写入 Stage-3 OS

```bash
python3 Scripts/prime_tool.py ota build/Prime/RevC/FLINTOS.ROM
```

`ota` 在 Stage-3 运行时会自动重启进入 Stage-2 完成刷写、CRC32 校验并启动新系统。

## 日常更新与常用操作

```bash
# 查看设备信息（时钟、内存、NAND、FAT16、电量）
python3 Scripts/prime_tool.py info

# 仅加载 Stage-3 到 DDR RAM 试运行（不写 Flash）
python3 Scripts/prime_tool.py boot build/Prime/RevC/FLINTOS.ROM

# 通过 HID 在前台 Calc 中远程求值
python3 Scripts/prime_tool.py calc "integrate(sin(x)^2, x)"

# 从运行中的 FlintOS 重启进入 Stage-2 Loader
python3 Scripts/prime_tool.py bootloader

# 只读导出虚拟 NAND 区域（示例：前 1 MiB）
python3 Scripts/prime_tool.py dump-nand backup_boot.bin --offset 0x0 --size 0x100000

# 在虚拟 NAND 最后一块执行非破坏性读写/ECC 自检
python3 Scripts/prime_tool.py nand-test
```

## 恢复原厂系统

进入 `BXCBOOT0` 恢复模式（`03f0:0441`），使用官方 HP Prime G1 固件压缩包或 `PRIME_OS.ROM` 恢复：

```bash
python3 Scripts/prime_tool.py rec-restore /path/to/official_firmware.zip --dry-run
python3 Scripts/prime_tool.py rec-restore /path/to/official_firmware.zip
```
