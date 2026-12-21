# Calc 函数目录：微积分、代数、求解与矩阵

本文与 [三角、数论、统计与复数](./03-catalog-more.md) 涵盖 `MATH` 键打开的 CAS 函数目录，共 125 项命令，以及 `F1` CAS、`F2` 函数快捷面板条目。

## 快捷面板 `F1` / `F2`

| # | `F1` CAS 模板 | 功能 | `F2` 函数模板 | 功能 |
| --- | --- | --- | --- | --- |
| 1 | `diff(,x)` | 求导数 | `sqrt()` | 平方根 |
| 2 | `int(,x)` | 不定或定积分 | `abs()` | 绝对值 / 复数模 |
| 3 | `solve(=0,x)` | 实数解方程 | `pi` | 圆周率 $\pi$ |
| 4 | `factor()` | 因式分解 | `e` | 自然常数 $e$ |
| 5 | `expand()` | 代数展开 | `i` | 虚数单位 $i$ |
| 6 | `simplify()` | 符号化简 | `infinity` | 正无穷大 $+\infty$ |
| 7 | `limit(,x,0)` | 求极限 | `sum(,x,1,10)` | 符号或有限求和 |
| 8 | `series(,x,0,5)` | 级数展开 | `det()` | 矩阵行列式 |
| 9 | `subst(,x=)` | 变量代入 | `rref()` | 简化行阶梯形 |
| 0 | `partfrac()` | 部分分式分解 | `approx()` | 浮点数值近似 |

## 微积分与积分变换 `Calc`

### `diff`

- 语法：`diff(expr, x[, n])`、`diff(expr, [x, y, ...])`
- 说明：求一阶或 *n* 阶导数，高阶导也可写作 `diff(f, x$3)`。第二参数为变量列表时返回梯度；`expr` 为向量函数时返回雅可比矩阵。
- 示例：`diff(x^3*sin(x), x) => 3*x^2*sin(x)+x^3*cos(x)`；`diff(exp(2*x), x, 3) => 8*exp(2*x)`。

### `integrate` / `int`

- 语法：`int(f, x[, a, b])`、`integrate(f, x[, a, b])`
- 说明：不定积分或定积分，支持含 `-oo`/`oo` 的广义积分及发散判定。Xcas 模式下 `int` 与 `integrate` 等价。
- 示例：`int(1/(1+x^2), x) => atan(x)`；`int(exp(-x^2), x, 0, oo) => sqrt(pi)/2`。

### `limit`

- 语法：`limit(f, x, pt[, dir])`
- 说明：第四参数 `dir` 取 `1` 求右极限，取 `-1` 求左极限；省略时求双侧极限。
- 示例：`limit(sin(x)/x, x, 0) => 1`；`limit(1/x, x, 0, 1) => +infinity`。

### `series`

- 语法：`series(f, x, pt, order)`
- 说明：在 `x = pt` 处展开至 *order* 阶广义幂级数，支持洛朗级数与分数幂展开。可用 `convert(..., polynom)` 去掉 `order_size` 截断项。
- 示例：`series(sin(x), x, 0, 5) => x-x^3/6+x^5/120+x^6*order_size(x)`。

### `taylor`

- 语法：`taylor(f, x=x0, order[, polynom])`、`taylor(f, x, order[, x0])`
- 说明：在 *x0* 处做泰勒展开；4 参数形式省略 *x0* 时默认为 0。附加 `polynom` 可直接返回多项式。
- 示例：`taylor(exp(x), x=0, 4, polynom) => 1+x+x^2/2+x^3/6+x^4/24`。

### `sum`

- 语法：`sum(expr, x, a, b)`、`sum(L)`
- 说明：有限或无穷符号级数求和；传入单个列表 `L` 时返回元素之和。
- 示例：`sum(1/k^2, k, 1, oo) => pi^2/6`；`sum(k^2, k, 1, n) => (2*n^3+3*n^2+n)/6`。

### `product`

