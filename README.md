<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Docs/Images/flintos-banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="Docs/Images/flintos-banner-light.svg">
    <img alt="FlintOS" src="Docs/Images/flintos-banner-light.svg" width="560">
  </picture>
</p>

<p align="center">
  <a href="./README_en.md">English README</a>
</p>

**FlintOS** 是一个开源、可移植的 C++20 图形计算器操作系统与符号计算系统（`ZhiYi-R/FlintOS`），派生并独立演进自 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)（GPL-3.0）。软件核心（`Core/`）通过编译期零虚表 PAL 与硬件解耦，当前提供 **HP 39GII** 实机端口与原生桌面 **SDL2** 端口（含 `131×64 1bpp` 紧凑单色预览）。

> **重要提示**：刷写自定义固件存在设备变砖和数据丢失风险，操作前请保留恢复手段并备份重要数据。

## 当前分支状态

本分支主要包含以下改动：

- 架构拆分为硬件无关软件层 `Core/`（桌面 UI、内置应用、配置服务及零虚表静态 `Core/pal/` 接口）与平台适配层 `Ports/{hp39gii,host,sdl2}/`，支持主机单元测试与桌面 SDL2 原生运行（含 `sdl2_compact=1` 的 `131×64 1bpp` 紧凑模式）；
- HP 39GII 端口的 Bootloader 与 HAL 使用 C++20、类型安全寄存器模型和静态驱动类，支持按需睿频三档 DVFS（`131 / 262 / 320 MHz`）、欠压/过温保护、100 Hz 按键环形队列与 VROM 首页（前 24 KB）热点固定；
- System 端支持双模 `Gray4bpp` / `Mono1bpp` 与标准/紧凑自适应布局的桌面界面（`Apps`/`Files`+文本预览/`Term`/`Sys`/`Set`/`Info`），支持在设置中实时切换中/英文界面；
- 构建时从 GNU Unifont 自动生成 12×12 4bpp 抗锯齿与 16×16 1bpp 双规格 CJK 字形表，嵌入固件只读数据段；
- 内置原生 **Calc**（类 HP Prime 2D 自然数学输入与排版、`SHIFT+F1` 模板面板、符号计算、2D/隐函数绘图、$s$ 域频域绘图、列表统计、电子工程公式求解）与独立 **3D 曲面绘图（Surface）** 应用（1bpp 下支持隐藏线消隐与 2×2 Bayer 抖动着色）；底层裁剪版 Giac CAS（40 文件）与 LibTomMath 均以 Git Submodule 形式从源码编译，不依赖预编译 `.libcpp` 静态库或 GMP；
- 统一使用 **SCons 4.0+** 构建固件、主机打包/刷写工具与主机回归测试，不依赖 CMake/Make；
- 移除旧版 KhiCAS 界面、独立 MicroPython、Emu48、LittleFS 与 QuickLZ。

## 功能概览

核心软件层（`Core/`，硬件无关）：

- `Gray4bpp` / `Mono1bpp` 双模光栅后端与标准 / 紧凑（`131×64`）自适应桌面布局；
- 中/英双语 UI 与构建期自动生成的 CJK 字形表；
- 原生 Calc（2D 自然数学编辑、CAS、2D/隐函数绘图、Bode/根轨迹/Nyquist、统计回归、EE 公式）与独立 3D 曲面绘图（支持 1bpp Bayer 有序抖动）；
- 双槽 `SystemConfig` 配置持久化（对比度上下限、按键文案、功耗提示等均由端口 PAL 在编译期声明）；
- 编译期静态多态 `Core/pal/` 接口（9 个头文件：`caps`、`compiler`、`display`、`fs`、`input`、`keymap`、`os`、`power`、`sysinfo`）；
- 统一 SCons 4.0+ 构建（支持 `port=`、`sdl2` 与 `sdl2_compact=1`）。

HP 39GII 端口特性（`Ports/hp39gii/`）：

