#include "CalcSysPlot.h"
#include "CalcEE.h"

#include <ctype.h>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kRadToDeg = 180.0 / kPi;

static const SysTfPreset kPresets[] = {
    { "3rd Type-1 (GM/RL)",  "经典三阶I型系统", "10/(s*(s+1)*(s+5))" },
    { "1st Low-Pass 1kHz",   "一阶1kHz低通",    "1/(1+s/(2*pi*1k))" },
    { "2nd Underdamped",     "二阶欠阻尼谐振",  "100/(s^2+4*s+100)" },
    { "3rd w/ Zero",         "带零点三阶系统",  "(s+2)/(s*(s+1)*(s+4))" },
    { "4th Complex Poles",   "四阶复极点系统",  "5*(s+1)/(s*(s+0.5)*(s^2+4*s+13))" },
    { "Non-Min Phase",       "非最小相位系统",  "(1-s)/(s+1)^2" }
};

int calcSysPresetCount(void) {
    return (int)(sizeof(kPresets) / sizeof(kPresets[0]));
}

const SysTfPreset *calcSysPresetGet(int idx) {
    if (idx < 0 || idx >= calcSysPresetCount()) return NULL;
    return &kPresets[idx];
}

/* ============================================================================
 * Complex Helpers & In-Place Polynomial Arithmetic (Zero Large Stack Frames)
 * ============================================================================ */

static inline SysCplx cAdd(SysCplx a, SysCplx b) { return { a.re + b.re, a.im + b.im }; }
static inline SysCplx cSub(SysCplx a, SysCplx b) { return { a.re - b.re, a.im - b.im }; }
static inline SysCplx cMul(SysCplx a, SysCplx b) {
    return { a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re };
}
static inline double cAbs2(SysCplx a) { return a.re * a.re + a.im * a.im; }
static inline double cAbs(SysCplx a) { return hypot(a.re, a.im); }
static inline SysCplx cDiv(SysCplx a, SysCplx b) {
    double d = cAbs2(b);
    if (d < 1e-300) return { 0.0, 0.0 };
    return { (a.re * b.re + a.im * b.im) / d, (a.im * b.re - a.re * b.im) / d };
}

static void polyZero(SysPoly &p) {
    p.deg = -1;
    for (int i = 0; i <= SYS_MAX_DEG; i++) p.c[i] = 0.0;
}

static void polyConst(SysPoly &p, double v) {
    polyZero(p);
    if (fabs(v) > 0.0) {
        p.deg = 0;
        p.c[0] = v;
    }
}

static void polyTrim(SysPoly &p) {
    double max_c = 0.0;
    for (int i = 0; i <= p.deg && i <= SYS_MAX_DEG; i++) {
        double a = fabs(p.c[i]);
        if (a > max_c) max_c = a;
    }
    if (max_c <= 0.0 || !isfinite(max_c)) {
        polyZero(p);
        return;
    }
    double eps = max_c * 1e-13;
    while (p.deg >= 0 && fabs(p.c[p.deg]) <= eps) {
        p.c[p.deg] = 0.0;
        p.deg--;
    }
}

static void polyAddOut(const SysPoly &a, const SysPoly &b, SysPoly &out) {
    polyZero(out);
    int d = (a.deg > b.deg) ? a.deg : b.deg;
    if (d < 0) return;
    out.deg = d;
    for (int i = 0; i <= d; i++) {
        double va = (i <= a.deg) ? a.c[i] : 0.0;
        double vb = (i <= b.deg) ? b.c[i] : 0.0;
        out.c[i] = va + vb;
    }
    polyTrim(out);
}

static void polySubOut(const SysPoly &a, const SysPoly &b, SysPoly &out) {
    polyZero(out);
    int d = (a.deg > b.deg) ? a.deg : b.deg;
    if (d < 0) return;
    out.deg = d;
    for (int i = 0; i <= d; i++) {
        double va = (i <= a.deg) ? a.c[i] : 0.0;
        double vb = (i <= b.deg) ? b.c[i] : 0.0;
        out.c[i] = va - vb;
    }
    polyTrim(out);
}

static bool polyMulOut(const SysPoly &a, const SysPoly &b, SysPoly &out) {
    polyZero(out);
    if (a.deg < 0 || b.deg < 0) return true;
    if (a.deg + b.deg > SYS_MAX_DEG) return false;
    out.deg = a.deg + b.deg;
    for (int i = 0; i <= a.deg; i++) {
        for (int j = 0; j <= b.deg; j++) {
            out.c[i + j] += a.c[i] * b.c[j];
        }
    }
    polyTrim(out);
    return true;
}

static SysCplx polyEval(const SysPoly &p, SysCplx z) {
    if (p.deg < 0) return { 0.0, 0.0 };
    SysCplx acc = { p.c[p.deg], 0.0 };
    for (int i = p.deg - 1; i >= 0; i--) {
        acc = cMul(acc, z);
        acc.re += p.c[i];
    }
    return acc;
}

static void polyEvalAndDeriv(const SysPoly &p, SysCplx z, SysCplx &val, SysCplx &dval) {
    if (p.deg < 0) {
        val = { 0.0, 0.0 };
        dval = { 0.0, 0.0 };
        return;
    }
    val = { p.c[p.deg], 0.0 };
    dval = { 0.0, 0.0 };
    for (int i = p.deg - 1; i >= 0; i--) {
        dval = cAdd(cMul(dval, z), val);
        val = cMul(val, z);
        val.re += p.c[i];
    }
}

