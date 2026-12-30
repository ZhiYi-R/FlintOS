/**
 * @file Core/apps/solver/SolverState.cpp
 * @brief Standalone Solver App implementation (Poly, Complex Linear, Nonlinear, ODE/RK4).
 */

#include "SolverState.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "CalcEE.h"
#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::solver {

namespace {

using flint::ee::Cplx;
using flint::ee::cplx_add;
using flint::ee::cplx_div;
using flint::ee::cplx_mag;
using flint::ee::cplx_mul;
using flint::ee::cplx_sub;
using flint::ee::parse_eng_double;
using flint::ee::parse_phasor;

void copy_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = 0U;
    while (n + 1U < cap && src[n] != '\0') {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = '\0';
}

// Direct complex Gaussian elimination with partial pivoting (n <= 5).
// Uses ~600 B on caller-provided arrays; heap/state safe and <0.1 ms.
bool solve_complex_linear(int n, Cplx aug[kLinMaxN][kLinMaxN + 1],
                          Cplx out_x[kLinMaxN], Cplx &out_det) noexcept {
    out_det = {1.0, 0.0};
    for (int col = 0; col < n; ++col) {
        int piv = col;
        double best = cplx_mag(aug[col][col]);
        for (int r = col + 1; r < n; ++r) {
            const double m = cplx_mag(aug[r][col]);
            if (m > best) {
                best = m;
                piv = r;
            }
        }
        if (!(best > 1e-15) || !isfinite(best)) {
            out_det = {0.0, 0.0};
            return false;
        }
        if (piv != col) {
            for (int c = col; c <= n; ++c) {
                const Cplx t = aug[col][c];
                aug[col][c] = aug[piv][c];
                aug[piv][c] = t;
            }
            out_det = {-out_det.re, -out_det.im};
        }
        const Cplx diag = aug[col][col];
        out_det = cplx_mul(out_det, diag);

        for (int r = col + 1; r < n; ++r) {
            Cplx factor{};
            if (!cplx_div(aug[r][col], diag, factor)) return false;
            aug[r][col] = {0.0, 0.0};
            for (int c = col + 1; c <= n; ++c) {
                aug[r][c] = cplx_sub(aug[r][c], cplx_mul(factor, aug[col][c]));
            }
        }
    }

    for (int r = n - 1; r >= 0; --r) {
        Cplx sum = aug[r][n];
        for (int c = r + 1; c < n; ++c) {
            sum = cplx_sub(sum, cplx_mul(aug[r][c], out_x[c]));
        }
        if (!cplx_div(sum, aug[r][r], out_x[r])) return false;
    }
    return true;
}

}  // namespace

SolverState::~SolverState() noexcept {
    shutdown_resources();
}

void SolverState::shutdown_resources() noexcept {
    if (engine) {
        engine->abortCurrent();
        engine->stop();
        delete engine;
        engine = nullptr;
    }
    cas_job = CasJob::None;
}

void SolverState::init(bool zh) noexcept {
    chinese = zh;
    tab = SolverTab::Poly;
    exit_state = SolverExit::Running;
    tab_picker_open = false;
    tab_picker_sel = 0U;
    toast[0] = '\0';
    toast_until_ms = 0U;
    dirty = true;

    // Default Poly: s^2 + 2*s + 5 = 0 (classic underdamped RLC poles -1 +/- 2j)
    poly_set_deg(2U);
    poly_form.set_field(0U, "1");
    poly_form.set_field(1U, "2");
    poly_form.set_field(2U, "5");

    // Default 2x2 AC phasor nodal system
    lin_set_size(2U);
    copy_str(lin_cells[0][0], 20, "10+5j");
    copy_str(lin_cells[0][1], 20, "-5j");
    copy_str(lin_cells[0][2], 20, "12<0");
    copy_str(lin_cells[1][0], 20, "-5j");
    copy_str(lin_cells[1][1], 20, "5+5j");
    copy_str(lin_cells[1][2], 20, "0");

    // Default Nonlinear: diode / circuit operating point
    nonlin_symbolic = false;
    nonlin_form.reset(3U);
    nonlin_form.set_field(0U, "x^3-2*x-5=0");
    nonlin_form.set_field(1U, "x");
    nonlin_form.set_field(2U, "2");

    // Default ODE: RC step response y' + 10*y = 5, y(0) = 0
    ode_rk4_mode = false;
    ode_sym_form.reset(3U);
    ode_sym_form.set_field(0U, "y'+10*y=5");
    ode_sym_form.set_field(1U, "y(0)=0");
    ode_sym_form.set_field(2U, "t");

    // Default RK4: y'' + 2*y' + 5*y = 5, y(0)=0, y'(0)=0, h=0.2
    ode_rk4_form.reset(7U);
    ode_rk4_form.set_field(0U, "1");    // a
    ode_rk4_form.set_field(1U, "2");    // b
    ode_rk4_form.set_field(2U, "5");    // c
    ode_rk4_form.set_field(3U, "5");    // u
    ode_rk4_form.set_field(4U, "0");    // y0
    ode_rk4_form.set_field(5U, "0");    // dy0
    ode_rk4_form.set_field(6U, "0.2");  // h
}

