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

**FlintOS** 是一个开源 C++20 图形计算器操作系统与符号计算系统（GPL-3.0），派生自 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)。硬件无关核心位于 `Core/`，通过编译期静态 PAL 与平台解耦；目前支持 **HP 39GII** 和 **HP Prime G1 Rev.C**，并提供桌面 **SDL2** 模拟运行环境。

> **提示**：刷写自定义固件会改写设备 Flash，操作前请备份重要数据。

## 功能概览

硬件无关核心与前端（`Core/`、`Frontends/`）：

- `Gray4bpp`、`Mono1bpp` 与 `RGB565` 渲染，提供标准、`131×64` 紧凑与 `320×240` 触控前端（`Apps`、`Files` + 文本预览、`Term`、`Sys`、`Set`、`Info`）；
- 中/英双语界面，构建时从 GNU Unifont 生成 12×12 4bpp 抗锯齿与 16×16 1bpp CJK 字形表；
- 原生 **Calc**：2D 自然数学编辑与排版、`SHIFT+F1` 模板面板、符号计算、2D 显式/隐函数绘图、$s$ 域频域绘图（Bode / 根轨迹 / Nyquist）、列表统计回归与 196 条电子工程公式求解器；
- 独立 **3D 曲面绘图（Surface）**：隐藏线消隐，1bpp 下支持 2×2 Bayer 有序抖动；
- 统一 **FHID v1** USB HID 协议与前台 `RemoteCalc` 服务，支持跨机型远程计算、设备信息查询与 OTA 刷写；
- 双槽 `SystemConfig` 配置持久化，对比度范围、按键文案与能力标志由各平台 PAL 在编译期声明；
- 裁剪版 Giac 1.4.9 与 LibTomMath 以 Git Submodule 方式从源码编译；
- 使用 **SCons 4.0+** 构建固件、主机工具与回归测试。

HP 39GII 移植（`Ports/hp39gii/`）：

