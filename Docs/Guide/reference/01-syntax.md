# 运算语法、内置常量与保留关键字

## Xcas 语法模式与运算符

FlintOS Calc 默认采用标准 Xcas 语法模式并开启自动同类项合并，对应 Giac 设置 `python_compat(0)` 与 `autosimplify("regroup")`。`^` 表示乘方，`int(f,x)` 表示符号积分；列表与矩阵索引采用 0 基方括号 `L[0]`，也可配合 `mid` 或 `at` 访问。

| 运算符 / 记法 | 类别 | 说明与示例 |
| --- | --- | --- |
| `+`, `-`, `*`, `/`, `^` / `**` | 算术与乘方 | 乘方右结合：`2^3^2 = 512`；支持隐式乘法 `2x`、`3(x+1)` |
| `!`, `mod` | 阶乘与取模 | `5! = 120`；`17 mod 5 = 2`，等价于 `irem(17,5)` |
| `.+`, `.-`, `.*`, `./`, `.^` | 逐元素运算 | 列表或矩阵按元素运算，如 `[1,2,3].^2 => [1,4,9]` |
| `:=`, `=>` | 赋值与存储 | `a:=5` 或 `5=>a`；`f(x):=x^2+1` 定义函数 |
| `=`, `==`, `!=` | 方程与比较 | 单个 `=` 构造符号方程；`==`、`!=`、`<`、`<=`、`>`、`>=` 返回布尔值 |
| `and`, `or`, `not`, `xor` | 逻辑运算 | 布尔条件组合，用于 `when`、`ifte`、`piecewise` 与 `if` |
| `\|_` | 极坐标复数 | `2\|_(pi/3)` 表示 $2e^{i\pi/3} = 1 + \sqrt{3}i$ |
| `->` | 匿名函数 | `(x->x^2+1)(3) => 10`；常与 `map`、`select`、`apply` 配合 |
| `a..b` | 区间记法 | 用于 `fsolve(cos(x)=x, x=0..1)` 或切片 |
| `[...]`, `[[...]]` | 列表与矩阵 | 列表 `[1,2,3]`；矩阵 `[[1,2],[3,4]]`；集合写作 `%{...}` 或 `set[...]` |
| `ans` | 上一结果 | 引用最近一次有效结果 |
| `;` / `:;` | 语句分隔 | 多条语句用分号分隔；末尾加 `:;` 抑制输出 |

## 内置数学常量与系统变量

| 常量 / 符号 | 数学值 / 含义 | 说明 |
| --- | --- | --- |
| `pi`, `PI`, `Pi` | $\pi \approx 3.14159265359$ | 圆周率 |
| `e` | $e \approx 2.71828182846$ | 自然对数底数 |
| `i`, `I` | $\sqrt{-1}$ | 虚数单位；EE 求解器亦接受 `j`/`J` |
| `oo`, `infinity`, `plus_inf`, `inf` | $+\infty$ | 正无穷；`-oo` 为 $-\infty$，`unsigned_inf` 为无符号无穷 $\infty$ |
| `euler_gamma` | $\gamma \approx 0.5772156649$ | 欧拉-马歇罗尼常数 |
| `true`/`True`, `false`/`False` | 布尔真/假 | 条件表达式与谓词返回值 |
| `undef` | 未定义值 | 出现 $0/0$、发散广义积分或无定义求值时返回 |
| `Digits`, `epsilon`, `angle_radian`, `approx_mode`, `complex_mode`, `all_trig_solutions` | CAS 模式变量 | `angle_radian` 与 `approx_mode` 每次求值前由界面设置同步 |

## 核心内置命令

除函数索引外，下列核心命令可直接在表达式中调用：

```text
ans, Ans, expand, purge, sto, ifte, when, mod, log, logb, ln, exp, sqrt,
asin, acos, atan, asinh, acosh, atanh, derive, limit, partfrac, product,
prod, regroup, factorial, cross, trn, sort, iquo, irem, quorem, iquorem,
ifactors, subs, subsop, pcoeff, greduce, lgamma, ugamma, randNorm, srand,
print, throw, bitand, bitnot, bitxor, shift, rotate, equal, same, not,
xor, union, intersect, minus, is_inside
```

## 保留关键字与选项常量

- **流程控制与函数定义**：`if, then, elif, else, fi, end_if, for, from, to, downto, by, step, in, do, od, end_do, end_for, while, end_while, until, continue, next, switch, case, default, otherwise, end_case, esac, proc, end_proc, func, function, endfunc, begin, end, local, global, var, args, return, try, catch, try_catch, IFERR, THEN, ELSE, END`，以及法语同义词 `si, alors, sinon, fsi, pour, de, jusque, pas, faire, ffaire, fpour, tantque, ftantque, fonction, ffonction, ffunction, retourne`。
- **数值求根与积分选项**：`bisection_solver, brent_solver, dnewton_solver, falsepos_solver, hybrid_solver, hybridj_solver, hybrids_solver, hybridsj_solver, newton_solver, newtonj_solver, secant_solver, steffenson_solver, gauss15, left_rectangle, right_rectangle, middle_point, trapezoid, simpson, rombergt, rombergm, adaptive`，以及法语同义词 `rectangle_gauche, rectangle_droit, point_milieu, trapeze`。
- **代数、多项式与矩阵分解选项**：`algebraic, bareiss, base, confrac, double, expln, expression, faddeev, fadeev, float, fullparfrac, golub_reinsch_decomp, golub_reinsch_mod_decomp, identifier, integer, jacobi_decomp, keep_pivot, minor_det, negint, nonnegint, nonposint, parfrac, plex, polynom, posint, rational, rational_det, revlex, rur, set, tdeg, trig, unfactored, of`。
- **布尔、集合与绘图属性常量**：`true, True, false, False, intersect, union, minus, axes, filled, rempli, black, noir, white, blanc, red, rouge, green, vert, blue, bleu, cyan, magenta, yellow, jaune, line_width_2..line_width_8, plus_point, rhombus_point, square_point, star_point, triangle_point, quadrant1..quadrant4, gl_x, gl_y, nstep, resolution, tstep, ustep, vstep, xstep, ystep, zstep`。

## 结果大小与输出长度限制

- **`Result too large`**：符号表达式复杂度超过 256 个节点时中止输出并清除 `ans`。
- **`Result too long - use ans`**：格式化文本达到 256 字节时截断显示但保留完整 `ans`，可继续执行 `approx(ans)` 或索引提取；矩阵与列表可按 `F3` `F<>D` 缩减有效位数预览。