void SolverState::set_toast(const char *msg, uint32_t now_ms) noexcept {
    copy_str(toast, sizeof(toast), msg);
    toast_until_ms = (msg && msg[0] != '\0') ? (now_ms + 1400U) : 0U;
    dirty = true;
}

void SolverState::open_tab(SolverTab next_tab) noexcept {
    if (cas_job != CasJob::None && engine) {
        engine->abortCurrent();
        cas_job = CasJob::None;
    }
    tab_picker_open = false;
    tab = next_tab;
    tab_picker_sel = static_cast<uint8_t>(next_tab);
    dirty = true;
}

// --- Tab 0: Poly ---

void SolverState::poly_set_deg(uint8_t deg) noexcept {
    if (deg < 2U) deg = 2U;
    if (deg > SYS_MAX_DEG) deg = SYS_MAX_DEG;
    poly_deg = deg;
    poly_form.reset(static_cast<uint8_t>(deg + 1U));
    poly_form.set_field(0U, "1");
    for (uint8_t i = 1U; i <= deg; ++i) poly_form.set_field(i, "0");
    poly_show_res = false;
    poly_n_roots = 0;
    poly_res_scroll = 0;
    dirty = true;
}

bool SolverState::poly_solve(uint32_t now_ms) noexcept {
    SysPoly p{};
    p.deg = static_cast<int>(poly_deg);
    for (uint8_t i = 0U; i <= poly_deg; ++i) {
        double v = 0.0;
        const char *s = poly_form.field(i);
        if (s[0] == '\0') v = 0.0;
        else if (!parse_eng_double(s, v)) {
            set_toast(chinese ? "系数格式无效" : "Invalid coefficient", now_ms);
            return false;
        }
        p.c[poly_deg - i] = v;
    }
    while (p.deg > 0 && fabs(p.c[p.deg]) < 1e-15) --p.deg;
    if (p.deg < 1) {
        set_toast(chinese ? "最高次项不能全为0" : "Need degree >= 1", now_ms);
        return false;
    }
    poly_n_roots = calcSysPolyRoots(p, poly_roots);
    if (poly_n_roots <= 0) {
        set_toast(chinese ? "求根失败" : "Root finder failed", now_ms);
        return false;
    }
    poly_show_res = true;
    poly_res_scroll = 0;
    dirty = true;
    return true;
}

bool SolverState::poly_send_to_calc() noexcept {
    if (poly_n_roots <= 0) return false;
    char buf[220]{};
    size_t pos = 0U;
    buf[pos++] = '[';
    for (int i = 0; i < poly_n_roots && pos + 32U < sizeof(buf); ++i) {
        if (i > 0) buf[pos++] = ',';
        if (fabs(poly_roots[i].im) < 1e-9) {
            pos += static_cast<size_t>(snprintf(buf + pos, sizeof(buf) - pos, "%.6g", poly_roots[i].re));
        } else {
            pos += static_cast<size_t>(snprintf(buf + pos, sizeof(buf) - pos, "%.5g%c%.5g*i",
                                                poly_roots[i].re,
                                                poly_roots[i].im < 0.0 ? '-' : '+',
                                                fabs(poly_roots[i].im)));
        }
    }
    if (pos + 2U < sizeof(buf)) { buf[pos++] = ']'; buf[pos] = '\0'; }
    flint::services::handoff::send_calc_expr(buf);
    exit_state = SolverExit::Handoff;
    return true;
}

