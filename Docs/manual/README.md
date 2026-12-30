# FlintOS 中文文档（XeLaTeX + xeCJK）

本目录包含 FlintOS 两本中文技术手册的源码（共享样式包 `flintos-manual.sty`）：

1. **《FlintOS 操作手册》**（`operation-manual.tex` -> `FlintOS-Operation-Manual.pdf`，以 HP 39GII 为参考硬件）
   - 硬件规格、三档动态电压频率调节（DVFS）、虚拟内存与 NAND 分区、物理键盘与 ALPHA 映射
   - SCons 编译、FHID v2 USB HID 更新、ROM HID 恢复、维护模式、维护菜单与 USB 充电安全说明
   - 双语桌面（2×4 应用网格与 Files / Term / Sys / Set / Info 页面）、FHID v2 / 硬件 UART 调试与崩溃日志
   - Calc 计算器、2D 自然数学编辑、2D 显式/隐函数绘图与 NUM 数值表、3D 曲面绘图
   - 独立电子工程工作台（EE：公式、$s$ 域频域绘图、系统框图梅森化简、电路相量）、独立求解器（Solver）、矩阵（Matrix）、概率统计（Prob）与工程速查（Ref）
2. **《FlintOS 函数手册》**（`function-manual.tex` -> `FlintOS-Function-Manual.pdf`，涵盖内置 CAS、绘图引擎与电子工程公式参考）
   - Xcas 运算语法、内置常量、内置核心命令与 173 项关键字
   - Calc 目录 125 项命令与 20 项快捷模板说明
   - Giac CAS 进阶函数专题（特殊函数、高等线性代数、多项式与数论、概率回归、信号变换与置换群、编程控制流）
   - 本地 2D/3D 快速求值绘图引擎、$s$域传递函数、自动微分/区间算术定积分支持范围与统计公式
   - 196 条电子工程公式一览（7 个专业门类）
   - 固件内置 1,464 项可用 Giac 函数索引与 86 项未启用命令清单

## 编译方式

需要安装 TeX Live（含 `xelatex`、`latexmk`、`xeCJK`、`tcolorbox`、`tikz`、`xltabular`）及中文字体（优先自动选用 `Noto Serif CJK SC` / `Noto Sans CJK SC` / `Noto Sans Mono CJK SC` + `LXGW WenKai`，缺失时回退至 `FandolSong` / `FandolHei` / `FandolKai` / `FandolFang`）。

在仓库根目录通过 SCons 编译（输出至 `build/manual/`，封面基准版本随 `build_stamp` 同步）：

```bash
scons -j$(nproc) manual                        # 同时编译两本手册
scons -j$(nproc) manual build_stamp="v2026.12" # 指定封面版本号
scons manual-operation                         # 仅编译操作手册
scons manual-function                          # 仅编译函数手册
```

也可在 `Docs/manual` 目录直接使用 `make` 编译：

```bash
cd Docs/manual

make            # 同时编译两本手册
make operation  # 仅编译操作手册
make function   # 仅编译函数手册
make clean      # 清理 build/ 中间文件
make distclean  # 清理全部中间文件与 PDF
```