- STMP3770 启动引导、按需睿频三档 DVFS（`131 / 262 / 320 MHz`）、UVLO 欠压降频保护、中断、定时器、RTC 与 100 Hz GPIO 键盘扫描；
- 4bpp 灰度双缓冲 ST7586S LCDIF DMA 驱动与对比度调节；
- NAND/GPMI 驱动与 dhara FTL；
- FatFs（`FF_FS_TINY`）文件系统；
- FreeRTOS 多任务调度与 `vTaskResumeAllFast()` 快速恢复路径；
- MMU 虚拟内存、ZRAM 压缩交换与 VROM 前 24 KB 热点页常驻；
- USB CDC 调试串口与 USB MSC 大容量存储模式；
- LLAPI/SWI 内联 C++ 系统服务接口。

USB 镍氢电池充电默认在编译期关闭，需显式开启（见下文“USB 充电（HP 39GII）”）。

## 界面截图

以下截图由 `Scripts/gen_screenshots.py` 通过 `EmuGII.Cli` 从 HP 39GII 端口实际固件镜像实时采集（256×127 4bpp 灰度，2× 整数像素放大至 512×254）。完整 10 张截图位于 [`Docs/Images/`](./Docs/Images/) 并已嵌入中文操作手册 [`Docs/manual/`](./Docs/manual/)。

| Bootloader 启动画面 | 桌面应用（Apps） |
| :---: | :---: |
| ![Bootloader 启动画面](./Docs/Images/screen_boot.png) | ![桌面应用](./Docs/Images/screen_desktop_apps.png) |
| **Calc 2D 自然数学符号积分** | **2D 函数绘图（实时斜率）** |
| ![Calc 符号积分](./Docs/Images/screen_calc_cas.png) | ![2D 函数绘图](./Docs/Images/screen_plot2d.png) |
| **$s$ 域控制系统波特图** | **独立 3D 曲面绘图** |
| ![s 域波特图](./Docs/Images/screen_sysplot_bode.png) | ![3D 曲面绘图](./Docs/Images/screen_surface3d.png) |

## 构建

### 依赖

需要准备：

