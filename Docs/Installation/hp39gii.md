# HP 39GII 安装与刷写说明

> 刷写自定义固件会改写设备 Flash，操作前请备份重要数据。

本文适用于 **HP 39GII**（STMP3770 / ARM926EJ-S）。其他机型请返回根目录 [README](../../README.md) 查看对应说明。

## 界面截图

| Bootloader 启动画面 | 桌面应用（Apps） |
| :---: | :---: |
| ![Bootloader 启动画面](../Images/screen_boot.png) | ![桌面应用](../Images/screen_desktop_apps.png) |
| **Calc 2D 自然数学符号积分** | **2D 函数绘图（实时斜率）** |
| ![Calc 符号积分](../Images/screen_calc_cas.png) | ![2D 函数绘图](../Images/screen_plot2d.png) |
| **$s$域控制系统波特图** | **独立 3D 曲面绘图** |
| ![s 域波特图](../Images/screen_sysplot_bode.png) | ![3D 曲面绘图](../Images/screen_surface3d.png) |

其余截图位于 [`Docs/Images/`](../Images/)，并已嵌入中文操作手册 [`Docs/manual/`](../manual/)。

## 构建产物

按根目录 README 的依赖说明安装工具链后编译：

```bash
scons -j$(nproc)
```

默认输出：

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # Bootloader 镜像
build/hp39gii/System/FlintOS-hp39gii.sys              # 主系统镜像
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # Bootloader 调试 ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # System 调试 ELF
```

## Linux udev 规则

免 `sudo` 访问 ROM 恢复设备 `066F:3770` 与 FlintOS USB HID 设备 `CAFE:4008`：

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

## 更新固件

* **已安装新版 FlintOS**：开机按住 `F2` 或 `F3` 进入维护模式，或在 FlintOS Manager 中发送重启至 Bootloader，随后刷新设备列表并选中 Bootloader 刷写 `OSLoader.sb` 与 `FlintOS.sys`。
* **从原版 ExistOS 或旧版 EDB 固件升级**：

```bash
scons edb_flash_loader
scons edb_flash_sys
```

## 首次安装与救砖

1. 卸下全部电池，使计算器断电；
2. 按住 `ON/C` 并连接 USB，确认出现 `066F:3770` HID 设备；
3. 运行 `scons flash` 或在 FlintOS Manager 中执行 BootROM RAM 启动，将 `OSLoader.sb` 载入 RAM；
4. `OSLoader.sb` 启动时按住 `F3` 进入维护模式，刷新设备列表后用 FlintOS Manager 写入 `OSLoader.sb` 与 `FlintOS.sys`。

## 初次启动

首次启动时系统提示格式化 Flash 数据区，确认后进入主界面并清空旧数据。从 ExistOS 升级时会自动读取 `/existos_config.json` 与 `.bak`，下次保存时迁移到 `/flintos_config.json`。

## 快捷键与文件管理

```text
ON + F5    清除数据 / 格式化 / 恢复菜单
ON + +     提高屏幕对比度
ON + -     降低屏幕对比度
```

开机按住 `F2` 或 `F3` 进入 Bootloader 维护模式，可进行固件烧录、NAND 备份、系统区恢复与只读文件浏览，按 `VIEWS` 退出重启。系统正常运行时直接连 USB，即可在 FlintOS Manager 中读写内部文件。

## USB 充电

> **危险：仅限可充电镍氢 AAA 电池。在安装碱性电池、一次性锂电池或其他不可充电电池时启用可能导致漏液、过热、起火或设备损坏。**

默认编译配置关闭 USB 充电（`usb_charging=0`）：设置项中不显示 `Enable Charge`，加载旧配置时强制关闭，保存时不会写入 `enable_charge: true`，Bootloader 也会保持硬件充电关闭。

确认使用镍氢电池后可显式构建充电版固件：

```bash
scons -j$(nproc) usb_charging=1 build_dir=build-charging
```

## 卸载并刷回原厂系统

刷回原厂固件前需要先擦除整片 Flash，否则官方工具可能卡在格式化阶段。在 `ON + F5` 菜单中选择全盘擦除（**不可撤销，全部数据会丢失**），完成后重新上电并用官方工具刷回。