/* ============================================================================
 * Heap-Arena Recursive-Descent Rational Transfer Function Parser (<120B stack!)
 * ============================================================================ */

static bool isIdentCh(char c) { return isalnum((unsigned char)c) || c == '_'; }

bool calcSysExprUsesS(const char *expr) {
    if (expr == NULL) return false;
    bool has_s = false;
    bool has_x = false;
    size_t len = strlen(expr);
    for (size_t i = 0; i < len; i++) {
        char c = expr[i];
        if ((c == 's' || c == 'x') &&
            (i == 0 || !isIdentCh(expr[i - 1])) &&
            (i + 1 >= len || !isIdentCh(expr[i + 1]))) {
            if (c == 's') has_s = true;
            else has_x = true;
        }
    }
    return has_s && !has_x;
}

struct RatVal {
    SysPoly num;
    SysPoly den;
};

struct TfParser {
    static const int MAX_POOL = 24;
    static const int MAX_DEPTH = 12;

    char pre[256];
    size_t pos;
    int depth;
    char var_ch;
    char err[64];
    bool ok;
    bool zh;

    RatVal pool[MAX_POOL];
    int pool_top;
    SysPoly tmp_a;
    SysPoly tmp_b;
    SysPoly tmp_c;

    void fail(const char *en, const char *zh_msg) {
        if (ok) {
            ok = false;
            snprintf(err, sizeof(err), "%s", zh ? zh_msg : en);
        }
    }

    void skipWs() {
        while (pre[pos] == ' ' || pre[pos] == '\t') pos++;
    }

    int pushSlot() {
        if (pool_top >= MAX_POOL) {
            fail("Expr too complex", "表达式过于复杂");
            return 0;
        }
        int idx = pool_top++;
        polyConst(pool[idx].num, 0.0);
        polyConst(pool[idx].den, 1.0);
        return idx;
    }

    bool ratIsConst(int idx, double &val_out) const {
        const RatVal &r = pool[idx];
        if (r.den.deg != 0 || fabs(r.den.c[0]) < 1e-300) return false;
        if (r.num.deg > 0) return false;
        val_out = (r.num.deg == 0) ? (r.num.c[0] / r.den.c[0]) : 0.0;
        return isfinite(val_out);
    }

    void ratNormalize(int idx) {
        RatVal &r = pool[idx];
        polyTrim(r.num);
        polyTrim(r.den);
        if (r.den.deg < 0) {
            fail("Zero denominator", "分母为零");
            return;
        }
        while (r.num.deg >= 1 && r.den.deg >= 1 &&
               fabs(r.num.c[0]) < 1e-13 && fabs(r.den.c[0]) < 1e-13) {
            for (int i = 0; i < r.num.deg; i++) r.num.c[i] = r.num.c[i + 1];
            r.num.c[r.num.deg--] = 0.0;
            for (int i = 0; i < r.den.deg; i++) r.den.c[i] = r.den.c[i + 1];
            r.den.c[r.den.deg--] = 0.0;
        }
        double scale = r.den.c[r.den.deg];
        if (fabs(scale) > 1e-300) {
            for (int i = 0; i <= r.num.deg; i++) r.num.c[i] /= scale;
            for (int i = 0; i <= r.den.deg; i++) r.den.c[i] /= scale;
        }
    }

    int parseExpr() {
        if (++depth > MAX_DEPTH) { fail("Nesting too deep", "嵌套过深"); depth--; return 0; }
        int lhs = parseTerm();
        while (ok) {
            skipWs();
            char op = pre[pos];
            if (op != '+' && op != '-') break;
            pos++;
            int rhs = parseTerm();
            if (!ok) break;
            if (!polyMulOut(pool[lhs].num, pool[rhs].den, tmp_a) ||
                !polyMulOut(pool[rhs].num, pool[lhs].den, tmp_b) ||
                !polyMulOut(pool[lhs].den, pool[rhs].den, tmp_c)) {
                fail("Order > 8", "阶次超过 8");
                break;
            }
            if (op == '+') polyAddOut(tmp_a, tmp_b, pool[lhs].num);
            else polySubOut(tmp_a, tmp_b, pool[lhs].num);
            pool[lhs].den = tmp_c;
            pool_top = rhs; /* release rhs slot */
            ratNormalize(lhs);
        }
        depth--;
        return lhs;
    }

    bool startsImplicitFactor() {
        skipWs();
        char c = pre[pos];
        return c == '(' || isalpha((unsigned char)c);
    }