- 语法：`product(expr, x, a, b)`、`product(L)`
- 说明：有限或符号连乘；传入单个列表时返回元素之积。
- 示例：`product(k, k, 1, 6) => 720`；`product(1-1/k^2, k, 2, 5) => 3/5`。

### `desolve`

- 语法：`desolve(ode[, x], y)`
- 说明：符号求解常微分方程及初值问题。导数记为 `y'`、`y''`，初值条件用列表或 `and` 并列传入。
- 示例：`desolve(y''+y=0, y) => c_0*cos(x)+c_1*sin(x)`；`desolve([y'+2*y=exp(-x), y(0)=1], x, y) => exp(-x)`。

### `laplace`

- 语法：`laplace(f, t, s)`
- 说明：单边拉普拉斯变换。
- 示例：`laplace(t*exp(-a*t), t, s) => 1/(s+a)^2`；`laplace(sin(w*t), t, s) => w/(s^2+w^2)`。

### `ilaplace`

- 语法：`ilaplace(F, s, t)`
- 说明：拉普拉斯逆变换。
- 示例：`ilaplace(1/(s*(s+2)), s, t) => 1/2-exp(-2*t)/2`。

### `fourier_an` / `fourier_bn`

- 语法：`fourier_an(f, x, T, n)`、`fourier_bn(f, x, T, n)`
- 说明：周期为 *T* 的函数第 *n* 次实傅里叶余弦与正弦系数；复指数系数见 `fourier_cn`。
- 示例：`fourier_bn(x, x, 2*pi, n) => -2*cos(pi*n)/n`。

### `grad`

- 语法：`grad(f, [x, y, ...])`
- 说明：计算标量场的梯度向量。
- 示例：`grad(x^2*y + z^3, [x,y,z]) => [2*x*y, x^2, 3*z^2]`。

### `curl`

- 语法：`curl([Fx, Fy, Fz], [x, y, z])`
- 说明：计算三维向量场的旋度。
- 示例：`curl([y*z, x*z, x*y], [x,y,z]) => [0, 0, 0]`。

### `divergence`

- 语法：`divergence([Fx, Fy, Fz], [x, y, z])`
- 说明：计算向量场的散度。
- 示例：`divergence([x^2, y^2, z^2], [x,y,z]) => 2*x+2*y+2*z`。

### `hessian`

- 语法：`hessian(f, [x, y, ...])`
- 说明：计算标量函数的二阶偏导海森矩阵。
- 示例：`hessian(x^2 + 3*x*y + y^3, [x,y]) => [[2, 3], [3, 6*y]]`。

### `jacobian` 替代命令

- 语法：`derive([f1, f2, ...], [x, y, ...])`、`diff([f1, f2, ...], [x, y, ...])`
- 说明：固件未提供独立命令 `jacobian`，直接用 `derive` 或 `diff` 计算向量函数的雅可比矩阵。
- 示例：`derive([x*y, x^2-y], [x,y]) => [[y, x], [2*x, -1]]`。

## 代数化简与多项式运算 `Alg`

### `simplify`

- 语法：`simplify(expr)`
- 说明：综合化简代数、三角、对数与根式表达式。纯有理化简优先使用开销更低的 `normal` 或 `ratnormal`。
- 示例：`simplify(sin(x)^2 + cos(x)^2 + (x^2-1)/(x-1)) => x+2`。

### `factor` / `cfactor`

- 语法：`factor(expr[, ext])`、`cfactor(expr)`
- 说明：`factor` 在有理数域或可选代数扩张上分解，`cfactor` 在复数域上分解。整数质因数分解用 `ifactor`。
- 示例：`factor(x^4-1) => (x-1)*(x+1)*(x^2+1)`；`cfactor(x^2+1) => (x-i)*(x+i)`。

### `expand`

- 语法：`expand(expr)`
- 说明：展开乘积、幂次与括号，保持分式不通分。
- 示例：`expand((x+y)^3) => x^3+3*x^2*y+3*x*y^2+y^3`。

### `normal` / `ratnormal`

