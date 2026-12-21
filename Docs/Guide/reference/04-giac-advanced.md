# Giac CAS 进阶函数

除 `MATH` 键目录收录的 125 项命令外，内置 Giac 引擎还提供以下常用函数。

## 微积分扩展、特殊函数与向量分析

| 函数名 | 调用语法 | 功能说明与示例 |
| --- | --- | --- |
| `Gamma` / `Beta` | `Gamma(z)` / `Beta(x,y)` | 伽马与贝塔函数；`Gamma(5) => 24`，`Gamma(1/2) => sqrt(pi)` |
| `lgamma` / `ugamma` | `lgamma(a,x)` / `ugamma(a,x)` | 下、上不完全伽马函数 |
| `Zeta` / `Psi` | `Zeta(s)` / `Psi(x[,n])` | 黎曼 $\zeta$ 函数与多伽马函数；`Zeta(2) => pi^2/6` |
| `erf` / `erfc` | `erf(x)` / `erfc(x)` | 误差函数与互补误差函数 |
| `Si` / `Ci` / `Ei` | `Si(x)`, `Ci(x)`, `Ei(x)` | 正弦积分、余弦积分与指数积分 |
| `besselJ/Y/I/K` | `besselJ(n,x)` 等 | 第一、二类与修正贝塞尔函数，大写 `BesselJ..K` 等价 |
| `Airy_Ai` / `Airy_Bi` | `Airy_Ai(x)`, `Airy_Bi(x)` | 艾里函数 |
| `Dirac` / `Heaviside` | `Dirac(x)`, `Heaviside(x)` | 狄拉克冲激与单位阶跃函数，可配合 `laplace`/`ilaplace` |
| `sign` / `atan2` / `logb` | `sign(x)`, `atan2(y,x)`, `logb(x,b)` | 符号函数、四象限反正切与任意底对数 |
| `cot/sec/csc` | `cot(x)`, `acot(x)`, `coth(x)` 等 | 余切、正割、余割及其反函数与双曲函数 |
| `odesolve` | `odesolve(f(t,y), t=t0..t1, y0)` | 自适应步长数值求解常微分方程初值问题 |
| `romberg` / `nInt` | `romberg(f, x, a, b)` / `nInt(f,x,a,b)` | 龙贝格法与自适应数值定积分 |
| `fMin` / `fMax` | `fMin(f, x=a..b)` / `fMax(f, x=a..b)` | 数值搜索局部极小、极大值点 |
| `residue` | `residue(f, x, a)` | 复变函数在 $x = a$ 处的留数 |
| `laplacian` / `div` | `laplacian(f, [x,y,z])` | 拉普拉斯算子与散度 |
| `potential` / `vpotential` | `potential(F, [x,y,z])` | 无旋场标量势与无源场向量势 |
| `ibpdv` / `ibpu` | `ibpdv([f, g], x)` | 分部积分辅助函数 |

## 高等线性代数、矩阵构造与二次型

| 函数名 | 调用语法 | 功能说明 |
| --- | --- | --- |
| `cholesky` | `cholesky(M)` | 对称正定矩阵 Cholesky 分解 $M = LL^T$ |
| `hessenberg` / `schur` | `hessenberg(M)` / `schur(M)` | 上 Hessenberg 约化与舒尔分解 |
| `jordan` | `jordan(M)` | 若尔当标准型 $[P, J]$ |
| `ismith` / `ihermite` | `ismith(M)` / `ihermite(M)` | 整数矩阵史密斯与埃尔米特标准型 |
| `gramschmidt` | `gramschmidt(V[, normalize])` | 格拉姆-施密特正交化，第二参数取 `1` 单位化 |
| `pcar` / `pmin` | `pcar(M, x)` / `pmin(M, x)` | 特征多项式与最小多项式 |
| `companion` / `sylvester` | `companion(p, x)` / `sylvester(p,q,x)` | 伴随矩阵与西尔维斯特矩阵 |
| `gauss` / `q2a` / `a2q` | `gauss(q, vars)`, `q2a(q, vars)` | 二次型配方法与对称矩阵互转 |
| `cond` / `frobenius_norm` | `cond(M[, p])`, `frobenius_norm(M)` | 条件数与弗罗贝尼乌斯范数；另含 `l1norm`、`linfnorm` |
| `basis` / `ibasis` | `basis(V)` / `ibasis(U, W)` | 子空间基与交集基 |
| `diag` / `blockmatrix` | `diag([a,b,c])`, `blockmatrix(r,c,L)` | 对角与分块矩阵；另含 `hilbert`、`vandermonde`、`hadamard` |
| `matpow` / `exp` | `matpow(M, n)` / `exp(M)` | 矩阵幂与矩阵指数 $e^M$ |
| `simult` / `ref` | `simult(A, B)` / `ref(M)` | 多右端线性方程组求解与行阶梯形 |
| `adjoint_matrix` / `trn` | `adjoint_matrix(M)` / `trn(M)` | 伴随矩阵与共轭转置 |

## 多项式、Gröbner 基与数论