    int parseTerm() {
        int lhs = parseUnary();
        while (ok) {
            skipWs();
            char op = pre[pos];
            bool is_mul = (op == '*');
            bool is_div = (op == '/');
            if (is_mul || is_div) {
                pos++;
            } else if (startsImplicitFactor()) {
                is_mul = true;
            } else {
                break;
            }
            int rhs = parseUnary();
            if (!ok) break;
            if (is_mul) {
                if (!polyMulOut(pool[lhs].num, pool[rhs].num, tmp_a) ||
                    !polyMulOut(pool[lhs].den, pool[rhs].den, tmp_b)) {
                    fail("Order > 8", "阶次超过 8");
                    break;
                }
            } else {
                if (!polyMulOut(pool[lhs].num, pool[rhs].den, tmp_a) ||
                    !polyMulOut(pool[lhs].den, pool[rhs].num, tmp_b)) {
                    fail("Order > 8", "阶次超过 8");
                    break;
                }
            }
            pool[lhs].num = tmp_a;
            pool[lhs].den = tmp_b;
            pool_top = rhs;
            ratNormalize(lhs);
        }
        return lhs;
    }

    int parseUnary() {
        skipWs();
        if (pre[pos] == '+') {
            pos++;
            return parseUnary();
        }
        if (pre[pos] == '-') {
            pos++;
            int v = parseUnary();
            if (ok) {
                for (int i = 0; i <= pool[v].num.deg; i++) {
                    pool[v].num.c[i] = -pool[v].num.c[i];
                }
            }
            return v;
        }
        return parsePower();
    }

    int parsePower() {
        int base = parsePrimary();
        if (!ok) return base;
        skipWs();
        if (pre[pos] == '^') {
            pos++;
            int exp_idx = parseUnary();
            if (!ok) return base;
            double e = 0.0;
            if (!ratIsConst(exp_idx, e)) {
                fail("Exponent must be const", "指数须为常数");
                return base;
            }
            pool_top = exp_idx;

            double bconst = 0.0;
            if (ratIsConst(base, bconst)) {
                double res = pow(bconst, e);
                if (!isfinite(res)) { fail("Math error", "数学错误"); return base; }
                polyConst(pool[base].num, res);
                polyConst(pool[base].den, 1.0);
                return base;
            }
            int ei = (int)llround(e);
            if (fabs(e - (double)ei) > 1e-9 || abs(ei) > SYS_MAX_DEG) {
                fail("Poly power must be int", "多项式幂须为整数");
                return base;
            }
            if (ei < 0) {
                tmp_a = pool[base].num;
                pool[base].num = pool[base].den;
                pool[base].den = tmp_a;
                ei = -ei;
            }
            int acc = pushSlot();
            if (!ok) return base;
            polyConst(pool[acc].num, 1.0);
            polyConst(pool[acc].den, 1.0);
            for (int k = 0; k < ei; k++) {
                if (!polyMulOut(pool[acc].num, pool[base].num, tmp_a) ||
                    !polyMulOut(pool[acc].den, pool[base].den, tmp_b)) {
                    fail("Order > 8", "阶次超过 8");
                    return base;
                }
                pool[acc].num = tmp_a;
                pool[acc].den = tmp_b;
            }
            pool[base] = pool[acc];
            pool_top = acc;
            ratNormalize(base);
        }
        return base;
    }

    int parsePrimary() {
        skipWs();
        if (pre[pos] == '(') {
            pos++;
            int r = parseExpr();
            skipWs();
            if (pre[pos] == ')') pos++;
            else fail("Missing ')'", "缺少右括号 )");
            return r;
        }

        int idx = pushSlot();
        if (!ok) return idx;

        if (isdigit((unsigned char)pre[pos]) || pre[pos] == '.') {
            char *end = NULL;
            double v = strtod(pre + pos, &end);
            if (end == pre + pos || !isfinite(v)) {
                fail("Bad number", "数字格式错误");
                return idx;
            }
            pos = (size_t)(end - pre);
            polyConst(pool[idx].num, v);
            polyConst(pool[idx].den, 1.0);
            return idx;
        }

        if (isalpha((unsigned char)pre[pos]) || pre[pos] == '_') {
            size_t start = pos;
            while (isIdentCh(pre[pos])) pos++;
            size_t len = pos - start;
            char ident[16];
            if (len >= sizeof(ident)) { fail("Name too long", "名称过长"); return idx; }
            memcpy(ident, pre + start, len);
            ident[len] = '\0';

            if (len == 1 && ident[0] == var_ch) {
                polyZero(pool[idx].num);
                pool[idx].num.deg = 1;
                pool[idx].num.c[1] = 1.0;
                polyConst(pool[idx].den, 1.0);
                return idx;
            }
            if (strcmp(ident, "pi") == 0) {
                polyConst(pool[idx].num, kPi);
                return idx;
            }
            if (strcmp(ident, "e") == 0) {
                polyConst(pool[idx].num, 2.71828182845904523536);
                return idx;
            }

            skipWs();
            if (pre[pos] == '(') {
                pos++;
                int arg = parseExpr();
                skipWs();
                if (pre[pos] == ')') pos++;
                else { fail("Missing ')'", "缺少右括号 )"); return idx; }
                double v = 0.0;
                if (!ok || !ratIsConst(arg, v)) {
                    fail("Need rational in s", "须为 s 的有理式");
                    return idx;
                }
                pool_top = arg;
                double fv = NAN;
                if (strcmp(ident, "sqrt") == 0) fv = sqrt(v);
                else if (strcmp(ident, "exp") == 0) fv = exp(v);
                else if (strcmp(ident, "ln") == 0) fv = log(v);
                else if (strcmp(ident, "log10") == 0) fv = log10(v);
                else if (strcmp(ident, "sin") == 0) fv = sin(v);
                else if (strcmp(ident, "cos") == 0) fv = cos(v);
                else if (strcmp(ident, "tan") == 0) fv = tan(v);
                else if (strcmp(ident, "abs") == 0) fv = fabs(v);
                if (!isfinite(fv)) {
                    fail("Unsupported func", "不支持的函数");
                    return idx;
                }
                polyConst(pool[idx].num, fv);
                return idx;
            }

            fail("Use variable s", "请使用变量 s");
            return idx;
        }

        fail("Syntax error", "语法错误");
        return idx;
    }
};

