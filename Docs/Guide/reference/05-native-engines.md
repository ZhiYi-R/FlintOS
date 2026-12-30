# 本地 2D/3D 绘图与数值引擎

2D 绘图、3D 曲面绘图、$s$域频域绘图与列表统计均采用本地 IEEE-754 双精度引擎，与 Giac CAS 独立运行以保证交互响应速度。

## 2D 绘图与 3D 曲面求值引擎对比

| 维度 | 2D Plot 本地快速求值 | 3D Surface 独立引擎 |
| --- | --- | --- |
| 自变量 | 显式用 `x`，隐函数用 `x, y` | 固定 `x, y`，显式 $z = f(x,y)$ |
| 内置常量 | `pi`、`e` | `pi`、`e` |
| 运算符 | `+`、`-`、`*`、`/`、`^`/`**`、一元 `+/-`、隐式乘法 | 同左 |
| 支持函数 | `sin`, `cos`, `tan`, `asin`/`arcsin`, `acos`/`arccos`, `atan`/`arctan`, `sinh`, `cosh`, `tanh`, `exp`, `ln`/`log`, `log10`, `sqrt`, `abs`/`fabs`, `floor`, `ceil`, `sign` | 同左 |
| 角度制 | 跟随 Calc `RAD`/`DEG` 设置 | 固定弧度制 `RAD` |
| 表达式上限 | 最多 24 个常量，嵌套深度 32 | 最长 95 字符，最多 16 个常量，嵌套深度 10 |
| 超出子集时 | 自动回退至后台 Giac CAS，读数旁标 `~` | 仅接受上表子集，无 Giac 回退 |

不含 `=` 和变量 `y` 的表达式，以及右侧不含 `y` 的 `y = ...` 或 `f(x) = ...`，按显式函数绘制；其余含 `=`、`==` 或独立变量 `y` 的方程按隐函数 $F(x,y) = 0$ 绘制。

## $s$域传递函数 $G(s)$ 解析规范

- 最高支持 8 阶分子与 8 阶分母有理传递函数。
- 标准变量为 `s`；表达式中不含 `s` 而含 `x` 时将 `x` 视为 `s`。
- 支持展开多项式、因式乘积、嵌套有理分式、整数幂含负整数幂、隐式乘法与 SI 工程后缀 `T, G, M, k/K, m, u, n, p, f`。
- 纯常数参数位置支持 `pi`、`e` 与 `sqrt`、`exp`、`ln`、`log10`、`sin`、`cos`、`tan`、`abs`，固定弧度制。
- 波特幅频限幅 ±120 dB，相频连续解缠绕；根轨迹通过 Aberth-Ehrlich 算法求解 $D(s) + K \cdot N(s) = 0$；奈奎斯特图绘制正频率轨迹及共轭镜像。

## 2D 图像分析支持范围

### 斜率 `dy/dx` 自动微分

仅包含下列算子的显式曲线直接采用自动微分：

```text
x, 常数, +, -, *, /(常数分母), 一元负号, x^2, x^3, sin, cos, exp
```

其余函数采用 3 级双侧 Richardson 外推数值微分，并检验左右导数一致性以识别尖点与极点。

### 数值定积分

`Plot` 视图按 `9` 执行自适应 Gauss-7 / Kronrod-15 数值积分，最多细分 127 个子区间，支持算子为：

```text
x, 常数, +, -, *, /, ^n (n=1..8), 一元负号, abs, ^2, ^3, sqrt, ln, log10, exp, sin, cos
```

常见提示：

- `Domain error or pole`：区间含分母零点、非正对数或负平方根。
- `Try int() in Calc`：包含不支持的函数或非 1..8 整数次幂。
- `Unresolved: check bounds`：振荡过快、严重抵消或超出细分上限。
- `Cancelled`：计算被手动取消。

## 列表统计与线性回归公式

对 $n \in [1, 24]$ 个有限实数样本使用补偿求和计算：

$$\bar{x} = \frac{1}{n}\sum_{i=1}^{n} x_i,\qquad \sigma_{\text{pop}} = \sqrt{\frac{1}{n}\sum_{i=1}^{n}(x_i-\bar{x})^2},\qquad s_{\text{sample}} = \sqrt{\frac{1}{n-1}\sum_{i=1}^{n}(x_i-\bar{x})^2}\;(n\ge 2)$$

升序样本 $a_0 \le a_1 \le \dots \le a_{n-1}$ 的五数概括：

$$Q_1 = a_{\lfloor (n-1)/4 \rfloor},\qquad \text{Median} = \frac{a_{\lfloor (n-1)/2 \rfloor} + a_{\lfloor n/2 \rfloor}}{2},\qquad Q_3 = a_{\lfloor (3n-1)/4 \rfloor}$$

双变量最小二乘线性回归 $Y = aX + b$ 与 Pearson 相关系数 $r$：

$$a = \frac{\sum_{i=1}^{n}(x_i-\bar{x})(y_i-\bar{y})}{\sum_{i=1}^{n}(x_i-\bar{x})^2},\qquad b = \bar{y}-a\bar{x},\qquad r = \frac{\sum_{i=1}^{n}(x_i-\bar{x})(y_i-\bar{y})}{\sqrt{\sum (x_i-\bar{x})^2 \sum (y_i-\bar{y})^2}}$$

## 独立专业应用本地数值引擎

- **EE 框图与电路相量引擎**：`BlockReduce` 支持最多 12 节点、24 支路、16 前向通路与 24 独立回路，预合并平行边后即时给出梅森增益分步式，再交 Giac `normal()` 化简（超 24 回路时回退至节点线性方程）；电路模块本地计算相量复数运算、串/并联 RLC、无耗传输线 $\Gamma/\text{VSWR}/Z_{\text{in}}$、Y-$\Delta$ 变换与分压 E24 推荐。
- **Solver 本地内核**：2–8 次多项式采用 Aberth-Ehrlich 迭代求实/复根及残差；2×2–5×5 复数线性方程组采用复数部分主元高斯消去；二阶常系数 ODE 提供定步长 RK4 数值样点预览。
- **Prob 分布与假设检验内核**：基于 `erfc`、级数与 Lentz 连分式实现的正则不完全 Gamma $P(a,x)$ 与正则不完全 Beta $I_x(a,b)$，结合区间扩展二分反演，本地求取 9 种分布（含通信 $Q(z)/Q^{-1}(p)$）与 5 种假设检验结果。
- **Ref 位运算、IEEE-754 与射频内核**：支持 8–64 位有/无符号补码运算、IEEE-754 FP32 位域双向编解码、UART/定时器整数分频误差、dBm/$Z_0$/$V_{\text{rms}}$/dB$\mu$V 与频率/波长换算。