| 函数名 | 调用语法 | 功能说明 |
| --- | --- | --- |
| `gbasis` / `greduce` | `gbasis(polys, vars[, order])` | Gröbner 基与归约，序可选 `plex`/`tdeg`/`revlex` |
| `resultant` | `resultant(p, q, x)` | 两多项式的结式 |
| `sturm` / `sturmab` | `sturmab(p, x, a, b)` | 施图姆序列与 $(a,b]$ 内实根计数 |
| `realproot` | `realproot(p[, eps])` | 一元多项式实数根 |
| `cpartfrac` | `cpartfrac(f, x)` | 复数域部分分式展开 |
| `horner` / `ptayl` | `horner(p, a[, x])` / `ptayl(p, a, x)` | 秦九韶求值与平移展开 |
| `symb2poly` / `poly2symb` | `symb2poly(p, x)` / `poly2symb(L, x)` | 符号多项式与系数列表互转 |
| `tchebyshev1/2` | `tchebyshev1(n, x)` 等 | 切比雪夫、勒让德、埃尔米特、拉盖尔与分圆多项式 |
| `iegcd` / `egcd` / `abcuv` | `iegcd(a,b)`, `abcuv(a,b,c)` | 扩展欧几里得算法与贝祖系数 |
| `ichinrem` / `chinrem` | `ichinrem([r1,m1],[r2,m2])` | 中国剩余定理 |
| `euler` / `idivis` / `divisors` | `euler(n)`, `idivis(n)` | 欧拉函数与全部约数 |
| `prevprime` / `ifactors` / `pa2b2` | `ifactors(n)`, `pa2b2(p)` | 前一素数、质因数幂次与 $4k+1$ 素数平方和分解 |
| `smod` | `smod(a, m)` | 对称取模，结果落于 $(-m/2, m/2]$ |

## 概率分布、非线性回归、信号变换与置换群

| 函数名 | 调用语法 | 功能说明 |
| --- | --- | --- |
| `student` / `_cdf` / `_icdf` | `student_icdf(df, p)` 等 | $t$ 分布 PDF、CDF 与分位数 |
| `chisquare` / `_cdf` / `_icdf` | `chisquare_cdf(df, x)` 等 | $\chi^2$ 分布 PDF、CDF 与分位数 |
| `fisher` / `_cdf` / `_icdf` | `fisher_cdf(d1, d2, x)` 等 | $F$ 分布 PDF、CDF 与分位数 |
| `poisson` / `geometric` | `poisson(lam, k)`, `geometric(p,k)` | 泊松与几何分布，均配 `_cdf`/`_icdf` |
| `exponential` / `uniform` / `cauchy` / `weibull` | `weibull(k,l,x)` 等 | 连续分布族，含 `gammad`、`betad`，均配 `_cdf`/`_icdf` |
| `normal_icdf` / `binomial_cdf/icdf` | `normal_icdf(m, s, p)` | 正态与二项分布累计概率及分位数 |
| `quartiles` / `quantile` | `quartiles(L)`, `quantile(L, p)` | 五数概括与任意分位数 |
| `covariance` / `correlation` | `covariance(X,Y)`, `correlation(X,Y)` | 协方差与 Pearson 相关系数 |
| 6 种回归 | `polynomial_regression(X,Y,deg)` | `linear_`、`polynomial_`、`exponential_`、`logarithmic_`、`power_`、`logistic_regression` |
| `ranm` / `randvector` / `randpoly` | `ranm(r,c[,dist])`, `randNorm(m,s)` | 随机矩阵、向量、多项式与正态/指数随机数 |
| `fft` / `ifft` | `fft(L)` / `ifft(L)` | 基-2 FFT 与逆变换，长度须为 $2^m$ |
| `ztrans` / `invztrans` | `ztrans(f, n, z)` / `invztrans(F,z,n)` | 单边符号 $Z$ 变换与逆变换 |
| `fourier_cn` | `fourier_cn(f, x, T, n)` | 复指数傅里叶系数 |
| `cycles2permu` / `permu2cycles` | `permu2cycles([1,2,0])` | 置换与轮换互转；另含 `nextperm`、`prevperm`、`signature`、`permuorder`、`perminv`、`groupermu` |

## 列表、函数式编程、假设约束与表达式变换

| 函数名 | 调用语法 | 功能说明 |
| --- | --- | --- |
| `map` / `apply` / `select` | `map(L, f)`, `select(pred, L)` | 映射、谓词过滤；`zip` 配对合并 |
| `concat` / `append` / `prepend` | `concat(L1, L2)`, `append(L, x)` | 拼接、追加与头部插入；`revlist` 反转，`flatten` 展平 |
| `head` / `tail` / `mid` | `mid(L, pos[, len])` | 首元素、剩余列表与子串提取 |
| `makelist` / `makemat` / `matrix` | `matrix(r, c, (j,k)->expr)` | 按通项构造列表或矩阵；`list2mat`/`mat2list` 互转 |
| `cumsum` / `deltalist` / `count` | `cumsum(L)`, `count_eq(v, L)` | 前缀和、差分与条件计数 |
| `when` / `ifte` / `piecewise` | `piecewise(x<0, -x, x)` | 分段函数与条件求值；`piecewise` 支持求导积分 |
| `assume` / `additionally` / `about` | `assume(a>0)`, `about(a)` | 为符号变量附加定义域或类型约束 |
| `unapply` / `quote` / `eval` | `unapply(expr, x)` | 封装为函数、延迟求值与强制求值 |
| `convert` / `hyp2exp` / `tlin` | `convert(expr, parfrac)` | 表示形式转换；`tlin` 线性化三角乘积 |
| `polar_coordinates` / `rectangular_coordinates` | `polar_coordinates(1+i)` | 直角与极坐标互转 |
| `string` / `expr` / `cat` | `string(123)`, `expr("2+3")` | 表达式与字符串互转及拼接；`asc`/`char`、`type`/`subtype` |
| `time` / `restart` | `time(expr)` | 测量耗时；`restart` 重置符号表 |