bool calcSysParseTf(const char *expr, SysTf *out, char *err_out, size_t err_cap, bool chinese) {
    if (out != NULL) {
        polyZero(out->num);
        polyZero(out->den);
        out->valid = false;
    }
    if (err_out != NULL && err_cap > 0U) err_out[0] = '\0';
    if (expr == NULL || out == NULL) return false;

    TfParser *p = new (std::nothrow) TfParser();
    if (p == NULL) {
        if (err_out != NULL) snprintf(err_out, err_cap, "%s", chinese ? "内存不足" : "Out of memory");
        return false;
    }
    p->pos = 0;
    p->depth = 0;
    p->pool_top = 0;
    p->err[0] = '\0';
    p->ok = true;
    p->zh = chinese;

    if (!calcEePreprocessInput(expr, p->pre, sizeof(p->pre))) {
        if (err_out != NULL) snprintf(err_out, err_cap, "%s", chinese ? "G(s) 为空" : "Empty G(s)");
        delete p;
        return false;
    }

    p->var_ch = 's';
    bool has_s = false, has_x = false;
    size_t plen = strlen(p->pre);
    for (size_t i = 0; i < plen; i++) {
        if ((p->pre[i] == 's' || p->pre[i] == 'x') &&
            (i == 0 || !isIdentCh(p->pre[i - 1])) &&
            (i + 1 >= plen || !isIdentCh(p->pre[i + 1]))) {
            if (p->pre[i] == 's') has_s = true;
            else has_x = true;
        }
    }
    if (!has_s && has_x) p->var_ch = 'x';

    int res_idx = p->parseExpr();
    p->skipWs();
    if (p->ok && p->pre[p->pos] != '\0') p->fail("Unexpected token", "意外符号");
    if (p->ok) p->ratNormalize(res_idx);

    bool success = p->ok && p->pool[res_idx].den.deg >= 0;
    if (success) {
        out->num = p->pool[res_idx].num;
        out->den = p->pool[res_idx].den;
        out->valid = true;
    } else if (err_out != NULL) {
        snprintf(err_out, err_cap, "%s", p->err[0] ? p->err : (chinese ? "无效的 G(s)" : "Invalid G(s)"));
    }

    delete p;
    return success;
}

bool calcSysEvalTf(const SysTf &tf, SysCplx s, SysCplx *out) {
    if (!tf.valid || out == NULL) return false;
    SysCplx n = polyEval(tf.num, s);
    SysCplx d = polyEval(tf.den, s);
    if (cAbs2(d) < 1e-260) return false;
    *out = cDiv(n, d);
    return isfinite(out->re) && isfinite(out->im);
}

/* ============================================================================
 * Aberth-Ehrlich Polynomial Root Finder (Cubic Convergence, Compact Stack)
 * ============================================================================ */