- SCons 4.0 或更高版本（推荐 `apt`/`dnf` 或 `uv tool install scons`）；
- ARM 裸机工具链 `arm-none-eabi-gcc`（推荐 Arm GNU Toolchain 15.2.rel1）；
- 主机 C/C++ 编译器；
- Python 3.10+；
- [`uv`](https://docs.astral.sh/uv/)，用于运行字形生成脚本；
- `pkg-config`；
- libusb 1.0 开发文件；
- Crypto++ 开发文件。

Debian/Ubuntu 示例：

```bash
sudo apt-get update
sudo apt-get install -y scons g++ gcc-arm-none-eabi pkg-config \
  libusb-1.0-0-dev libcrypto++-dev python3 python3-pip wget xz-utils
python3 -m pip install --user uv
```

Fedora 示例：

```bash
sudo dnf install scons gcc-c++ arm-none-eabi-gcc pkgconf-pkg-config \
  libusb1-devel cryptopp-devel python3 uv
```

Windows 需要安装 ARM GCC、Python 3.10+、SCons（`uv tool install scons` 或 `pip install scons`）和 uv，并确保它们在 `PATH` 中。Windows 下使用仓库内预编译的 `edb.exe`、`elftosb.exe` 和 `sb_loader.exe`；非 Windows 平台会在构建目录中自动编译主机侧 `edb` 和 `sbtools`。

推荐下载并解压 Arm GNU Toolchain 15.2.rel1：

```text
https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-eabi.tar.xz
```

然后将其 `bin` 目录加入 `PATH`。CI 使用 Arm GNU Toolchain 15.2.rel1 构建，并在实机上以 GCC 15.2 工具链作为验证基准。

### 获取源码

```bash
git clone https://github.com/ZhiYi-R/FlintOS.git
cd FlintOS
# 仅拉取顶层子模块，不要加 --recursive（TinyUSB 内含 39 个无关 MCU SDK 嵌套子模块）
git submodule update --init --depth 1
```

### 编译

Linux/macOS：

```bash
scons -j$(nproc)
```

Windows：

```powershell
scons -j$env:NUMBER_OF_PROCESSORS
```

常用构建选项（可运行 `scons -h` 查看全部目标与选项）：

- `port=hp39gii`：选择目标硬件端口（默认为 `hp39gii`）；
- `sdl2_compact=0|1`：构建 `131×64 Mono1bpp` 紧凑桌面 SDL2 预览版本（默认 `0`）；
- `usb_charging=0|1`：是否启用 HP 39GII 实验性 USB 镍氢电池充电（默认 `0` 关闭）；
- `build_stamp="..."`：自定义显示在系统界面中的构建标识；
- `build_dir=build`：构建产物输出目录（默认为 `build`，所有 `.o`/`.sconsign` 均不污染源码树）；
- `V=1`：显示完整编译器与链接器命令。

主要输出文件：

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # HP 39GII 引导程序/底层服务镜像
build/hp39gii/System/FlintOS-hp39gii.sys              # HP 39GII 主系统镜像
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # 调试用 ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # 调试用 ELF
build/compile_commands.json                           # clangd 编译数据库
build/sdl2/flintos-sdl2                               # 可选桌面 SDL2 构建产物（scons sdl2）
build/sdl2-compact/flintos-sdl2                       # 131×64 1bpp 紧凑预览（scons sdl2 sdl2_compact=1）
```

如需构建并运行原生桌面端（需安装 SDL2 开发包）：

```bash
scons -j$(nproc) sdl2
./build/sdl2/flintos-sdl2 --data-dir ./flintos_data

# 131×64 Mono1bpp 紧凑布局预览
scons -j$(nproc) sdl2 sdl2_compact=1
./build/sdl2-compact/flintos-sdl2 --data-dir ./flintos_data_compact
```

`sdl2` 不属于默认 ARM 目标，因此不影响无 SDL2 环境的固件构建与 CI。

### 构建时检查

可一键执行全部构建时检查与主机回归测试：

```bash
scons -j$(nproc) check
```

也可按需单独执行：

```bash
scons reg_verify
scons check-memory-layout
scons check-mmu-asm
scons host-tests
scons edb-host
```

其中：

- `reg_verify` 编译类型化寄存器模型的 `static_assert` 自检；
- `check-memory-layout` 检查 `sys.elf` 的 `.data`/`.bss` 不与 Giac 固定分配区 `0x02000000..0x02006FFF` 重叠，并检查 `sys.elf` 不含同时可写可执行的 `LOAD` 段；
- `check-mmu-asm` 检查 OSLoader 中 CP15 c1/c2 的读-改-写序列以及 ARM926EJ-S CP15 c1 必须置 1 的控制位（SBO，`[6:3]`）；
- `host-tests` 使用主机 C++ 编译器运行闪存范围、FatFs 挂载状态、VROM 映射、双模 `Gray4bpp`/`Mono1bpp` 双语 UI、2D 自然数学编辑器、电子工程公式、$s$ 域频域绘图及 `TurboGovernor` 共 8 项回归测试；
- `edb-host`（非 Windows）构建主机侧 EDB 刷写工具。

## 刷写/安装（HP 39GII）

以下操作会修改计算器 Flash。请先备份重要数据。

### Linux 权限

大多数 Linux 系统需要安装 udev 规则：

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

### 已经安装过 FlintOS 或 ExistOS

连接计算器后：

```bash
scons edb_flash_loader
scons edb_flash_sys
```

这会分别刷入新的 OSLoader 和 FlintOS 主系统（`flint-edb` 同时兼容原版 ExistOS 与 FlintOS 的 USB MSC 设备）。

### 计算器上没有可运行的 FlintOS / ExistOS

1. 卸下所有电池，使计算器完全断电；
2. 按住 `ON/C` 不放，同时连接 USB；
3. 电脑应能识别 VID:PID 为 `066F:3770` 的 HID 设备；
4. 执行：

   ```bash
   scons flash
   ```

   该命令通过 `sbloader` 把 `OSLoader.sb` 下载到 RAM 中运行；
5. OSLoader 启动后，再用上面的 `edb_flash_loader` 和 `edb_flash_sys` 写入 Flash。

## 基本使用

### 初次启动

首次启动时系统会提示格式化 Flash 数据区。确认后进入主界面。文件系统格式化会清除计算器中的 FlintOS 用户数据。从旧版 ExistOS 升级时，系统会自动读取旧配置文件 `/existos_config.json`（及 `.bak`）并在下次保存时迁移至 `/flintos_config.json`。

### 系统快捷键

以下快捷键在多数界面可用：

```text
ON + F5    清除数据/格式化/恢复菜单
ON + +     增加屏幕对比度
ON + -     降低屏幕对比度
```

### 访问内部存储

在开机前或开机后立即按住 `F2`，进入 USB MSC Mode，然后通过 USB 连接电脑。此时电脑会把计算器内部存储识别为 U 盘。操作完成后务必安全弹出，避免文件系统损坏。

### 内置应用与双语界面

在 `Apps`（应用）页可直接启动：

- **Calc（计算器）**：支持类 HP Prime 2D 自然数学公式输入与排版（`SHIFT + F1` 打开分数/根式/积分/求和等可视化模板）、符号化简/求导/积分/解方程、2D 显式与隐函数绘图以及列表统计；按 `HOME` 返回桌面，`SHIFT + ON/C` 关机；
- **3D（3D 绘图）**：独立三维曲面 `z = f(x, y)` 网格绘图器，支持方向键旋转视角与缩放；按 `APPS` 可切换至计算器，`HOME` 返回桌面；
- **Sys（系统监控）** / **Files（文件管理与文本预览）** / **Term（终端）** / **Set（设置）** / **Info（关于）**：在 `Set`（设置）页面选择 `Language`（语言）可实时切换中文与英文界面并自动持久化保存。

## USB 充电（HP 39GII）

> **危险：此功能只适用于可充电镍氢 AAAA 电池。绝不能在安装碱性电池、一次性锂电池或其他不可充电电池时启用。错误使用可能导致漏液、过热、起火或设备损坏。**

当前版本默认在编译期彻底关闭 USB 充电：

```bash
usb_charging=0
```

关闭时：

- 设置界面不会显示 `Enable Charge`；
- 即使配置文件里残留 `enable_charge: true`，加载后也会被强制视为关闭；
- 保存配置时不会写入 `enable_charge: true`；
- Bootloader 中的充电控制 API 会把硬件保持在关闭充电的安全状态。

如果完全理解风险、确认使用的是合适镍氢电池，并且愿意自行承担后果，可以显式构建实验版本：

```bash
scons -j$(nproc) usb_charging=1 build_dir=build-charging
```

请不要把充电版固件分发给不了解风险的最终用户。

## 卸载并刷回原生系统（HP 39GII）

刷回原厂系统前通常需要擦除整片 Flash，否则原厂刷机工具可能卡在格式化阶段。

在 OSLoader 或 FlintOS 中进入 `ON + F5` 菜单，选择全盘擦除。**该操作不可撤销，Flash 中全部数据都会丢失。**完成后重新上电，并使用原厂工具恢复官方固件。

## 开发者说明

- **分层架构**：
  - `Core/`：100% 硬件无关层（零 FreeRTOS / FatFs / LLAPI / 固定物理地址依赖），包含 `Core/pal/*.hpp`（9 个静态链接期多态、零虚表 PAL 头文件：`caps`、`compiler`、`display`、`fs`、`input`、`keymap`、`os`、`power`、`sysinfo`）、`Core/ui/`（双模 `Gray4bpp`/`Mono1bpp` 自适应桌面 UI 与双语资源）、`Core/services/`（双槽配置持久化）以及 `Core/apps/`（原生 Calc 与 3D 曲面绘图）；
  - `Ports/hp39gii/`：HP 39GII 平台适配层，包含 `bootloader/`（OSLoader）、`ld/`（链接脚本与 `.bd`）、`runtime/`（FreeRTOS、FatFs、CrashLog、VROM 与 LLAPI 运行时）和 `pal/`（`pal_hp39gii.cpp` 与隔离硬件键码枚举的 `pal_hp39gii_keys.cpp`）；
  - `Ports/host/`：供 `Tests/host/`（`test_uicore`、`test_natural_edit`）链接的最小主机 PAL 实现；
  - `Ports/sdl2/`：可选原生桌面 SDL2 适配层（`scons sdl2` / `sdl2_compact=1`），直接编译 `External/giac`（无头 Giac CAS 内核），在 x86_64 下无需额外垫片头文件。
- **移植新硬件（如魔改 HP 39gs：2 MB Flash + SD NAND）**：只需新增 `Ports/<board>/pal/`，在 `pal_config.hpp` 中用 `constexpr struct Caps` 与 `DisplaySpec` 声明板级能力、像素格式（`Mono1bpp` / `Gray4bpp`）、对比度区间、布局、色板与刷屏对齐约束（通过 `consteval caps()` 与 `if constexpr` 在编译期裁剪），在 `pal_keymap.hpp` 中声明编译期按键丝印、帮助文案与语义映射（`alpha_char`、`term_text`、`CalcAction`、`shortcut_hints`、`UiKeyLabels`、`calc_help`），将语义化 `IndicatorState` 映射到硬件段码，并实现 `Core/pal/pal.hpp` 聚合与辅助的 9 个头文件（`caps`、`compiler`、`display`、`fs`、`input`、`keymap`、`os`、`power`、`sysinfo`）及对应 `SConscript`；UI 与服务层会自动特化光栅后端并屏蔽或标注不支持的硬件能力（如 `has_zram=false`、`has_swap=false`、`has_usb_charge=false`、`has_contrast=false`），无需修改 `Core/` 源码。
- 固定内存布局属于 HP 39GII System 与 Giac CAS 的 ABI 约定：`0x02000000..0x02006FFF`（28 KB）保留给 giac `tab16`/`tab24`/`tab32` 固定 slab 池，System `.data`/`.bss` 从 `0x02007000` 开始；修改该区域需同步更新 `Ports/hp39gii/ld/sys_ld.script`、`Ports/hp39gii/pal/pal_hp39gii.cpp`（`get_cas_slab()`）与 `Scripts/check_memory_layout.py`。
- `Scripts/check_memory_layout.py` 用于在构建主机上回归检查上述 ELF 内存布局。
- 所有第三方依赖均通过 Git Submodule 托管在 `External/` 与 `tools/` 下：定制 fork 使用 `flint-*` 命名（`flint-giac`、`flint-libtommath`、`flint-freertos`、`flint-fatfs`、`flint-edb`、`flint-sbtools`），其余直连上游仓库（`dlbeer/dhara`、`hathach/tinyusb`、`mattconte/tlsf`、`RT-Thread-packages/miniLZO`），由 SCons 直接从源码构建。
- `Tests/host/SConscript` 定义全部主机回归测试，可直接通过 `scons host-tests` 或 `scons check` 执行。
- 仓库提供 `default.nix` 和 `shell.nix` 以声明当前构建依赖。

## 致谢与上游项目

FlintOS 站在众多开源项目的基础上构建，在此诚挚感谢：

- **[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)** 及全体[原项目贡献者](https://github.com/ExistOS-Team/ExistOS-For-HP39GII/graphs/contributors)：奠定了 HP 39GII 开源系统、Bootloader/VM/LLAPI 架构与 `edb-unix` 刷写工具的基础；
- **Bernard Parisse（[parisseb](https://github.com/parisseb)）**：Giac / Xcas / KhiCAS 符号计算引擎作者；
- **第三方基础库与工具**：[FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel)（MIT）、ChaN 的 [FatFs](https://github.com/abbrev/fatfs)（FatFs License）、Ha Thach 的 [TinyUSB](https://github.com/hathach/tinyusb)（MIT）、Daniel Beer 的 [Dhara FTL](https://github.com/dlbeer/dhara)（ISC）、Matt Conte 的 [TLSF](https://github.com/mattconte/tlsf)（BSD）、Markus Oberhumer 的 [miniLZO](http://www.oberhumer.com/opensource/lzo/)（GPL-2.0+）、Tom St Denis 的 [LibTomMath](https://github.com/libtom/libtommath)（Public Domain）、Amaury Pouly 与 Rockbox 的 `sbtools`（GPL-2.0+）以及 GNU Unifont。

## 许可协议

[GPL-3.0](./LICENSE)