bool SolverState::poly_send_to_bode() noexcept {
    // Exports 1/(a_n*s^n + ... + a_0) straight to EE App Systems Bode/RLocus!
    char tf[220]{};
    size_t pos = static_cast<size_t>(snprintf(tf, sizeof(tf), "1/("));
    bool any = false;
    for (uint8_t i = 0U; i <= poly_deg && pos + 24U < sizeof(tf); ++i) {
        double v = 0.0;
        const char *s = poly_form.field(i);
        if (s[0] == '\0' || !parse_eng_double(s, v) || fabs(v) < 1e-15) continue;
        const int pow_s = static_cast<int>(poly_deg - i);
        if (any && v > 0.0) tf[pos++] = '+';
        if (pow_s == 0) {
            pos += static_cast<size_t>(snprintf(tf + pos, sizeof(tf) - pos, "%.6g", v));
        } else if (pow_s == 1) {
            pos += static_cast<size_t>(snprintf(tf + pos, sizeof(tf) - pos, "%.6g*s", v));
        } else {
            pos += static_cast<size_t>(snprintf(tf + pos, sizeof(tf) - pos, "%.6g*s^%d", v, pow_s));
        }
        any = true;
    }
    if (!any) return false;
    if (pos + 2U < sizeof(tf)) { tf[pos++] = ')'; tf[pos] = '\0'; }
    flint::services::handoff::send_ee_sysplot(tf);
    exit_state = SolverExit::Handoff;
    return true;
}

// --- Tab 1: Complex Linear System ---

void SolverState::lin_set_size(uint8_t n) noexcept {
    if (n < 2U) n = 2U;
    if (n > kLinMaxN) n = kLinMaxN;
    lin_n = n;
    lin_r = 0U;
    lin_c = 0U;
    lin_show_res = false;
    lin_ok = false;
    lin_singular = false;
    for (int r = 0; r < kLinMaxN; ++r) {
        for (int c = 0; c <= kLinMaxN; ++c) {
            if (lin_cells[r][c][0] == '\0') {
                copy_str(lin_cells[r][c], 20, (r == c) ? "1" : "0");
            }
        }
    }
    dirty = true;
}

bool SolverState::lin_insert_text(const char *s) noexcept {
    if (!s || s[0] == '\0' || lin_r >= lin_n || lin_c > lin_n) return false;
    char *cell = lin_cells[lin_r][lin_c];
    const size_t len = strlen(cell);
    const size_t add = strlen(s);
    if (len + add >= 20U) return false;
    memcpy(cell + len, s, add + 1U);
    dirty = true;
    return true;
}

bool SolverState::lin_backspace() noexcept {
    if (lin_r >= lin_n || lin_c > lin_n) return false;
    char *cell = lin_cells[lin_r][lin_c];
    const size_t len = strlen(cell);
    if (len == 0U) return false;
    cell[len - 1U] = '\0';
    dirty = true;
    return true;
}

void SolverState::lin_clear_cell() noexcept {
    if (lin_r < lin_n && lin_c <= lin_n) {
        lin_cells[lin_r][lin_c][0] = '\0';
        dirty = true;
    }
}

bool SolverState::lin_solve(uint32_t now_ms) noexcept {
    // Heap-allocate augmented matrix (~480 B) to keep UI_Task stack tiny!
    struct LinBuf { Cplx aug[kLinMaxN][kLinMaxN + 1]; };
    LinBuf *buf = new (std::nothrow) LinBuf();
    if (!buf) {
        set_toast(chinese ? "内存不足" : "Out of memory", now_ms);
        return false;
    }
    for (int r = 0; r < lin_n; ++r) {
        for (int c = 0; c <= lin_n; ++c) {
            const char *txt = lin_cells[r][c];
            if (txt[0] == '\0') {
                buf->aug[r][c] = {0.0, 0.0};
            } else if (!parse_phasor(txt, buf->aug[r][c])) {
                delete buf;
                char err[48];
                snprintf(err, sizeof(err), "Bad cell (%d,%d)", r + 1, c + 1);
                set_toast(err, now_ms);
                return false;
            }
        }
    }

    const bool ok = solve_complex_linear(lin_n, buf->aug, lin_x, lin_det);
    delete buf;

    lin_ok = ok;
    lin_singular = !ok;
    lin_show_res = true;
    lin_res_scroll = 0;
    dirty = true;
    if (!ok) {
        set_toast(chinese ? "奇异矩阵 (det=0)" : "Singular matrix (det=0)", now_ms);
    }
    return ok;
}

bool SolverState::lin_send_to_calc() noexcept {
    if (!lin_ok) return false;
    char buf[220]{};
    size_t pos = 0U;
    buf[pos++] = '[';
    for (int i = 0; i < lin_n && pos + 32U < sizeof(buf); ++i) {
        if (i > 0) buf[pos++] = ',';
        if (fabs(lin_x[i].im) < 1e-10) {
            pos += static_cast<size_t>(snprintf(buf + pos, sizeof(buf) - pos, "%.6g", lin_x[i].re));
        } else {
            pos += static_cast<size_t>(snprintf(buf + pos, sizeof(buf) - pos, "%.5g%c%.5g*i",
                                                lin_x[i].re,
                                                lin_x[i].im < 0.0 ? '-' : '+',
                                                fabs(lin_x[i].im)));
        }
    }
    if (pos + 2U < sizeof(buf)) { buf[pos++] = ']'; buf[pos] = '\0'; }
    flint::services::handoff::send_calc_expr(buf);
    exit_state = SolverExit::Handoff;
    return true;
}

