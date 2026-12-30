# FlintOS 使用指南

FlintOS 的桌面系统、科学计算、符号运算、绘图应用与命令参考文档。

各机型的固件刷写、恢复模式与硬件差异见 [安装指南](../Installation/)：

- [HP 39GII](../Installation/hp39gii.md)
- [HP Prime G1 Rev.C](../Installation/prime-revc.md)

## 使用手册

1. [系统桌面与内置页面](./01-system.md) — 2×4 应用启动器、文件管理、终端命令、系统状态、设置与配置持久化
2. [Calc 计算器与 2D 自然数学编辑](./02-calc.md) — 视图切换、模式设置、模板面板、光标与退格编辑、历史与复数极坐标切换、目录、变量、矩阵与列表
3. [2D 函数绘图与数值表](./03-plot2d.md) — 显式与隐函数定义、绘图交互、图像分析与 NUM 数值表
4. [$s$域控制系统与频域绘图](./04-sysplot.md) — EE 应用系统页的传递函数输入、波特图、根轨迹、奈奎斯特图、稳定裕度与二阶阶跃指标
5. [列表统计回归与电子工程公式](./05-stats-ee.md) — Calc 列表统计/箱线图/线性回归，以及 EE 应用的 196 条电子工程公式求解器
6. [3D 曲面绘图](./06-surface3d.md) — 环绕视角、顶点追踪、2D 截面切片与表达式编辑
7. [独立专业应用（EE / Solver / Matrix / Prob / Ref）](./07-standalone-apps.md) — 系统框图梅森自动化简、电路相量/传输线、求解器、复数/符号矩阵、概率统计、工程速查与跨应用联动

## 命令与函数手册

1. [运算语法、内置常量与保留关键字](./reference/01-syntax.md)
2. [Calc 函数目录：微积分、代数、求解与矩阵](./reference/02-catalog-core.md)
3. [Calc 函数目录：三角、数论、统计与复数](./reference/03-catalog-more.md)
4. [Giac CAS 进阶函数](./reference/04-giac-advanced.md)
5. [本地 2D/3D 绘图与数值引擎](./reference/05-native-engines.md)
6. [电子工程 196 条公式一览](./reference/06-ee-formulas.md)
7. [Giac 内置函数索引与未启用命令](./reference/07-giac-index.md)

## 按键与能力约定

- 文中 `F1`–`F6` 表示屏幕底部从左到右的 6 个软键，触控机型可直接点击。
- ZRAM、Swap 虚拟内存、屏幕对比度与 USB 充电等选项仅在对应硬件支持时显示或生效。