int calcSysPolyRoots(const SysPoly &p_in, SysCplx *roots, const SysCplx *warm_start) {
    if (roots == NULL) return 0;
    SysPoly p = p_in;
    polyTrim(p);
    int n = p.deg;
    if (n <= 0) return 0;

    int n_zero = 0;
    while (n > 0 && fabs(p.c[0]) <= 1e-14 * fabs(p.c[n])) {
        roots[n_zero++] = { 0.0, 0.0 };
        for (int i = 0; i < n; i++) p.c[i] = p.c[i + 1];
        p.c[n--] = 0.0;
        p.deg = n;
    }
    if (n == 0) return n_zero;

    double lead = p.c[n];
    for (int i = 0; i <= n; i++) p.c[i] /= lead;

    SysCplx *r = roots + n_zero;
    if (n == 1) {
        r[0] = { -p.c[0], 0.0 };
        return n_zero + 1;
    }
    if (n == 2) {
        double b = p.c[1];
        double c = p.c[0];
        double disc = b * b - 4.0 * c;
        if (disc >= 0.0) {
            double sq = sqrt(disc);
            r[0] = { 0.5 * (-b + sq), 0.0 };
            r[1] = { 0.5 * (-b - sq), 0.0 };
        } else {
            double sq = sqrt(-disc);
            r[0] = { -0.5 * b,  0.5 * sq };
            r[1] = { -0.5 * b, -0.5 * sq };
        }
        return n_zero + 2;
    }

    double max_coeff = 0.0;
    for (int i = 0; i < n; i++) {
        double a = fabs(p.c[i]);
        if (a > max_coeff) max_coeff = a;
    }
    double radius = 1.0 + max_coeff;
    if (radius > 1e6) radius = pow(fabs(p.c[0]) + 1.0, 1.0 / (double)n) + 1.0;

    bool used_warm = false;
    if (warm_start != NULL && n_zero == 0) {
        used_warm = true;
        for (int i = 0; i < n; i++) {
            if (!isfinite(warm_start[i].re) || !isfinite(warm_start[i].im)) {
                used_warm = false;
                break;
            }
            r[i] = warm_start[i];
        }
        if (used_warm) {
            for (int i = 0; i < n; i++) {
                r[i].re += 1e-6 * cos(1.7 * (double)i + 0.3);
                r[i].im += 1e-6 * sin(1.7 * (double)i + 0.3);
            }
        }
    }
    if (!used_warm) {
        double center = -p.c[n - 1] / (double)n;
        for (int i = 0; i < n; i++) {
            double ang = (2.0 * kPi * (double)i) / (double)n + 0.137;
            r[i] = { center + radius * cos(ang), radius * sin(ang) };
        }
    }

    for (int iter = 0; iter < 60; iter++) {
        double max_step = 0.0;
        for (int i = 0; i < n; i++) {
            SysCplx pv, dpv;
            polyEvalAndDeriv(p, r[i], pv, dpv);
            if (cAbs(pv) <= 1e-14 * (1.0 + radius)) continue;
            if (cAbs2(dpv) < 1e-260) {
                r[i].re += 1e-4 * cos((double)(iter + i));
                r[i].im += 1e-4 * sin((double)(iter + i));
                continue;
            }
            SysCplx newton = cDiv(pv, dpv);
            SysCplx sum = { 0.0, 0.0 };
            for (int j = 0; j < n; j++) {
                if (j == i) continue;
                SysCplx diff = cSub(r[i], r[j]);
                if (cAbs2(diff) > 1e-260) {
                    sum = cAdd(sum, cDiv({ 1.0, 0.0 }, diff));
                }
            }
            SysCplx denom = cSub({ 1.0, 0.0 }, cMul(newton, sum));
            SysCplx w = (cAbs2(denom) > 1e-260) ? cDiv(newton, denom) : newton;
            r[i] = cSub(r[i], w);
            double step = cAbs(w) / (1.0 + cAbs(r[i]));
            if (step > max_step) max_step = step;
        }
        if (max_step < 1e-11) break;
    }

    for (int i = 0; i < n; i++) {
        if (fabs(r[i].im) < 1e-7 * (1.0 + fabs(r[i].re))) r[i].im = 0.0;
    }
    return n_zero + n;
}

/* ============================================================================
 * True Log-Frequency Bode Engine + Exact PM / GM Stability Margins
 * ============================================================================ */

static void autoBodeRange(const SysTf &tf, double &lmin, double &lmax) {
    SysCplx roots[SYS_MAX_DEG];
    double w_lo = 1e30, w_hi = 0.0;
    auto scan = [&](const SysPoly &poly) {
        int n = calcSysPolyRoots(poly, roots);
        for (int i = 0; i < n; i++) {
            double mag = cAbs(roots[i]);
            if (mag > 1e-9 && isfinite(mag)) {
                if (mag < w_lo) w_lo = mag;
                if (mag > w_hi) w_hi = mag;
            }
        }
    };
    scan(tf.den);
    scan(tf.num);

    if (w_hi <= 0.0 || w_lo > w_hi) {
        lmin = -1.0;
        lmax = 3.0;
        return;
    }
    lmin = floor(log10(w_lo)) - 1.5;
    lmax = ceil(log10(w_hi)) + 1.5;
    if (lmax - lmin < 3.0) {
        double mid = 0.5 * (lmin + lmax);
        lmin = mid - 1.5;
        lmax = mid + 1.5;
    }
    if (lmax - lmin > 8.0) {
        double mid = 0.5 * (lmin + lmax);
        lmin = mid - 4.0;
        lmax = mid + 4.0;
    }
}

static double lowFreqPhaseAnchor(const SysTf &tf, double w_min) {
    int z0 = 0, p0 = 0;
    while (z0 <= tf.num.deg && fabs(tf.num.c[z0]) < 1e-14) z0++;
    while (p0 <= tf.den.deg && fabs(tf.den.c[p0]) < 1e-14) p0++;

    double dc_ratio = 1.0;
    if (z0 <= tf.num.deg && p0 <= tf.den.deg) {
        dc_ratio = tf.num.c[z0] / tf.den.c[p0];
    }
    double base_deg = 90.0 * (double)(z0 - p0) + ((dc_ratio < 0.0) ? -180.0 : 0.0);
    SysCplx g;
    if (!calcSysEvalTf(tf, { 0.0, w_min }, &g)) return base_deg;
    double raw = atan2(g.im, g.re) * kRadToDeg;
    double shift = round((base_deg - raw) / 360.0) * 360.0;
    return raw + shift;
}

static double evalMagDbAt(const SysTf &tf, double w) {
    SysCplx g;
    if (!calcSysEvalTf(tf, { 0.0, w }, &g)) return -200.0;
    double m = cAbs(g);
    return (m > 1e-20) ? (20.0 * log10(m)) : -400.0;
}

