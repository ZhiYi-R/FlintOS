# Calc 函数目录：三角、数论、统计与复数

本文续接 [微积分、代数、求解与矩阵](./02-catalog-core.md)，涵盖 `MATH` 键 CAS 函数目录中余下的 61 项命令。

## 三角、双曲与指数对数 `Trig`

### `sin` / `cos` / `tan`

- 语法：`sin(x)`、`cos(x)`、`tan(x)`
- 说明：受当前角度制 `RAD`/`DEG` 控制，支持复数与特殊角精确化简。固件同时提供 `cot`、`sec`、`csc`。
- 示例：`sin(pi/3) => sqrt(3)/2`；DEG 模式下 `cos(60) => 1/2`。

### `asin` / `acos` / `atan`

- 语法：`asin(x)`、`acos(x)`、`atan(x)`
- 说明：反三角函数，输出随当前角度制取弧度或角度；实数主值区间分别为 $[-\pi/2,\pi/2]$、$[0,\pi]$、$(-\pi/2,\pi/2)$。四象限二元反正切见 `atan2(y,x)`。
- 示例：`atan(1) => pi/4`（RAD）或 `45`（DEG）。

### `sinh` / `cosh` / `tanh`

- 语法：`sinh(x)`、`cosh(x)`、`tanh(x)`
- 说明：双曲函数，支持实数与复数参数，不受角度制影响。
- 示例：`cosh(0) => 1`；`sinh(ln(2)) => 3/4`。

### `asinh` / `acosh` / `atanh`

- 语法：`asinh(x)`、`acosh(x)`、`atanh(x)`
- 说明：反双曲函数，实数定义域分别为 $\mathbb{R}$、$[1,+\infty)$ 与 $(-1,1)$；超出实数域时返回复主值。可用 `simplify` 或 `hyp2exp` 转为对数形式。
- 示例：`asinh(0) => 0`；`atanh(1/2) => ln(3)/2`。

### `exp` / `ln` / `log10`

- 语法：`exp(x)`、`ln(x)`、`log10(x)`
- 说明：自然指数、自然对数与常用对数；Xcas 模式下 `log(x)` 与 `ln(x)` 等价。任意底对数使用 `logb(x, base)`。
- 示例：`ln(e^5) => 5`；`log10(1000) => 3`。

### `texpand` / `tcollect`

- 语法：`texpand(expr)`、`tcollect(expr)`
- 说明：`texpand` 展开和差角、倍角及指对数表达式；`tcollect` 将同角正余弦幂次与乘积合并为倍角和。
- 示例：`texpand(sin(x+y)) => sin(x)*cos(y)+cos(x)*sin(y)`；`tcollect(sin(x)*cos(x)) => sin(2*x)/2`。

### `trigsimplify` 替代命令

- 语法：`tsimplify(expr)`、`trigsin(expr)`、`trigcos(expr)`、`trigtan(expr)`
- 说明：固件未提供 `trigsimplify`。化简三角或超越表达式使用 `tsimplify` 或 `simplify`；`trigsin`、`trigcos`、`trigtan` 分别转为正弦、余弦与正切形式。
- 示例：`tsimplify(sin(x)^2+cos(x)^2) => 1`；`trigsin(cos(x)^2) => 1-sin(x)^2`。

### `trig2exp` / `exp2trig`

- 语法：`trig2exp(expr)`、`exp2trig(expr)`
- 说明：按欧拉公式实现三角函数与复指数函数互换。
- 示例：`trig2exp(cos(x)) => (exp(i*x)+exp(-i*x))/2`。

### `lin` / `halftan` / `lncollect`

- 语法：`lin(expr)`、`halftan(expr)`、`lncollect(expr)`
- 说明：`lin` 线性化指数与双曲乘积，三角乘积线性化见 `tlin`；`halftan` 万能公式替换；`lncollect` 合并对数线性组合。
- 示例：`lncollect(ln(a)+2*ln(b)) => ln(a*b^2)`；`halftan(sin(x)) => 2*tan(x/2)/(tan(x/2)^2+1)`。

## 数值转换、数论、复数与变量管理 `Num`

### `approx` / `exact`

- 语法：`approx(expr[, digits])`、`exact(x)`
- 说明：`approx` 转为浮点近似值，别名 `evalf`；`exact` 用连分数还原有理分数。
- 示例：`approx(pi, 10) => 3.141592654`；`exact(0.375) => 3/8`。

### `ifactor` / `isprime` / `nextprime`

- 语法：`ifactor(n)`、`isprime(n)`、`nextprime(n)`
- 说明：支持任意精度整数。质因数列表见 `ifactors`，前一个素数见 `prevprime`。
- 示例：`ifactor(360) => 2^3*3^2*5`；`nextprime(100) => 101`。

