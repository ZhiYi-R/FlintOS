# FlintOS 中文文档（XeLaTeX + xeCJK）

本目录包含 FlintOS 固件的两本独立中文技术手册源码（基于 `xelatex` + `xeCJK` 排版，共享样式包 `flintos-manual.sty`）：

1. **《FlintOS 操作手册》**（`operation-manual.tex` -> `FlintOS-HP39GII-Operation-Manual.pdf`，以 HP 39GII 端口为硬件参考）
   - 硬件规格、按需睿频三档 DVFS、虚拟内存与 NAND 分区、物理键盘与 ALPHA 映射
   - SCons 编译、EDB 更新、ROM HID 恢复、USB MSC、维护菜单与 USB 充电安全说明
   - 双语桌面六大功能页（Apps / Files / Term / Sys / Set / Info）、USB CDC 通道与崩溃日志
   - Calc 计算器、2D 自然数学编辑、2D 显式/隐函数绘图与分析、NUM 数值表
   - $s$ 域频域绘图（Bode / 根轨迹 / Nyquist）、列表统计回归、电子工程公式求解器与独立 3D 曲面应用
2. **《FlintOS 函数手册》**（`function-manual.tex` -> `FlintOS-HP39GII-Function-Manual.pdf`，面向硬件无关的 CAS/绘图/EE 核心）
   - Xcas 运算语法、内置常量、词法内置命令与 173 项词法关键字
   - Calc 目录 125 项命令与 20 项快捷模板详解
   - Giac CAS 进阶函数专题（特殊函数、高等线性代数、多项式与数论、概率回归、信号变换与置换群、编程控制流）
   - 原生 2D/3D 快速 RPN 绘图引擎、$s$ 域传递函数、自动微分/区间算术定积分白名单与统计公式
   - 196 条电子工程教材公式全集（7 个专业门类）
   - 固件内置 1,464 项可用 Giac 词法函数分类索引与 86 项已移除占位命令清单

## 编译方式

需要安装 TeX Live（含 `xelatex`、`latexmk`、`xeCJK`、`tcolorbox`、`tikz`、`xltabular` 等标准宏包）及中文字体（优先自动选用 `Noto Serif CJK SC` / `Noto Sans CJK SC` / `Noto Sans Mono CJK SC` + `LXGW WenKai`，缺失时回退至 `FandolSong` / `FandolHei` / `FandolKai` / `FandolFang`）。

```bash
cd Docs/manual

make            # 同时编译两本手册
make operation  # 仅编译操作手册
make function   # 仅编译函数手册
make clean      # 清理 build/ 中间文件
make distclean  # 清理全部中间文件与 PDF
```