- 语法：`normal(expr)`、`ratnormal(expr)`
- 说明：将有理式化为最简分式；`normal` 同时处理根式依赖，`ratnormal` 仅做纯有理化简。
- 示例：`normal((x^2-1)/(x^2-2*x+1)) => (x+1)/(x-1)`。

### `partfrac`

- 语法：`partfrac(rat_expr[, x])`
- 说明：实数域部分分式分解；复数域分解见 `cpartfrac`。
- 示例：`partfrac(1/(x^2-1), x) => 1/(2*(x-1))-1/(2*(x+1))`。

### `collect`

- 语法：`collect(expr[, x])`
- 说明：按指定变量合并同类项并提取公因式。
- 示例：`collect(a*x+b*x+a+b) => (a+b)*(x+1)`。

### `subst`

- 语法：`subst(expr, var=val)`、`subst(expr, [v1,v2], [a1,a2])`
- 说明：替换变量或子表达式，不修改原变量绑定。
- 示例：`subst(x^2+2*x, x=a+1) => (a+1)^2+2*(a+1)`。

### `numer` / `denom` / `f2nd`

- 语法：`numer(f)`、`denom(f)`、`f2nd(f)`
- 说明：提取分子、分母，或由 `f2nd` 返回 `[分子, 分母]`。
- 示例：`f2nd((x+1)/(x-2)) => [x+1, x-2]`。

### `coeff` / `degree`

- 语法：`coeff(poly, x[, n])`、`degree(poly[, x])`
- 说明：提取多项式 *n* 次项系数与次数；省略 *n* 返回降幂系数列表。
- 示例：`coeff(3*x^4-5*x+2, x, 1) => -5`；`degree(3*x^4-5*x+2, x) => 4`。

### `quo` / `rem`

- 语法：`quo(p, q[, x])`、`rem(p, q[, x])`
- 说明：多项式带余除法的商式与余式；同时返回见 `quorem`。
- 示例：`quo(x^3-1, x-2, x) => x^2+2*x+4`；`rem(x^3-1, x-2, x) => 7`。

### `propfrac`

- 语法：`propfrac(p/q)`
- 说明：将假分式或假分数拆分为商加真分式。
- 示例：`propfrac((x^2+1)/(x-1)) => x+1+2/(x-1)`；`propfrac(17/5) => 3+2/5`。

### `canonical_form`

- 语法：`canonical_form(quad[, x])`
- 说明：将二次多项式配方为顶点式。
- 示例：`canonical_form(2*x^2-8*x+11, x) => 2*(x-2)^2+3`。

## 方程与数值求解 `Solve`

### `solve` / `csolve`

- 语法：`solve(eqs, vars)`、`csolve(eqs, vars)`
- 说明：`solve` 默认在实数域求解，`csolve` 在复数域求解；省略等号时默认求解 `expr=0`。
- 示例：`solve(x^2-5*x+6=0, x) => [2, 3]`；`csolve(x^2+4=0, x) => [-2*i, 2*i]`。

### `fsolve`

- 语法：`fsolve(eq, x, guess_or_interval[, solver])`
- 说明：数值求解非线性方程或方程组。第三参数可为初值或区间 `0..2`，第四参数可选 `brent_solver`、`newton_solver`、`bisection_solver` 等。
- 示例：`fsolve(cos(x)=x, x, 0..1) => 0.739085133215`。

### `linsolve`

- 语法：`linsolve(eqs, vars)`、`linsolve(A, b)`
- 说明：线性方程组专用求解器，支持方程列表或矩阵形式 $Ax=b$。
- 示例：`linsolve([2*x+y=5, x-3*y=-1], [x,y]) => [2, 1]`。

### `zeros` / `czeros`

- 语法：`zeros(expr, x)`、`czeros(expr, x)`
- 说明：求实数零点或复数零点，等价于 `solve(expr=0, x)` 与 `csolve(expr=0, x)`。
- 示例：`zeros(x^3-x, x) => [-1, 0, 1]`。

### `proot`