void calcSysComputeBode(const SysTf &tf, double log_w_min, double log_w_max, SysBodeData *out) {
    if (out == NULL || !tf.valid) return;
    memset(out, 0, sizeof(*out));

    if (!(log_w_max > log_w_min)) {
        autoBodeRange(tf, log_w_min, log_w_max);
    }
    out->log_w_min = log_w_min;
    out->log_w_max = log_w_max;

    double w0 = pow(10.0, log_w_min);
    double prev_ph = lowFreqPhaseAnchor(tf, w0);

    float m_lo = 1e9f, m_hi = -1e9f;
    float p_lo = 1e9f, p_hi = -1e9f;

    for (int i = 0; i < SYS_BODE_N; i++) {
        double frac = (double)i / (double)(SYS_BODE_N - 1);
        double w = pow(10.0, log_w_min + frac * (log_w_max - log_w_min));
        SysCplx g;
        double mdb = -120.0;
        double ph = prev_ph;
        if (calcSysEvalTf(tf, { 0.0, w }, &g)) {
            double mag = cAbs(g);
            mdb = (mag > 1e-12) ? (20.0 * log10(mag)) : -240.0;
            if (mdb < -120.0) mdb = -120.0;
            if (mdb > 120.0) mdb = 120.0;
            if (mag > 1e-15) {
                double raw = atan2(g.im, g.re) * kRadToDeg;
                double d = raw - prev_ph;
                while (d > 180.0) { raw -= 360.0; d -= 360.0; }
                while (d < -180.0) { raw += 360.0; d += 360.0; }
                ph = raw;
            }
        }
        prev_ph = ph;
        out->mag_db[i] = (float)mdb;
        out->phase_deg[i] = (float)ph;
        if ((float)mdb < m_lo) m_lo = (float)mdb;
        if ((float)mdb > m_hi) m_hi = (float)mdb;
        if ((float)ph < p_lo) p_lo = (float)ph;
        if ((float)ph > p_hi) p_hi = (float)ph;
    }

    if (m_hi - m_lo < 20.0f) {
        float mid = 0.5f * (m_lo + m_hi);
        m_lo = mid - 15.0f;
        m_hi = mid + 15.0f;
    } else {
        float pad = 0.1f * (m_hi - m_lo);
        m_lo -= pad;
        m_hi += pad;
    }
    if (p_hi - p_lo < 45.0f) {
        float mid = 0.5f * (p_lo + p_hi);
        p_lo = mid - 30.0f;
        p_hi = mid + 30.0f;
    } else {
        float pad = 0.1f * (p_hi - p_lo);
        p_lo -= pad;
        p_hi += pad;
    }
    out->mag_min_db = m_lo;
    out->mag_max_db = m_hi;
    out->ph_min_deg = p_lo;
    out->ph_max_deg = p_hi;

    for (int i = 1; i < SYS_BODE_N; i++) {
        double m0 = out->mag_db[i - 1];
        double m1 = out->mag_db[i];
        if ((m0 >= 0.0 && m1 <= 0.0) || (m0 <= 0.0 && m1 >= 0.0)) {
            double lw0 = log_w_min + ((double)(i - 1) / (double)(SYS_BODE_N - 1)) * (log_w_max - log_w_min);
            double lw1 = log_w_min + ((double)i / (double)(SYS_BODE_N - 1)) * (log_w_max - log_w_min);
            double lo = lw0, hi = lw1;
            double flo = evalMagDbAt(tf, pow(10.0, lo));
            for (int it = 0; it < 16; it++) {
                double mid = 0.5 * (lo + hi);
                double fmid = evalMagDbAt(tf, pow(10.0, mid));
                if ((flo >= 0.0 && fmid >= 0.0) || (flo <= 0.0 && fmid <= 0.0)) {
                    lo = mid;
                    flo = fmid;
                } else {
                    hi = mid;
                }
            }
            double lwg = 0.5 * (lo + hi);
            double wgc = pow(10.0, lwg);
            SysCplx g;
            if (calcSysEvalTf(tf, { 0.0, wgc }, &g)) {
                double raw = atan2(g.im, g.re) * kRadToDeg;
                double interp_ph = out->phase_deg[i - 1] +
                                   ((lwg - lw0) / (lw1 - lw0 + 1e-15)) * (out->phase_deg[i] - out->phase_deg[i - 1]);
                double shift = round((interp_ph - raw) / 360.0) * 360.0;
                double ph_exact = raw + shift;
                out->has_pm = true;
                out->w_gc = wgc;
                out->pm_deg = 180.0 + ph_exact;
                break;
            }
        }
    }

    for (int i = 1; i < SYS_BODE_N; i++) {
        double p0 = out->phase_deg[i - 1] + 180.0;
        double p1 = out->phase_deg[i] + 180.0;
        if ((p0 >= 0.0 && p1 <= 0.0) || (p0 <= 0.0 && p1 >= 0.0)) {
            double lw0 = log_w_min + ((double)(i - 1) / (double)(SYS_BODE_N - 1)) * (log_w_max - log_w_min);
            double lw1 = log_w_min + ((double)i / (double)(SYS_BODE_N - 1)) * (log_w_max - log_w_min);
            double frac = (fabs(p1 - p0) > 1e-9) ? (-p0 / (p1 - p0)) : 0.5;
            double lo = lw0, hi = lw1;
            SysCplx glo;
            if (calcSysEvalTf(tf, { 0.0, pow(10.0, lo) }, &glo)) {
                double ilo = glo.im;
                for (int it = 0; it < 16; it++) {
                    double mid = 0.5 * (lo + hi);
                    SysCplx gm;
                    if (!calcSysEvalTf(tf, { 0.0, pow(10.0, mid) }, &gm)) break;
                    if ((ilo >= 0.0 && gm.im >= 0.0) || (ilo <= 0.0 && gm.im <= 0.0)) {
                        lo = mid;
                        ilo = gm.im;
                    } else {
                        hi = mid;
                    }
                }
                double wpc = pow(10.0, 0.5 * (lo + hi));
                SysCplx gpc;
                if (calcSysEvalTf(tf, { 0.0, wpc }, &gpc) && gpc.re < 0.0) {
                    out->has_gm = true;
                    out->w_pc = wpc;
                    out->gm_db = -20.0 * log10(cAbs(gpc));
                    break;
                }
            }
            double wpc = pow(10.0, lw0 + frac * (lw1 - lw0));
            out->has_gm = true;
            out->w_pc = wpc;
            out->gm_db = -evalMagDbAt(tf, wpc);
            break;
        }
    }
}