// --- Tab 2: Nonlinear ---

bool SolverState::nonlin_begin_solve(uint32_t now_ms) noexcept {
    const char *eq = nonlin_form.field(0U);
    const char *var = nonlin_form.field(1U);
    const char *guess = nonlin_form.field(2U);
    if (eq[0] == '\0' || var[0] == '\0') {
        set_toast(chinese ? "请输入方程与变量" : "Enter equation & var", now_ms);
        return false;
    }
    char eq_p[96]{};
    if (!calcEePreprocessInput(eq, eq_p, sizeof(eq_p))) {
        copy_str(eq_p, sizeof(eq_p), eq);
    }
    char expr[CALC_EXPR_MAX]{};
    if (nonlin_symbolic) {
        snprintf(expr, sizeof(expr), "solve(%s,%s)", eq_p, var);
    } else if (guess[0] != '\0') {
        snprintf(expr, sizeof(expr), "fsolve(%s,%s=%s)", eq_p, var, guess);
    } else {
        snprintf(expr, sizeof(expr), "fsolve(%s,%s)", eq_p, var);
    }
    if (!ensure_engine(now_ms)) return false;
    nonlin_ok = false;
    copy_str(nonlin_out, sizeof(nonlin_out), chinese ? "正在求解..." : "Solving...");
    if (!engine->beginEval(expr, !nonlin_symbolic, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::NonlinSolve;
    dirty = true;
    return true;
}

bool SolverState::nonlin_send_to_calc() noexcept {
    if (!nonlin_ok || nonlin_out[0] == '\0') return false;
    flint::services::handoff::send_calc_expr(nonlin_out);
    exit_state = SolverExit::Handoff;
    return true;
}

// --- Tab 3: Circuit ODE (Symbolic desolve & Zero-CAS RK4) ---

bool SolverState::ode_begin_desolve(uint32_t now_ms) noexcept {
    const char *ode = ode_sym_form.field(0U);
    const char *ic = ode_sym_form.field(1U);
    const char *var = ode_sym_form.field(2U);
    if (ode[0] == '\0') {
        set_toast(chinese ? "请输入微分方程" : "Enter ODE", now_ms);
        return false;
    }
    if (var[0] == '\0') var = "t";
    char expr[CALC_EXPR_MAX]{};
    if (ic[0] != '\0') {
        snprintf(expr, sizeof(expr), "desolve([%s,%s],%s,y)", ode, ic, var);
    } else {
        snprintf(expr, sizeof(expr), "desolve(%s,%s,y)", ode, var);
    }
    if (!ensure_engine(now_ms)) return false;
    ode_sym_ok = false;
    copy_str(ode_sym_out, sizeof(ode_sym_out), chinese ? "正在求解 ODE..." : "Solving ODE...");
    if (!engine->beginEval(expr, false, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::OdeDesolve;
    dirty = true;
    return true;
}

bool SolverState::ode_run_rk4(uint32_t now_ms) noexcept {
    double a = 0, b = 0, c = 0, u = 0, y = 0, dy = 0, h = 0;
    if (!parse_eng_double(ode_rk4_form.field(0U), a) ||
        !parse_eng_double(ode_rk4_form.field(1U), b) ||
        !parse_eng_double(ode_rk4_form.field(2U), c) ||
        !parse_eng_double(ode_rk4_form.field(3U), u) ||
        !parse_eng_double(ode_rk4_form.field(4U), y) ||
        !parse_eng_double(ode_rk4_form.field(5U), dy) ||
        !parse_eng_double(ode_rk4_form.field(6U), h) ||
        !(h > 0.0) || (fabs(a) < 1e-15 && fabs(b) < 1e-15)) {
        set_toast(chinese ? "参数无效 (a/b 不全为0, h>0)" : "Invalid RK4 params", now_ms);
        return false;
    }

    ode_rk4_count = kRk4MaxPts;
    double t = 0.0;
    const bool first_order = (fabs(a) < 1e-15);
    for (int i = 0; i < kRk4MaxPts; ++i) {
        if (first_order) {
            const double dy_now = (u - c * y) / b;
            ode_rk4_pts[i] = {t, y, dy_now};
            auto f1 = [&](double yy) { return (u - c * yy) / b; };
            const double k1 = f1(y);
            const double k2 = f1(y + 0.5 * h * k1);
            const double k3 = f1(y + 0.5 * h * k2);
            const double k4 = f1(y + h * k3);
            y += (h / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
        } else {
            ode_rk4_pts[i] = {t, y, dy};
            auto acc = [&](double yy, double dyy) { return (u - b * dyy - c * yy) / a; };
            const double k1y = dy,                    k1v = acc(y, dy);
            const double k2y = dy + 0.5 * h * k1v,    k2v = acc(y + 0.5 * h * k1y, k2y);
            const double k3y = dy + 0.5 * h * k2v,    k3v = acc(y + 0.5 * h * k2y, k3y);
            const double k4y = dy + h * k3v,          k4v = acc(y + h * k3y, k4y);
            y  += (h / 6.0) * (k1y + 2.0 * k2y + 2.0 * k3y + k4y);
            dy += (h / 6.0) * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);
        }
        t += h;
    }
    ode_rk4_show = true;
    ode_rk4_scroll = 0;
    dirty = true;
    return true;
}

bool SolverState::ode_send_to_calc() noexcept {
    if (!ode_rk4_mode && ode_sym_ok && ode_sym_out[0] != '\0') {
        flint::services::handoff::send_calc_expr(ode_sym_out);
        exit_state = SolverExit::Handoff;
        return true;
    }
    if (ode_rk4_mode && ode_rk4_count > 0) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.6g", ode_rk4_pts[ode_rk4_count - 1].y);
        flint::services::handoff::send_calc_expr(buf);
        exit_state = SolverExit::Handoff;
        return true;
    }
    return false;
}

// --- Lazy CAS Engine ---

bool SolverState::ensure_engine(uint32_t now_ms) noexcept {
    if (engine && engine->isRunning()) return true;
    if (!engine) {
        engine = new (std::nothrow) CalcEngine();
        if (!engine) {
            set_toast(chinese ? "CAS 内存不足" : "CAS out of memory", now_ms);
            return false;
        }
    }
    if (!engine->start()) {
        set_toast(chinese ? "CAS 启动失败" : "CAS start failed", now_ms);
        return false;
    }
    for (int i = 0; i < 200 && !engine->isReady(); ++i) {
        flint::pal::os::sleep_ms(10U);
    }
    if (!engine->isReady()) {
        set_toast(chinese ? "CAS 未就绪" : "CAS not ready", now_ms);
        return false;
    }
    return true;
}

void SolverState::cancel_cas(uint32_t now_ms) noexcept {
    if (cas_job == CasJob::None) return;
    if (engine) engine->abortCurrent();
    cas_job = CasJob::None;
    set_toast(chinese ? "已取消" : "Cancelled", now_ms);
    dirty = true;
}

bool SolverState::tick(uint32_t now_ms) noexcept {
    bool changed = false;
    if (toast_until_ms != 0U && static_cast<int32_t>(now_ms - toast_until_ms) >= 0) {
        toast[0] = '\0';
        toast_until_ms = 0U;
        changed = true;
    }
    if (cas_job != CasJob::None && engine && engine->takeEvalResult(&tmp_eval)) {
        const CasJob done = cas_job;
        cas_job = CasJob::None;
        if (done == CasJob::NonlinSolve) {
            nonlin_ok = (tmp_eval.status == CALC_OK && tmp_eval.output[0] != '\0');
            copy_str(nonlin_out, sizeof(nonlin_out),
                     tmp_eval.output[0] ? tmp_eval.output : (chinese ? "无解/失败" : "No solution"));
        } else if (done == CasJob::OdeDesolve) {
            ode_sym_ok = (tmp_eval.status == CALC_OK && tmp_eval.output[0] != '\0');
            copy_str(ode_sym_out, sizeof(ode_sym_out),
                     tmp_eval.output[0] ? tmp_eval.output : (chinese ? "求解失败" : "ODE error"));
        }
        changed = true;
    }
    if (changed) dirty = true;
    return changed;
}

const char *SolverState::tab_label(SolverTab t, bool zh) noexcept {
    switch (t) {
    case SolverTab::Poly:   return zh ? "多项" : "Poly";
    case SolverTab::Linear: return zh ? "线性" : "Lin";
    case SolverTab::Nonlin: return zh ? "方程" : "Eqn";
    case SolverTab::Ode:    return "ODE";
    default:                return "";
    }
}

}  // namespace flint::solver