- STMP3770 Bootloader 与 C++20 类型安全寄存器驱动，支持 `131 / 262 / 320 MHz` 三档 DVFS、欠压/过温降频保护、RTC 与 100 Hz GPIO 键盘环形队列；
- 外接 USB 5V 供电下闲置超时或手动关机进入熄屏待机（按任意键唤醒并保留当前应用），纯电池供电下先熄屏再关机；
- 4bpp 双缓冲 ST7586S LCDIF DMA 驱动与对比度调节；
- NAND/GPMI 驱动、dhara FTL 与 FatFs（`FF_FS_TINY`）；
- FreeRTOS 多任务调度与 `vTaskResumeAllFast()`；
- MMU 虚拟内存、ZRAM 压缩交换与 VROM 前 24 KB 热点页常驻；
- TinyUSB 复合设备（`CAFE:4007`）：CDC 调试串口、MSC 大容量存储与 FHID v1 HID 接口；
- 内联 C++ LLAPI/SWI 系统服务接口；
- USB 镍氢充电默认在编译期关闭，见 [HP 39GII 安装说明](./Docs/Installation/hp39gii.md#usb-充电)。

HP Prime Rev.C 移植（`Ports/Prime/RevC/`）：

- Samsung S3C2416（ARM926EJ-S）Stage-2 Loader 与 Stage-3 OS，搭配 `320×240 RGB565` 触控前端（`Frontends/prime/`）；
- Stage-2 与 Stage-3 均使用纯 USB HID 协议（FHID v1，`CAFE:4005` / `CAFE:4004`），通过 `Scripts/prime_tool.py`（Linux `hidraw`）查询状态、RAM 启动、OTA 刷写、NAND 只读导出、格式化与远程计算。

## 安装与截图

各机型的安装、刷写、恢复说明及对应界面截图见：

- [HP 39GII](./Docs/Installation/hp39gii.md)（EDB 刷写、ROM HID 恢复、USB 充电与刷回原厂）
- [HP Prime G1 Rev.C](./Docs/Installation/prime-revc.md)（`BXCBOOT0` 恢复模式、`Scripts/prime_tool.py` OTA 刷写与恢复原厂）

## 构建

### 依赖

- SCons 4.0+；
- ARM 裸机工具链 `arm-none-eabi-gcc`（推荐 Arm GNU Toolchain 15.2.rel1）；
- 主机 C/C++ 编译器；
- Python 3.10+；
- [`uv`](https://docs.astral.sh/uv/)（用于运行字形生成脚本）；
- `pkg-config`、libusb 1.0 开发文件、Crypto++ 开发文件。

Debian/Ubuntu：

```bash
sudo apt-get update
sudo apt-get install -y scons g++ gcc-arm-none-eabi pkg-config \
  libusb-1.0-0-dev libcrypto++-dev python3 python3-pip wget xz-utils
python3 -m pip install --user uv
```

Fedora：

```bash
sudo dnf install scons gcc-c++ arm-none-eabi-gcc pkgconf-pkg-config \
  libusb1-devel cryptopp-devel python3 uv
```

Windows 需安装 ARM GCC、Python 3.10+、SCons 与 uv 并加入 `PATH`，构建时直接使用仓库内的 `edb.exe`、`elftosb.exe` 和 `sb_loader.exe`。Linux/macOS 会自动在构建目录中编译主机侧 `edb` 与 `sbtools`。

Arm GNU Toolchain 15.2.rel1 下载地址（CI 使用该版本构建）：

```text
https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-eabi.tar.xz
```

### 获取源码

```bash
git clone https://github.com/ZhiYi-R/FlintOS.git
cd FlintOS
# 仅初始化顶层子模块；TinyUSB 内含 39 个无关 MCU SDK 嵌套子模块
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

常用构建选项（运行 `scons -h` 查看全部目标与选项）：

- `port=hp39gii|Prime/RevC`：选择目标硬件平台（默认 `hp39gii`）；
- `sdl2_compact=0|1`：构建 `131×64 Mono1bpp` 紧凑桌面 SDL2 预览（默认 `0`）；
- `sdl2_prime=0|1`：构建 `320×240 RGB565` HP Prime 触控 SDL2 预览（默认 `0`）；
- `usb_charging=0|1`：开关 HP 39GII 实验性 USB 镍氢电池充电（默认 `0`）；
- `build_stamp="..."`：自定义界面中显示的构建标识；
- `build_dir=build`：构建输出目录（默认 `build`）；
- `V=1`：打印完整编译与链接命令。

主要输出文件：

```text
build/hp39gii/Bootloader/FlintOS-hp39gii-OSLoader.sb   # HP 39GII Bootloader 镜像
build/hp39gii/System/FlintOS-hp39gii.sys              # HP 39GII 主系统镜像
build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf      # Bootloader 调试 ELF
build/hp39gii/System/FlintOS-hp39gii-sys.elf          # System 调试 ELF
build/Prime/RevC/FlintOS-prime-revc-bootloader.rom    # HP Prime Rev.C Stage-2 Loader
build/Prime/RevC/FLINTOS.ROM                          # HP Prime Rev.C Stage-3 OS 镜像
build/compile_commands.json                           # clangd 编译数据库
build/sdl2/flintos-sdl2                               # 可选桌面 SDL2 产物
build/sdl2-compact/flintos-sdl2                       # 131×64 1bpp 紧凑预览
build/sdl2-prime/flintos-sdl2                         # 320×240 RGB565 触控预览
```

构建并运行桌面 SDL2 目标（需安装 SDL2 开发包）：

```bash
scons -j$(nproc) sdl2
./build/sdl2/flintos-sdl2 --data-dir ./flintos_data

# 131×64 Mono1bpp 紧凑布局预览
scons -j$(nproc) sdl2 sdl2_compact=1
./build/sdl2-compact/flintos-sdl2 --data-dir ./flintos_data_compact

# 320×240 RGB565 HP Prime 触控预览
scons -j$(nproc) sdl2 sdl2_prime=1
./build/sdl2-prime/flintos-sdl2 --data-dir ./flintos_data_prime
```

### 构建时检查

```bash
scons -j$(nproc) check
```

也可单独执行 `reg_verify`、`check-memory-layout`、`check-mmu-asm`、`host-tests`、`edb-host`：

- `reg_verify`：编译类型化寄存器模型的 `static_assert` 校验；
- `check-memory-layout`：检查 `sys.elf` 的 `.data`/`.bss` 不与 Giac 固定分配区 `0x02000000..0x02006FFF` 重叠，且无 `RWX` `LOAD` 段；
- `check-mmu-asm`：检查 OSLoader 的 CP15 c1/c2 读-改-写序列及 ARM926EJ-S CP15 c1 SBO 控制位（`[6:3]`）；
- `host-tests`：运行 12 项主机测试，覆盖闪存范围、FatFs 挂载状态、VROM 映射、灰度/单色双语 UI、2D 自然数学编辑器、EE 公式、$s$ 域频域绘图、`TurboGovernor`、`SystemState`、`SurfaceState`、`CalcState` 与 FHID v1 / `RemoteCalc`；
- `edb-host`（非 Windows）：编译主机侧 EDB 刷写工具。

## 基本使用

- **Calc**：2D 自然数学编辑与排版（`SHIFT + F1` 打开模板面板）、符号计算、2D 显式/隐函数绘图与列表统计；`HOME` 返回桌面，`SHIFT + ON/C` 关机（USB 供电下进入熄屏待机）；
- **3D**：三维曲面 `z = f(x, y)` 网格绘图，支持方向键旋转与缩放；`APPS` 切换至计算器，`HOME` 返回桌面；
- **Sys / Files / Term / Set / Info**：在 `Set` 中的 `Language` 选项可实时切换中/英文界面并自动保存。

## 开发者说明

- **分层结构**：
  - `Core/`：硬件无关层，包含 `pal/`（10 个静态链接期 PAL 头文件：`caps`、`compiler`、`display`、`fs`、`input`、`keymap`、`os`、`power`、`sysinfo`、`touch`）、`gfx/`、`input/`、`protocol/`、`services/`、`system/`、`apps/`；
  - `Frontends/`：UI 前端层，包含 `classic/`（4bpp/1bpp 传统键盘界面）、`prime/`（320×240 RGB565 触控界面）与 `common/`（共享资源与字库）；
  - `Ports/hp39gii/`：HP 39GII 移植，包含 `bootloader/`、`ld/`、`runtime/` 与 `pal/`；
  - `Ports/Prime/RevC/`：HP Prime G1 Rev.C 移植，包含 `bootloader/`、`drivers/`、`ld/`、`runtime/` 与 `pal/`；
  - `Ports/host/`：供 `Tests/host/` 使用的最小主机 PAL；
  - `Ports/sdl2/`：可选桌面 SDL2 移植（`scons sdl2`、`sdl2_compact=1`、`sdl2_prime=1`）。
- **移植新硬件**：新增 `Ports/<board>/pal/` 及 `SConscript`，在 `pal_config.hpp` 中声明 `Caps` 与 `DisplaySpec`（像素格式、对比度范围、布局、色板、刷屏对齐约束），在 `pal_keymap.hpp` 中声明按键映射与文案，并实现 `Core/pal/pal.hpp`（以及可选的 `touch.hpp`）声明的接口。UI 与服务层通过 `if constexpr` 裁剪不支持的功能。
- **HP 39GII 内存布局**：`0x02000000..0x02006FFF`（28 KB）保留给 Giac `tab16`/`tab24`/`tab32` slab 池，System `.data`/`.bss` 从 `0x02007000` 开始。调整该区域时需同步修改 `Ports/hp39gii/ld/sys_ld.script`、`Ports/hp39gii/pal/pal_hp39gii.cpp`（`get_cas_slab()`）与 `Scripts/check_memory_layout.py`。
- **子模块**：第三方依赖位于 `External/` 与 `tools/`。定制分支使用 `flint-*` 命名（`flint-giac`、`flint-libtommath`、`flint-freertos`、`flint-fatfs`、`flint-edb`、`flint-sbtools`），其余直连上游（`dlbeer/dhara`、`hathach/tinyusb`、`mattconte/tlsf`、`RT-Thread-packages/miniLZO`）。
- **测试与环境**：主机回归测试定义于 `Tests/host/SConscript`；仓库提供 `default.nix` 与 `shell.nix` 声明构建依赖。

## 致谢与上游项目

FlintOS 基于以下开源项目构建：

- **[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)** 及[原项目贡献者](https://github.com/ExistOS-Team/ExistOS-For-HP39GII/graphs/contributors)：HP 39GII OS、Bootloader/VM/LLAPI 架构与 `edb-unix` 刷写工具；
- **Bernard Parisse（[parisseb](https://github.com/parisseb)）**：Giac / Xcas / KhiCAS 符号计算引擎；
- **第三方库与工具**：[FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel)（MIT）、ChaN 的 [FatFs](https://github.com/abbrev/fatfs)（FatFs License）、Ha Thach 的 [TinyUSB](https://github.com/hathach/tinyusb)（MIT）、Daniel Beer 的 [Dhara FTL](https://github.com/dlbeer/dhara)（ISC）、Matt Conte 的 [TLSF](https://github.com/mattconte/tlsf)（BSD）、Markus Oberhumer 的 [miniLZO](http://www.oberhumer.com/opensource/lzo/)（GPL-2.0+）、Tom St Denis 的 [LibTomMath](https://github.com/libtom/libtommath)（Public Domain）、Amaury Pouly 与 Rockbox 的 `sbtools`（GPL-2.0+）以及 GNU Unifont。

## 许可协议

[GPL-3.0](./LICENSE)
