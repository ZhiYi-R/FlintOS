#include "CalcCatalog.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

static const char *const kCatNames[CAT_COUNT] = {
    "All", "Calc", "Alg", "Solve", "Mat", "Trig", "Num", "Stat"
};
static const char *const kCatNamesZh[CAT_COUNT] = {
    "全部", "微积分", "代数", "求解", "矩阵", "三角", "数论", "统计"
};

/* Curated ~125 Giac CAS commands stored strictly in .rodata (0 B RAM) */
static const CalcCatalogEntry kCatalog[] = {
    /* Calculus (CAT_CALC) */
    { CAT_CALC, "diff",       "diff(,x)",         3, "diff(expr,x) derivative",    "求导 diff(f,x)" },
    { CAT_CALC, "integrate",  "integrate(,x)",    3, "integrate(f,x[,a,b])",       "符号积分(不定/定)" },
    { CAT_CALC, "int",        "int(,x)",          3, "int(f,x[,a,b]) integral",    "积分 int(f,x[,a,b])" },
    { CAT_CALC, "limit",      "limit(,x,0)",      5, "limit(f,x,pt[,dir])",        "极限 limit(f,x,a)" },
    { CAT_CALC, "series",     "series(,x,0,5)",   7, "series(f,x,pt,order)",       "级数展开" },
    { CAT_CALC, "taylor",     "taylor(,x,0,5)",   7, "taylor(f,x,pt,order)",       "泰勒多项式展开" },
    { CAT_CALC, "sum",        "sum(,x,1,10)",     8, "sum(expr,x,a,b)",            "符号/数值求和" },
    { CAT_CALC, "product",    "product(,x,1,10)", 8, "product(expr,x,a,b)",        "符号/数值连乘" },
    { CAT_CALC, "desolve",    "desolve(,y)",      3, "desolve(ode,y) ODE",         "常微分方程求解" },
    { CAT_CALC, "laplace",    "laplace(,x,s)",    5, "laplace(f,x,s)",             "拉普拉斯变换" },
    { CAT_CALC, "ilaplace",   "ilaplace(,s,x)",   5, "ilaplace(F,s,x)",            "拉普拉斯逆变换" },
    { CAT_CALC, "fourier_an", "fourier_an(,x,T,n)", 7, "Fourier cos coeff",        "傅里叶余弦系数" },
    { CAT_CALC, "fourier_bn", "fourier_bn(,x,T,n)", 7, "Fourier sin coeff",        "傅里叶正弦系数" },
    { CAT_CALC, "grad",       "grad(,[x,y])",     7, "grad(f,[x,y,...])",          "标量场梯度" },
    { CAT_CALC, "curl",       "curl(,[x,y,z])",   9, "curl([fx,fy,fz],[x,y,z])",   "三维向量场旋度" },
    { CAT_CALC, "divergence", "divergence(,[x,y,z])", 9, "divergence(F,vars)",     "向量场散度" },
    { CAT_CALC, "hessian",    "hessian(,[x,y])",  7, "hessian(f,vars)",            "海森矩阵" },
    { CAT_CALC, "jacobian",   "jacobian(,[x,y])", 7, "jacobian(F,vars)",           "雅可比矩阵" },

    /* Algebra (CAT_ALG) */
    { CAT_ALG,  "simplify",   "simplify()",       1, "simplify(expr)",             "表达式化简" },
    { CAT_ALG,  "factor",     "factor()",         1, "factor(poly)",               "有理因式分解" },
    { CAT_ALG,  "cfactor",    "cfactor()",        1, "cfactor(poly) over C",       "复数域因式分解" },
    { CAT_ALG,  "expand",     "expand()",         1, "expand(expr)",               "多项式展开" },
    { CAT_ALG,  "normal",     "normal()",         1, "normal(rat_expr)",           "有理分式约分" },
    { CAT_ALG,  "partfrac",   "partfrac()",       1, "partfrac(rat_expr)",         "部分分式展开" },
    { CAT_ALG,  "collect",    "collect()",        1, "collect(expr)",              "合并同类项" },
    { CAT_ALG,  "ratnormal",  "ratnormal()",      1, "ratnormal(expr)",            "有理正规化" },
    { CAT_ALG,  "subst",      "subst(,x=)",       4, "subst(expr,x=val)",          "变量代入替换" },
    { CAT_ALG,  "numer",      "numer()",          1, "numer(frac)",                "取分式分子" },
    { CAT_ALG,  "denom",      "denom()",          1, "denom(frac)",                "取分式分母" },
    { CAT_ALG,  "coeff",      "coeff(,x,)",       4, "coeff(poly,x,deg)",          "取多项式系数" },
    { CAT_ALG,  "degree",     "degree(,x)",       3, "degree(poly,x)",             "取多项式次数" },
    { CAT_ALG,  "quo",        "quo(,,x)",         4, "quo(p,q,x) poly quot",       "多项式带余商" },
    { CAT_ALG,  "rem",        "rem(,,x)",         4, "rem(p,q,x) poly rem",        "多项式带余余式" },
    { CAT_ALG,  "propfrac",   "propfrac()",       1, "propfrac(p/q)",              "拆为多项式加真分式" },
    { CAT_ALG,  "canonical_form", "canonical_form()", 1, "complete square",        "二次式配方" },
    { CAT_ALG,  "f2nd",       "f2nd()",           1, "f2nd(frac)->[num,den]",      "分式拆为[分子,分母]" },

    /* Equations & Solvers (CAT_SOLVE) */
    { CAT_SOLVE, "solve",     "solve(=0,x)",      5, "solve(eq,x) real",           "实数域解方程" },
    { CAT_SOLVE, "csolve",    "csolve(=0,x)",     5, "csolve(eq,x) complex",       "复数域解方程" },
    { CAT_SOLVE, "fsolve",    "fsolve(=0,x,0)",   7, "fsolve(eq,x,guess)",         "数值求根" },
    { CAT_SOLVE, "linsolve",  "linsolve([],[x,y])", 8, "linsolve(eqs,vars)",       "线性方程组求解" },
    { CAT_SOLVE, "zeros",     "zeros(,x)",        3, "zeros(expr,x)",              "求表达式实零点" },
    { CAT_SOLVE, "czeros",    "czeros(,x)",       3, "czeros(expr,x) in C",        "求表达式复零点" },
    { CAT_SOLVE, "proot",     "proot([])",        2, "proot(coeffs) roots",        "由系数求多项式根" },
    { CAT_SOLVE, "isolve",    "isolve(=0,x)",     5, "integer solutions",          "整数解(丢番图)" },
    { CAT_SOLVE, "rsolve",    "rsolve(,u(n))",    6, "recurrence solver",          "递推关系求通项" },
    { CAT_SOLVE, "newton",    "newton(,x,0)",     5, "newton(f,x,x0)",             "牛顿迭代求根" },

    /* Matrix & Linear Algebra (CAT_MAT) */
    { CAT_MAT,  "det",        "det()",            1, "det(M) determinant",         "矩阵行列式" },
    { CAT_MAT,  "rref",       "rref()",           1, "rref(M) row echelon",        "行最简阶梯形" },
    { CAT_MAT,  "inv",        "inv()",            1, "inv(M) inverse",             "矩阵求逆" },
    { CAT_MAT,  "tran",       "tran()",           1, "tran(M) transpose",          "矩阵转置" },
    { CAT_MAT,  "eigenvals",  "eigenvals()",      1, "eigenvals(M)",               "矩阵特征值" },
    { CAT_MAT,  "eigenvects", "eigenvects()",     1, "eigenvects(M)",              "矩阵特征向量" },
    { CAT_MAT,  "charpoly",   "charpoly(,x)",     3, "charpoly(M,x)",              "矩阵特征多项式" },
    { CAT_MAT,  "rank",       "rank()",           1, "rank(M)",                    "矩阵的秩" },
    { CAT_MAT,  "trace",      "trace()",          1, "trace(M)",                   "矩阵的迹" },
    { CAT_MAT,  "dot",        "dot(,)",           2, "dot(u,v) dot product",       "向量点积" },
    { CAT_MAT,  "cross",      "cross(,)",         2, "cross(u,v) 3D cross",        "三维向量叉积" },
    { CAT_MAT,  "idn",        "idn()",            1, "idn(n) identity nxn",        "n阶单位矩阵" },
    { CAT_MAT,  "lu",         "lu()",             1, "lu(M) LU decomp",            "矩阵 LU 分解" },
    { CAT_MAT,  "qr",         "qr()",             1, "qr(M) QR decomp",            "矩阵 QR 分解" },
    { CAT_MAT,  "svd",        "svd()",            1, "svd(M) singular vals",       "奇异值分解 SVD" },
    { CAT_MAT,  "ker",        "ker()",            1, "ker(M) nullspace",           "矩阵零空间(核)" },
    { CAT_MAT,  "image",      "image()",          1, "image(M) col space",         "矩阵列空间(像)" },
    { CAT_MAT,  "l2norm",     "l2norm()",         1, "Euclidean norm",             "向量欧氏范数" },

    /* Trig, Hyperbolic & Exp/Log (CAT_TRIG) */
    { CAT_TRIG, "sin",        "sin()",            1, "sin(x)",                     "正弦 sin(x)" },
    { CAT_TRIG, "cos",        "cos()",            1, "cos(x)",                     "余弦 cos(x)" },
    { CAT_TRIG, "tan",        "tan()",            1, "tan(x)",                     "正切 tan(x)" },
    { CAT_TRIG, "asin",       "asin()",           1, "arcsin(x)",                  "反正弦 arcsin" },
    { CAT_TRIG, "acos",       "acos()",           1, "arccos(x)",                  "反余弦 arccos" },
    { CAT_TRIG, "atan",       "atan()",           1, "arctan(x)",                  "反正切 arctan" },
    { CAT_TRIG, "sinh",       "sinh()",           1, "hyperbolic sin",             "双曲正弦" },
    { CAT_TRIG, "cosh",       "cosh()",           1, "hyperbolic cos",             "双曲余弦" },
    { CAT_TRIG, "tanh",       "tanh()",           1, "hyperbolic tan",             "双曲正切" },
    { CAT_TRIG, "asinh",      "asinh()",          1, "inverse sinh",               "反双曲正弦" },
    { CAT_TRIG, "acosh",      "acosh()",          1, "inverse cosh",               "反双曲余弦" },
    { CAT_TRIG, "atanh",      "atanh()",          1, "inverse tanh",               "反双曲正切" },
    { CAT_TRIG, "exp",        "exp()",            1, "e^x exponential",            "自然指数 e^x" },
    { CAT_TRIG, "ln",         "ln()",             1, "natural log",                "自然对数 ln(x)" },
    { CAT_TRIG, "log10",      "log10()",          1, "base-10 log",                "常用对数 lg(x)" },
    { CAT_TRIG, "texpand",    "texpand()",        1, "expand trig/exp",            "三角与指数展开" },
    { CAT_TRIG, "tcollect",   "tcollect()",       1, "collect trig terms",         "合并同类三角项" },
    { CAT_TRIG, "trigsimplify", "trigsimplify()", 1, "simplify trig expr",         "三角表达式化简" },
    { CAT_TRIG, "trig2exp",   "trig2exp()",       1, "trig -> complex exp",        "三角转复指数" },
    { CAT_TRIG, "exp2trig",   "exp2trig()",       1, "complex exp -> trig",        "复指数转三角" },
    { CAT_TRIG, "lin",        "lin()",            1, "linearize exp/trig",         "乘积化为和差" },
    { CAT_TRIG, "halftan",    "halftan()",        1, "in terms of tan(x/2)",       "万能公式 tan(x/2)" },
    { CAT_TRIG, "lncollect",  "lncollect()",      1, "combine logarithms",         "合并对数项" },

    /* Numbers, Complex & Misc (CAT_NUM) */
    { CAT_NUM,  "approx",     "approx()",         1, "float approximation",        "转为浮点近似值" },
    { CAT_NUM,  "exact",      "exact()",          1, "float -> exact frac",        "小数化精确分数" },
    { CAT_NUM,  "ifactor",    "ifactor()",        1, "prime factorization",        "整数质因数分解" },
    { CAT_NUM,  "isprime",    "isprime()",        1, "primality test",             "素性检验" },
    { CAT_NUM,  "nextprime",  "nextprime()",      1, "next prime > n",             "大于 n 的最小素数" },
    { CAT_NUM,  "gcd",        "gcd(,)",           2, "gcd(a,b)",                   "最大公约数" },
    { CAT_NUM,  "lcm",        "lcm(,)",           2, "lcm(a,b)",                   "最小公倍数" },
    { CAT_NUM,  "iquo",       "iquo(,)",          2, "integer quotient",           "整数除法求商" },
    { CAT_NUM,  "irem",       "irem(,)",          2, "integer remainder",          "整数除法求余" },
    { CAT_NUM,  "powmod",     "powmod(,,)",       3, "powmod(a,n,m)",              "模幂运算 a^n mod m" },
    { CAT_NUM,  "comb",       "comb(,)",          2, "binomial C(n,k)",            "组合数 C(n,k)" },
    { CAT_NUM,  "perm",       "perm(,)",          2, "permutation P(n,k)",         "排列数 P(n,k)" },
    { CAT_NUM,  "factorial",  "factorial()",      1, "n!",                         "阶乘 n!" },
    { CAT_NUM,  "sqrt",       "sqrt()",           1, "square root",                "算术平方根" },
    { CAT_NUM,  "surd",       "surd(,3)",         3, "n-th real root",             "实数 n 次方根" },
    { CAT_NUM,  "abs",        "abs()",            1, "absolute value",             "绝对值或复数模" },
    { CAT_NUM,  "floor",      "floor()",          1, "floor(x)",                   "向下取整" },
    { CAT_NUM,  "ceil",       "ceil()",           1, "ceil(x)",                    "向上取整" },
    { CAT_NUM,  "round",      "round(,2)",        3, "round(x,digits)",            "四舍五入取小数位" },
    { CAT_NUM,  "re",         "re()",             1, "real part",                  "取复数实部" },
    { CAT_NUM,  "im",         "im()",             1, "imaginary part",             "取复数虚部" },
    { CAT_NUM,  "conj",       "conj()",           1, "complex conjugate",          "复共轭" },
    { CAT_NUM,  "arg",        "arg()",            1, "complex argument",           "复数辐角" },
    { CAT_NUM,  "purge",      "purge()",          1, "delete variable",            "删除变量定义" },

    /* Statistics & Lists (CAT_STAT) */
    { CAT_STAT, "mean",       "mean([])",         2, "arithmetic mean",            "算术平均值" },
    { CAT_STAT, "stddev",     "stddev([])",       2, "std deviation",              "总体标准差" },
    { CAT_STAT, "variance",   "variance([])",     2, "variance(list)",             "总体方差" },
    { CAT_STAT, "median",     "median([])",       2, "median(list)",               "中位数" },
    { CAT_STAT, "sort",       "sort([])",         2, "sort list ascending",        "列表升序排列" },
    { CAT_STAT, "seq",        "seq(,x,1,10)",     8, "seq(expr,x,a,b)",            "按通项生成序列" },
    { CAT_STAT, "size",       "size()",           1, "length of list/str",         "列表或字符串长度" },
    { CAT_STAT, "min",        "min([])",          2, "minimum of list",            "列表最小值" },
    { CAT_STAT, "max",        "max([])",          2, "maximum of list",            "列表最大值" },
    { CAT_STAT, "binomial",   "binomial(,,)",     3, "binomial(n,p,k)",            "二项分布概率" },
    { CAT_STAT, "normald",    "normald(0,1,)",    1, "normal PDF(m,s,x)",          "正态概率密度 PDF" },
    { CAT_STAT, "normal_cdf", "normal_cdf(0,1,)", 1, "normal CDF(m,s,x)",          "正态分布函数 CDF" },
    { CAT_STAT, "rand",       "rand()",           0, "uniform [0,1)",              "[0,1) 均匀随机数" },
    { CAT_STAT, "randint",    "randint(1,100)",   0, "random integer",             "闭区间随机整数" }
};