### `gcd` / `lcm`

- 语法：`gcd(a, b, ...)`、`lcm(a, b, ...)`
- 说明：计算整数或多项式的最大公约数与最小公倍数，支持列表参数。扩展欧几里得算法见 `iegcd` 与 `egcd`。
- 示例：`gcd(48, 180) => 12`；`lcm(x^2-1, x^2-2*x+1) => (x-1)^2*(x+1)`。

### `iquo` / `irem` / `powmod`

- 语法：`iquo(a, b)`、`irem(a, b)`、`powmod(a, n, m)`
- 说明：整数欧氏除法的商、余数与大整数模幂 $a^n \bmod m$；同时返回商余见 `iquorem`。
- 示例：`iquo(23, 5) => 4`；`irem(23, 5) => 3`；`powmod(2, 100, 1000) => 376`。

### `comb` / `perm` / `factorial`

- 语法：`comb(n, k)`、`perm(n, k)`、`factorial(n)`
- 说明：组合数、排列数与阶乘。$k > n$ 或 $k < 0$ 时 `comb` 与 `perm` 返回 `0`。
- 示例：`comb(10, 3) => 120`；`perm(5, 3) => 60`；`factorial(6) => 720`。

### `sqrt` / `surd` / `abs`

- 语法：`sqrt(x)`、`surd(x, n)`、`abs(x)`
- 说明：`surd(x,n)` 计算实数 $n$ 次方根，$x < 0$ 且 $n$ 为奇数时返回实负根。
- 示例：`surd(-8, 3) => -2`；`abs(3+4*i) => 5`。

### `floor` / `ceil` / `round`

- 语法：`floor(x)`、`ceil(x)`、`round(x[, digits])`
- 说明：向下取整、向上取整与四舍五入；`digits` 为负数时向小数点左侧取整。
- 示例：`floor(-2.3) => -3`；`ceil(2.1) => 3`；`round(pi, 4) => 3.1416`。

### `re` / `im` / `conj` / `arg`

- 语法：`re(z)`、`im(z)`、`conj(z)`、`arg(z)`
- 说明：提取复数的实部、虚部、共轭与辐角；直角与极坐标互转见 `polar_coordinates`、`rectangular_coordinates`。
- 示例：`re(3+4*i) => 3`；`im(3+4*i) => 4`；`conj(3+4*i) => 3-4*i`；`arg(1+i) => pi/4`。

### `purge`

- 语法：`purge(var)`
- 说明：解除用户变量或函数绑定，恢复为自由符号；也可在 `VARS` 弹窗按 `BS` 删除。
- 示例：`a:=10; purge(a); a+1 => a+1`。

## 统计、概率分布、序列与随机数 `Stat`

### `mean` / `stddev` / `variance` / `median`

- 语法：`mean(L[, W])`、`stddev(L[, W])`、`variance(L[, W])`、`median(L[, W])`
- 说明：计算均值、总体标准差、总体方差与中位数，可选权重列表 `W`；样本标准差见 `stddevp`/`stdDev`。
- 示例：`mean([2,4,6,8]) => 5`；`median([1,9,3,7]) => 5`。

### `sort` / `size` / `min` / `max`

- 语法：`sort(L)`、`size(obj)`、`min(L)`、`max(L)`
- 说明：升序排序、返回对象长度与求最值；矩阵行列维数见 `dim`。
- 示例：`sort([5,1,4,2]) => [1,2,4,5]`；`size([10,20,30]) => 3`。

### `seq`

- 语法：`seq(expr, var, a, b[, step])`
- 说明：按步长生成序列列表，默认步长 1。
- 示例：`seq(k^2, k, 1, 5) => [1, 4, 9, 16, 25]`。

### `binomial`

- 语法：`binomial(n, p, k)`
- 说明：二项分布概率质量函数；累计分布与分位数见 `binomial_cdf`、`binomial_icdf`。
- 示例：`binomial(5, 0.5, 2) => 0.3125`。

### `normald` / `normal_cdf`

- 语法：`normald(mu, sigma, x)`、`normal_cdf(mu, sigma, x[, y])`
- 说明：正态分布 PDF 与 CDF；省略 `mu, sigma` 时默认标准正态分布；分位数见 `normal_icdf`。
- 示例：`normal_cdf(0, 1, -1, 1) => 0.682689492137`。

### `rand` / `randint`

- 语法：`rand([n])`、`randint(a, b)`
- 说明：`rand()` 返回 $[0,1)$ 浮点数，`rand(n)` 返回 $0..n-1$ 整数，`randint(a,b)` 返回 $[a,b]$ 整数；`srand` 设置种子。