/* ============================================================================
 * Root Locus Engine (Heap Scratch -> Minimal Stack Frame)
 * ============================================================================ */

static void matchBranches(const SysCplx *prev, const SysCplx *curr, int n, SysCplx *ordered) {
    bool used[SYS_MAX_DEG] = {};
    for (int i = 0; i < n; i++) {
        int best = -1;
        double best_d = 1e300;
        for (int j = 0; j < n; j++) {
            if (used[j]) continue;
            double d = cAbs2(cSub(prev[i], curr[j]));
            if (d < best_d) {
                best_d = d;
                best = j;
            }
        }
        if (best >= 0) {
            used[best] = true;
            ordered[i] = curr[best];
        } else {
            ordered[i] = prev[i];
        }
    }
}

struct RlocusWork {
    SysCplx prev[SYS_MAX_DEG];
    SysCplx raw[SYS_MAX_DEG];
    SysCplx ordered[SYS_MAX_DEG];
    SysCplx tmp[SYS_MAX_DEG];
    SysPoly char_p;
    SysPoly cp;
};

void calcSysComputeRlocus(const SysTf &tf, double pixel_aspect, SysRlocusData *out) {
    if (out == NULL || !tf.valid) return;
    memset(out, 0, sizeof(*out));

    out->n_poles = calcSysPolyRoots(tf.den, out->poles);
    out->n_zeros = calcSysPolyRoots(tf.num, out->zeros);
    int nb = (tf.den.deg > tf.num.deg) ? tf.den.deg : tf.num.deg;
    if (nb < 0) nb = 0;
    if (nb > SYS_MAX_DEG) nb = SYS_MAX_DEG;
    out->n_branches = nb;

    double scale = 1.0;
    for (int i = 0; i < out->n_poles; i++) {
        double m = cAbs(out->poles[i]);
        if (m > scale) scale = m;
    }
    for (int i = 0; i < out->n_zeros; i++) {
        double m = cAbs(out->zeros[i]);
        if (m > scale) scale = m;
    }

    double n_mag = (tf.num.deg >= 0) ? fabs(tf.num.c[tf.num.deg]) * pow(scale, (double)tf.num.deg) : 1.0;
    double d_mag = (tf.den.deg >= 0) ? fabs(tf.den.c[tf.den.deg]) * pow(scale, (double)tf.den.deg) : 1.0;
    double k0 = (n_mag > 1e-30) ? (d_mag / n_mag) : 1.0;
    if (!isfinite(k0) || k0 <= 0.0) k0 = 1.0;

    out->k_vals[0] = 0.0;
    double lk_min = log10(k0) - 3.0;
    double lk_max = log10(k0) + 4.0;
    for (int s = 1; s < SYS_RL_STEPS; s++) {
        double frac = (double)(s - 1) / (double)(SYS_RL_STEPS - 2);
        out->k_vals[s] = pow(10.0, lk_min + frac * (lk_max - lk_min));
    }

    RlocusWork *wk = new (std::nothrow) RlocusWork();
    if (wk != NULL) {
        for (int b = 0; b < nb; b++) {
            wk->prev[b] = (b < out->n_poles) ? out->poles[b] : SysCplx{ 0.0, 0.0 };
            out->re[0][b] = (float)wk->prev[b].re;
            out->im[0][b] = (float)wk->prev[b].im;
        }

        for (int step = 1; step < SYS_RL_STEPS; step++) {
            double K = out->k_vals[step];
            wk->char_p = tf.den;
            if (tf.num.deg > wk->char_p.deg) wk->char_p.deg = tf.num.deg;
            for (int i = 0; i <= tf.num.deg; i++) {
                wk->char_p.c[i] += K * tf.num.c[i];
            }
            polyTrim(wk->char_p);

            int nr = calcSysPolyRoots(wk->char_p, wk->raw, (wk->char_p.deg == nb) ? wk->prev : NULL);
            if (nr == nb) {
                matchBranches(wk->prev, wk->raw, nb, wk->ordered);
            } else {
                for (int b = 0; b < nb; b++) {
                    wk->ordered[b] = (b < nr) ? wk->raw[b] : wk->prev[b];
                }
            }

            for (int b = 0; b < nb; b++) {
                if (!out->has_kcrit && step >= 2 &&
                    wk->prev[b].re < -1e-6 && wk->ordered[b].re > 1e-6 &&
                    fabs(wk->ordered[b].im) > 1e-4) {
                    double lo = out->k_vals[step - 1];
                    double hi = K;
                    SysCplx r_track = wk->prev[b];
                    for (int it = 0; it < 18; it++) {
                        double mid = 0.5 * (lo + hi);
                        wk->cp = tf.den;
                        if (tf.num.deg > wk->cp.deg) wk->cp.deg = tf.num.deg;
                        for (int i = 0; i <= tf.num.deg; i++) wk->cp.c[i] += mid * tf.num.c[i];
                        polyTrim(wk->cp);
                        int tr = calcSysPolyRoots(wk->cp, wk->tmp);
                        double best_d = 1e300;
                        SysCplx best_r = r_track;
                        for (int j = 0; j < tr; j++) {
                            double d = cAbs2(cSub(wk->tmp[j], r_track));
                            if (d < best_d) { best_d = d; best_r = wk->tmp[j]; }
                        }
                        if (best_r.re <= 0.0) {
                            lo = mid;
                            r_track = best_r;
                        } else {
                            hi = mid;
                        }
                    }
                    out->has_kcrit = true;
                    out->k_crit = 0.5 * (lo + hi);
                    out->w_crit = fabs(r_track.im);
                }
                wk->prev[b] = wk->ordered[b];
                out->re[step][b] = (float)wk->ordered[b].re;
                out->im[step][b] = (float)wk->ordered[b].im;
            }
        }
        delete wk;
    }

    double xmin = -1.0, xmax = 1.0, ymax = 1.0;
    auto includePt = [&](double rx, double ry) {
        if (!isfinite(rx) || !isfinite(ry)) return;
        if (rx < xmin) xmin = rx;
        if (rx > xmax) xmax = rx;
        if (fabs(ry) > ymax) ymax = fabs(ry);
    };
    for (int i = 0; i < out->n_poles; i++) includePt(out->poles[i].re, out->poles[i].im);
    for (int i = 0; i < out->n_zeros; i++) includePt(out->zeros[i].re, out->zeros[i].im);
    if (out->has_kcrit) includePt(0.0, out->w_crit);

    double pad_x = 0.35 * (xmax - xmin);
    if (pad_x < 0.8) pad_x = 0.8;
    xmin -= pad_x;
    xmax += 0.45 * pad_x;
    if (xmax < 0.5) xmax = 0.5 + 0.25 * (xmax - xmin);
    ymax = ymax * 1.35 + 0.5;

    if (pixel_aspect <= 0.05) pixel_aspect = 98.0 / 256.0;
    double span_x = xmax - xmin;
    double span_y = 2.0 * ymax;
    if (span_y / span_x < pixel_aspect) {
        span_y = span_x * pixel_aspect;
    } else {
        double need_x = span_y / pixel_aspect;
        double mid_x = 0.5 * (xmin + xmax);
        xmin = mid_x - 0.5 * need_x;
        xmax = mid_x + 0.5 * need_x;
    }
    out->x_min = xmin;
    out->x_max = xmax;
    out->y_min = -0.5 * span_y;
    out->y_max =  0.5 * span_y;
}