static const int kCatalogCount = (int)(sizeof(kCatalog) / sizeof(kCatalog[0]));

const char *calcCatalogCatName(uint8_t cat, bool chinese) {
    if (cat >= CAT_COUNT) cat = CAT_ALL;
    return chinese ? kCatNamesZh[cat] : kCatNames[cat];
}

int calcCatalogTotalCount(void) {
    return kCatalogCount;
}

const CalcCatalogEntry *calcCatalogGet(int index) {
    if (index < 0 || index >= kCatalogCount) return NULL;
    return &kCatalog[index];
}

static bool ciStartsWith(const char *s, const char *q) {
    while (*q != '\0') {
        if (*s == '\0') return false;
        if (tolower((unsigned char)*s) != tolower((unsigned char)*q)) return false;
        s++;
        q++;
    }
    return true;
}

static bool ciContains(const char *s, const char *q) {
    if (*q == '\0') return true;
    for (; *s != '\0'; s++) {
        if (ciStartsWith(s, q)) return true;
    }
    return false;
}

int calcCatalogFilter(uint8_t cat, const char *query, uint16_t *out_indices, int max_out) {
    if (out_indices == NULL || max_out <= 0) return 0;
    const char *q = (query != NULL) ? query : "";
    int n = 0;

    /* Pass 1: prefix matches */
    for (int i = 0; i < kCatalogCount && n < max_out; i++) {
        if (cat != CAT_ALL && kCatalog[i].cat != cat) continue;
        if (q[0] == '\0' || ciStartsWith(kCatalog[i].name, q)) {
            out_indices[n++] = (uint16_t)i;
        }
    }
    if (q[0] == '\0') return n;

    /* Pass 2: non-prefix substring matches */
    for (int i = 0; i < kCatalogCount && n < max_out; i++) {
        if (cat != CAT_ALL && kCatalog[i].cat != cat) continue;
        if (!ciStartsWith(kCatalog[i].name, q) && ciContains(kCatalog[i].name, q)) {
            out_indices[n++] = (uint16_t)i;
        }
    }
    return n;
}