- 语法：`proot(coeffs)`、`proot(poly)`
- 说明：求一元多项式的全部复数数值根；仅求实根见 `realproot`。
- 示例：`proot([1, 0, -2, -4]) => [2.0, -1.0-1.0*i, -1.0+1.0*i]`。

### `isolve` 替代命令

- 语法：`iegcd(a, b)`、`abcuv(a, b, c)`、`ichinrem([r1,m1],[r2,m2])`
- 说明：固件未提供 `isolve`。求解丢番图方程用 `iegcd` 或 `abcuv`，求解同余方程组用 `ichinrem`。
- 示例：`iegcd(15, 21) => [3, -2, 3]`。

### `rsolve`

- 语法：`rsolve(eq, u(n)[, init])`
- 说明：符号求解常系数线性递推方程及初值问题。
- 示例：`rsolve(u(n+1)=2*u(n)+1, u(n), u(0)=1) => 2*2^n-1`。

### `newton`

- 语法：`newton(expr, x, x0[, eps, maxiter])`
- 说明：牛顿-拉夫逊法数值求根。
- 示例：`newton(x^2-2, x, 1.5) => 1.41421356237`。

## 矩阵与线性代数 `Mat`

矩阵表示为嵌套行列表，如 `[[1,2],[3,4]]`，也可直接引用矩阵编辑器保存的 `M1`–`M9`。

### `det` / `trace` / `rank`

- 语法：`det(M)`、`trace(M)`、`rank(M)`
- 说明：行列式、迹与矩阵秩，支持符号元素。
- 示例：`det([[1,2],[3,4]]) => -2`；`trace([[1,2],[3,4]]) => 5`；`rank([[1,2],[2,4]]) => 1`。

### `rref`

- 语法：`rref(M)`
- 说明：高斯-若尔当消元化为行简化阶梯形。
- 示例：`rref([[1,1,5],[1,-1,1]]) => [[1, 0, 3], [0, 1, 2]]`。

### `inv` / `tran`

- 语法：`inv(M)`、`tran(M)`
- 说明：逆矩阵与转置矩阵；共轭转置见 `trn(M)`。
- 示例：`inv([[1,2],[3,4]]) => [[-2, 1], [3/2, -1/2]]`。

### `eigenvals` / `eigenvects`

- 语法：`eigenvals(M)`、`eigenvects(M)`
- 说明：特征值别名 `egvl`；特征向量别名 `egv`，返回 `[P, D]` 满足 $M = P D P^{-1}$。
- 示例：`eigenvals([[2,1],[1,2]]) => 3, 1`。

### `charpoly`

- 语法：`charpoly(M[, x])`
- 说明：特征多项式 $\det(xI - M)$；省略 `x` 返回降幂系数列表。
- 示例：`charpoly([[2,1],[1,2]], x) => x^2-4*x+3`。

### `dot` / `cross`

- 语法：`dot(u, v)`、`cross(u, v)`
- 说明：向量点积与三维向量叉积。
- 示例：`dot([1,2,3], [4,5,6]) => 32`；`cross([1,0,0], [0,1,0]) => [0, 0, 1]`。

### `idn`

- 语法：`idn(n)`
- 说明：生成 $n \times n$ 单位矩阵。
- 示例：`idn(3) => [[1,0,0],[0,1,0],[0,0,1]]`。

### `lu` / `qr` / `svd`

- 语法：`lu(M)`、`qr(M)`、`svd(M)`
- 说明：分别返回 `[P, L, U]`、`[Q, R]` 与数值奇异值分解 `[U, S, V]`。

### `ker` / `image`

- 语法：`ker(M)`、`image(M)`
- 说明：返回零空间与列空间的一组基向量。
- 示例：`ker([[1,2,3],[2,4,6]]) => [[-2,1,0],[-3,0,1]]`。

### `l2norm`

- 语法：`l2norm(v)`
- 说明：欧几里得 2-范数；1-范数与无穷范数见 `l1norm`、`linfnorm`。
- 示例：`l2norm([3, 4]) => 5`。