/* ============================================================================
 * Nyquist Contour Engine (1:1 Framing Including (-1, 0) Critical Point)
 * ============================================================================ */

void calcSysComputeNyquist(const SysTf &tf, double pixel_aspect, SysNyquistData *out) {
    if (out == NULL || !tf.valid) return;
    memset(out, 0, sizeof(*out));

    double lmin = -1.0, lmax = 3.0;
    autoBodeRange(tf, lmin, lmax);
    lmin -= 0.5;
    lmax += 0.5;

    double xmin = -1.5, xmax = 1.5, ymax = 1.5;

    for (int i = 0; i < SYS_NYQ_N; i++) {
        double frac = (double)i / (double)(SYS_NYQ_N - 1);
        double w = pow(10.0, lmin + frac * (lmax - lmin));
        out->w_vals[i] = w;
        SysCplx g;
        if (calcSysEvalTf(tf, { 0.0, w }, &g)) {
            out->re[i] = (float)g.re;
            out->im[i] = (float)g.im;
            out->finite[i] = true;
            double r = cAbs(g);
            if (r <= 5.0) {
                if (g.re < xmin) xmin = g.re;
                if (g.re > xmax) xmax = g.re;
                if (fabs(g.im) > ymax) ymax = fabs(g.im);
            }
        }
    }

    double pad = 0.25 * (xmax - xmin);
    if (pad < 0.3) pad = 0.3;
    xmin -= pad;
    xmax += pad;
    ymax += pad;

    if (pixel_aspect <= 0.05) pixel_aspect = 98.0 / 256.0;
    double span_x = xmax - xmin;
    double span_y = 2.0 * ymax;
    if (span_y / span_x < pixel_aspect) {
        span_y = span_x * pixel_aspect;
    } else {
        double need_x = span_y / pixel_aspect;
        double mid_x = 0.5 * (xmin + xmax);
        xmin = mid_x - 0.5 * need_x;
        xmax = mid_x + 0.5 * need_x;
    }
    out->x_min = xmin;
    out->x_max = xmax;
    out->y_min = -0.5 * span_y;
    out->y_max =  0.5 * span_y;
}
