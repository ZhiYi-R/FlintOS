/**
 * @file Frontends/prime/PrimeSolverApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink touch frontend for standalone Solver App.
 */

#include "PrimeSolverApp.h"
#include "SolverState.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/input.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"
#include "ui/KeyText.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::solver;
using namespace flint::prime;
using flint::ee::format_polar;
using flint::ee::format_rect;

struct TabPill { int x = 0, w = 0; };
static TabPill g_tab_pills[4]{};

void drawTopBar(PrimeDisplay *d, const SolverState &st, const flint::input::StickyModifier &mod) noexcept {
    d->fillRect(0, kTopY, kW, kTopH, kColPaper);
    d->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);
    d->drawPill(6, kTopY + 3, 34, 16, kColAccent, -1, kColWhite, 12U, "SLV", true);

    int tx = 46;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<SolverTab>(i);
        const char *lbl = SolverState::tab_label(t, st.chinese);
        const int lw = d->measureTextPx(lbl, 12U) + 12;
        g_tab_pills[i] = {tx, lw};
        const bool cur = (st.tab == t);
        d->drawPill(tx, kTopY + 3, lw, 16,
                    cur ? kColAccentSoft : kColPaper, cur ? kColAccentBorder : -1,
                    cur ? kColAccent : kColMuted, 12U, lbl, cur);
        tx += lw + 3;
    }
    int rx = kW - 6;
    if (st.is_cas_busy()) {
        rx -= 36;
        d->drawPill(rx, kTopY + 3, 34, 16, kColAccent, -1, kColWhite, 8U, "CAS..", false);
    } else if (mod.has_shift()) {
        rx -= 24;
        d->drawPill(rx, kTopY + 3, 22, 16, kColShift, -1, kColWhite, 8U, "SH", false);
    }
}

template <size_t N, size_t Cap>
void drawFormRows(PrimeDisplay *d, const flint::ui::FormState<N, Cap> &form,
                  const char *const *labels, int y0, int max_rows, int lbl_w) noexcept {
    constexpr int row_h = 24;
    const int val_x = lbl_w + 10;
    const int val_w = kW - val_x - 8;
    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);
        d->drawTextClipped(8, y + 5, lbl_w, 12U, foc ? kColAccent : kColText, -1, labels[idx]);
        d->drawRoundRectR(val_x, y + 1, val_w, row_h - 4, 4,
                          foc ? kColAccent : kColBorderStrong, foc ? kColWhite : kColSurface);
        const char *txt = form.field(idx);
        const int vis_c = (val_w - 14) / 6;
        int off = (foc && form.cursor > vis_c) ? (form.cursor - vis_c) : 0;
        d->setClip(val_x + 5, y + 3, val_x + val_w - 6, y + row_h - 4);
        d->drawTextClipped(val_x + 6, y + 5, val_w - 12, 12U, kColInk, -1, txt + off);
        if (foc) {
            const int cx = val_x + 6 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 5 && cx <= val_x + val_w - 6) d->drawVLine(cx, y + 4, y + row_h - 6, kColAccent);
        }
        d->resetClip();
    }
}

void drawPoly(PrimeDisplay *d, SolverState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    char hdr[56];
    snprintf(hdr, sizeof(hdr), zh ? "多项式求根 (阶数 %u): sum a_k*s^k = 0"
                                  : "Polynomial Roots (deg %u): a_n*s^n + ... = 0",
             static_cast<unsigned>(st.poly_deg));
    d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, kColAccent, hdr);

    if (st.poly_show_res) {
        d->drawRoundRectR(8, kContentY + 24, kW - 16, kContentH - 30, 6, kColBorder, kColWhite);
        constexpr int row_h = 18;
        const int vis = (kContentH - 40) / row_h;
        if (st.poly_res_scroll > st.poly_n_roots - vis) st.poly_res_scroll = (st.poly_n_roots > vis) ? (st.poly_n_roots - vis) : 0;
        if (st.poly_res_scroll < 0) st.poly_res_scroll = 0;
        char line[72];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.poly_res_scroll + r;
            if (idx >= st.poly_n_roots) break;
            const SysCplx z = st.poly_roots[idx];
            if (st.poly_polar) {
                snprintf(line, sizeof(line), "r%d = %.5g < %.2f deg",
                         idx + 1, hypot(z.re, z.im), atan2(z.im, z.re) * (180.0 / 3.14159265358979323846));
            } else if (fabs(z.im) < 1e-8) {
                snprintf(line, sizeof(line), "r%d = %.7g", idx + 1, z.re);
            } else {
                const double wn = hypot(z.re, z.im);
                const double zeta = (wn > 1e-12) ? (-z.re / wn) : 0.0;
                snprintf(line, sizeof(line), "r%d = %.4g %+.4gj   (wn=%.3g, z=%.2f)", idx + 1, z.re, z.im, wn, zeta);
            }
            d->drawTextClipped(14, kContentY + 30 + r * row_h, kW - 28, 12U, kColInk, -1, line);
        }
        const char *sk[6] = {zh ? "系数" : "Edit", st.poly_polar ? "Rect" : "Polar",
                             "->Calc", "Bode", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }

    char lbl_buf[9][8]{};
    const char *labels[9]{};
    for (uint8_t i = 0U; i <= st.poly_deg; ++i) {
        const unsigned p = static_cast<unsigned>(st.poly_deg - i);
        if (p == 0U) snprintf(lbl_buf[i], sizeof(lbl_buf[i]), "a0");
        else if (p == 1U) snprintf(lbl_buf[i], sizeof(lbl_buf[i]), "s^1");
        else snprintf(lbl_buf[i], sizeof(lbl_buf[i]), "s^%u", p);
        labels[i] = lbl_buf[i];
    }
    st.poly_form.ensure_visible(6U);
    drawFormRows(d, st.poly_form, labels, kContentY + 26, 6, 44);

    char dbtn[12];
    snprintf(dbtn, sizeof(dbtn), "Deg:%u", static_cast<unsigned>(st.poly_deg));
    const char *sk[6] = {dbtn, zh ? "清空" : "Clr", "", "", zh ? "求根" : "Solve", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void drawLinear(PrimeDisplay *d, SolverState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (st.lin_show_res) {
        char hdr[64];
        if (st.lin_ok) {
            char ds[32];
            format_rect(st.lin_det, ds, sizeof(ds));
            snprintf(hdr, sizeof(hdr), "A*x = b (%ux%u)   det(A) = %s",
                     static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n), ds);
        } else {
            snprintf(hdr, sizeof(hdr), zh ? "矩阵奇异 (det = 0)" : "Singular matrix (det = 0)");
        }
        d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, st.lin_ok ? kColAccent : kColDanger, hdr);
        if (st.lin_ok) {
            d->drawRoundRectR(8, kContentY + 26, kW - 16, kContentH - 32, 6, kColBorder, kColWhite);
            char line[72], val[40];
            for (int i = 0; i < st.lin_n; ++i) {
                if (st.lin_polar) format_polar(st.lin_x[i], val, sizeof(val));
                else              format_rect(st.lin_x[i], val, sizeof(val));
                snprintf(line, sizeof(line), "x%d = %s", i + 1, val);
                d->drawTextClipped(14, kContentY + 34 + i * 24, kW - 28, 12U, kColInk, -1, line);
            }
        }
        const char *sk[6] = {zh ? "矩阵" : "Edit", st.lin_polar ? "Rect" : "Polar",
                             "->Calc", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }

    char hdr[64];
    snprintf(hdr, sizeof(hdr), "A*x = b (%ux%u)  [%u,%s] = %s_",
             static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n),
             static_cast<unsigned>(st.lin_r + 1U),
             (st.lin_c == st.lin_n) ? "b" : "a",
             st.lin_cells[st.lin_r][st.lin_c]);
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColInk, hdr);

    const int gy0 = kContentY + 24;
    const int cols_total = st.lin_n + 1;
    const int cw = (kW - 16) / cols_total;
    const int ch = (kSoftY - gy0 - 8) / st.lin_n;
    for (int r = 0; r < st.lin_n; ++r) {
        for (int c = 0; c <= st.lin_n; ++c) {
            const int x = 8 + c * cw;
            const int y = gy0 + r * ch;
            const bool sel = (r == st.lin_r && c == st.lin_c);
            d->drawRoundRectR(x, y, cw - 3, ch - 3, 4,
                              sel ? kColAccent : kColBorder,
                              sel ? kColAccentSoft : (c == st.lin_n ? kColAltRow : kColWhite));
            d->setClip(x + 3, y + 2, x + cw - 6, y + ch - 5);
            d->drawTextClipped(x + 4, y + (ch - 14) / 2, cw - 8, 12U,
                               sel ? kColAccent : kColInk, -1, st.lin_cells[r][c]);
            d->resetClip();
        }
    }
    char sz[10];
    snprintf(sz, sizeof(sz), "%ux%u", static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n));
    const char *sk[6] = {sz, "j / <", zh ? "清空" : "Clr", "", zh ? "求解" : "Solve", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void drawNonlin(PrimeDisplay *d, SolverState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, kColAccent,
                           st.nonlin_symbolic ? "solve(Eq, Var)  [Symbolic]" : "fsolve(Eq, Var=Guess)  [Numeric]");
    const char *labels[3] = {"Eq", "Var", "Guess"};
    drawFormRows(d, st.nonlin_form, labels, kContentY + 26, 3, 52);
    d->drawRoundRectR(8, kContentY + 106, kW - 16, kSoftY - (kContentY + 112), 6,
                      st.nonlin_ok ? kColAccentBorder : kColBorder, kColWhite);
    d->drawTextClipped(14, kContentY + 114, kW - 28, 12U, st.nonlin_ok ? kColAccent : kColMuted, -1,
                       st.nonlin_out[0] ? st.nonlin_out : "Press F5 / ENTER to solve");
    const char *sk[6] = {st.nonlin_symbolic ? "Symb" : "Num", "=", "->Calc",
                         zh ? "清空" : "Clr", zh ? "求解" : "Solve", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void drawOde(PrimeDisplay *d, SolverState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (!st.ode_rk4_mode) {
        d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, kColAccent, "Symbolic ODE: desolve([ODE, IC], t, y)");
        const char *labels[3] = {"ODE", "IC", "Var"};
        drawFormRows(d, st.ode_sym_form, labels, kContentY + 26, 3, 44);
        d->drawRoundRectR(8, kContentY + 106, kW - 16, kSoftY - (kContentY + 112), 6,
                          st.ode_sym_ok ? kColAccentBorder : kColBorder, kColWhite);
        const char *out = st.ode_sym_out[0] ? st.ode_sym_out : "Ex: y'+10*y=5,  IC: y(0)=0";
        d->drawTextClipped(14, kContentY + 114, kW - 28, 12U, kColInk, -1, out);
        if (strlen(out) > 44U) d->drawTextClipped(14, kContentY + 132, kW - 28, 12U, kColInk, -1, out + 44U);
        const char *sk[6] = {"RK4", "'", "->Calc", zh ? "清空" : "Clr", zh ? "求解" : "Solve", zh ? "主页" : "Home"};
        d->drawSoftkeyBar(sk, 4, false, pressed_sk);
        return;
    }
    if (st.ode_rk4_show) {
        d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, "RK4 Table:   t          y(t)         y'(t)");
        d->drawRoundRectR(8, kContentY + 24, kW - 16, kContentH - 30, 6, kColBorder, kColWhite);
        constexpr int row_h = 17;
        const int vis = (kContentH - 38) / row_h;
        if (st.ode_rk4_scroll > st.ode_rk4_count - vis) st.ode_rk4_scroll = (st.ode_rk4_count > vis) ? (st.ode_rk4_count - vis) : 0;
        if (st.ode_rk4_scroll < 0) st.ode_rk4_scroll = 0;
        char line[64];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.ode_rk4_scroll + r;
            if (idx >= st.ode_rk4_count) break;
            const Rk4Point &pt = st.ode_rk4_pts[idx];
            snprintf(line, sizeof(line), "%-9.4g  %-11.5g  %-11.5g", pt.t, pt.y, pt.dy);
            d->drawTextClipped(14, kContentY + 30 + r * row_h, kW - 28, 12U, kColInk, -1, line);
        }
        const char *sk[6] = {zh ? "参数" : "Edit", "", "->Calc", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, "RK4:  a*y'' + b*y' + c*y = u");
    const char *labels[7] = {"a", "b", "c", "u", "y(0)", "y'(0)", "step h"};
    st.ode_rk4_form.ensure_visible(6U);
    drawFormRows(d, st.ode_rk4_form, labels, kContentY + 24, 6, 56);
    const char *sk[6] = {"Symb", "", "", zh ? "清空" : "Clr", zh ? "计算" : "Run", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void renderPrimeSolver(PrimeDisplay *d, SolverState &st,
                       const flint::input::StickyModifier &mod, int pressed_sk) noexcept {
    d->clear(kColPaper);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case SolverTab::Poly:   drawPoly(d, st, pressed_sk);   break;
    case SolverTab::Linear: drawLinear(d, st, pressed_sk); break;
    case SolverTab::Nonlin: drawNonlin(d, st, pressed_sk); break;
    case SolverTab::Ode:    drawOde(d, st, pressed_sk);    break;
    default: break;
    }
    if (st.toast[0] != '\0') d->drawToast(st.toast);
    d->flush();
}

template <size_t N, size_t Cap>
bool handleFormKey(flint::ui::FormState<N, Cap> &form, flint::pal::Key key,
                   flint::input::StickyModifier &mod, uint8_t vis_rows) noexcept {
    using K = flint::pal::Key;
    switch (key) {
    case K::Up:        return form.focus_up(vis_rows);
    case K::Down:      return form.focus_down(vis_rows);
    case K::Left:      return form.cursor_left();
    case K::Right:     return form.cursor_right();
    case K::Backspace: return form.backspace();
    default: break;
    }
    char scratch[4]{};
    bool csh = false;
    const char *txt = flint::ui::key_to_form_text(key, mod, scratch, &csh);
    if (txt) { form.insert(txt); if (csh) mod.consume_shift(); return true; }
    return false;
}

void dispatchKey(SolverState &st, flint::pal::Key key,
                 flint::input::StickyModifier &mod, uint32_t now_ms) noexcept {
    using K = flint::pal::Key;
    if (key == K::Shift) { mod.toggle_primary_shift(); st.dirty = true; return; }
    if (key == K::Alpha) { mod.cycle_alpha(); st.dirty = true; return; }
    const bool sh = mod.has_shift();
    if (sh && key == K::On) { st.exit_state = SolverExit::Shutdown; return; }
    if (key == K::Home) { st.exit_state = SolverExit::Home; return; }
    if (st.is_cas_busy() && (key == K::On || key == K::Esc)) { st.cancel_cas(now_ms); return; }

    if (key == K::Views) {
        st.open_tab(static_cast<SolverTab>((static_cast<uint8_t>(st.tab) + 1U) % 4U));
        return;
    }
    if (sh && (key == K::F1 || key == K::F2 || key == K::F3 || key == K::F4)) {
        const uint8_t idx = (key == K::F1) ? 0U : (key == K::F2) ? 1U : (key == K::F3) ? 2U : 3U;
        mod.consume_shift();
        st.open_tab(static_cast<SolverTab>(idx));
        return;
    }

    if (st.tab == SolverTab::Poly) {
        if (st.poly_show_res) {
            if (key == K::Up && st.poly_res_scroll > 0) { --st.poly_res_scroll; st.dirty = true; }
            else if (key == K::Down) { ++st.poly_res_scroll; st.dirty = true; }
            else if (key == K::F1 || key == K::F6 || key == K::On || key == K::Esc) { st.poly_show_res = false; st.dirty = true; }
            else if (key == K::F2) { st.poly_polar = !st.poly_polar; st.dirty = true; }
            else if (key == K::F3) { (void)st.poly_send_to_calc(); }
            else if (key == K::F4) { (void)st.poly_send_to_bode(); }
            return;
        }
        if (key == K::F1) { st.poly_set_deg(static_cast<uint8_t>((st.poly_deg >= 8U) ? 2U : (st.poly_deg + 1U))); return; }
        if (key == K::F2) { st.poly_form.clear_active(); st.dirty = true; return; }
        if (key == K::F5 || key == K::Enter) { (void)st.poly_solve(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = SolverExit::Home; return; }
        if (handleFormKey(st.poly_form, key, mod, 6U)) st.dirty = true;
        return;
    }

    if (st.tab == SolverTab::Linear) {
        if (st.lin_show_res) {
            if (key == K::F1 || key == K::F6 || key == K::On || key == K::Esc) { st.lin_show_res = false; st.dirty = true; }
            else if (key == K::F2) { st.lin_polar = !st.lin_polar; st.dirty = true; }
            else if (key == K::F3) { (void)st.lin_send_to_calc(); }
            return;
        }
        switch (key) {
        case K::Up:    if (st.lin_r > 0U) { --st.lin_r; st.dirty = true; } return;
        case K::Down:  if (st.lin_r + 1U < st.lin_n) { ++st.lin_r; st.dirty = true; } return;
        case K::Left:  if (st.lin_c > 0U) { --st.lin_c; st.dirty = true; } return;
        case K::Right: if (st.lin_c < st.lin_n) { ++st.lin_c; st.dirty = true; } return;
        case K::Backspace: st.lin_backspace(); return;
        case K::F1: st.lin_set_size(static_cast<uint8_t>((st.lin_n >= kLinMaxN) ? 2U : (st.lin_n + 1U))); return;
        case K::F2: {
            const char *cur = st.lin_cells[st.lin_r][st.lin_c];
            st.lin_insert_text(strchr(cur, 'j') ? "<" : "j");
            return;
        }
        case K::F3: st.lin_clear_cell(); return;
        case K::F5: case K::Enter: (void)st.lin_solve(now_ms); return;
        case K::F6: case K::On: case K::Esc: st.exit_state = SolverExit::Home; return;
        default: break;
        }
        char scratch[4]{};
        bool csh = false;
        const char *txt = flint::ui::key_to_form_text(key, mod, scratch, &csh);
        if (txt) { st.lin_insert_text(txt); if (csh) mod.consume_shift(); }
        return;
    }

    if (st.tab == SolverTab::Nonlin) {
        if (key == K::F1) { st.nonlin_symbolic = !st.nonlin_symbolic; st.dirty = true; return; }
        if (key == K::F2) { st.nonlin_form.insert("="); st.dirty = true; return; }
        if (key == K::F3) { (void)st.nonlin_send_to_calc(); return; }
        if (key == K::F4) { st.nonlin_form.clear_active(); st.dirty = true; return; }
        if (key == K::F5 || key == K::Enter) { (void)st.nonlin_begin_solve(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = SolverExit::Home; return; }
        if (handleFormKey(st.nonlin_form, key, mod, 3U)) st.dirty = true;
        return;
    }

    if (st.ode_rk4_mode && st.ode_rk4_show) {
        if (key == K::Up && st.ode_rk4_scroll > 0) { --st.ode_rk4_scroll; st.dirty = true; }
        else if (key == K::Down) { ++st.ode_rk4_scroll; st.dirty = true; }
        else if (key == K::F1 || key == K::F6 || key == K::On || key == K::Esc) { st.ode_rk4_show = false; st.dirty = true; }
        else if (key == K::F3) { (void)st.ode_send_to_calc(); }
        return;
    }
    if (key == K::F1) { st.ode_rk4_mode = !st.ode_rk4_mode; st.ode_rk4_show = false; st.dirty = true; return; }
    if (!st.ode_rk4_mode) {
        if (key == K::F2) { st.ode_sym_form.insert("'"); st.dirty = true; return; }
        if (key == K::F3) { (void)st.ode_send_to_calc(); return; }
        if (key == K::F4) { st.ode_sym_form.clear_active(); st.dirty = true; return; }
        if (key == K::F5 || key == K::Enter) { (void)st.ode_begin_desolve(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = SolverExit::Home; return; }
        if (handleFormKey(st.ode_sym_form, key, mod, 3U)) st.dirty = true;
    } else {
        if (key == K::F4) { st.ode_rk4_form.clear_active(); st.dirty = true; return; }
        if (key == K::F5 || key == K::Enter) { (void)st.ode_run_rk4(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = SolverExit::Home; return; }
        if (handleFormKey(st.ode_rk4_form, key, mod, 6U)) st.dirty = true;
    }
}

void handleTouchTap(SolverState &st, int tx, int ty) noexcept {
    if (ty >= kTopY && ty < kTopY + kTopH) {
        for (int i = 0; i < 4; ++i) {
            if (tx >= g_tab_pills[i].x && tx < g_tab_pills[i].x + g_tab_pills[i].w) {
                st.open_tab(static_cast<SolverTab>(i));
                return;
            }
        }
        return;
    }
    if (st.tab == SolverTab::Poly && !st.poly_show_res && ty >= kContentY + 26 && ty < kSoftY) {
        const uint8_t idx = static_cast<uint8_t>(st.poly_form.scroll + (ty - (kContentY + 26)) / 24);
        if (idx < st.poly_form.count) { st.poly_form.set_focus(idx, 6U); st.dirty = true; }
    } else if (st.tab == SolverTab::Linear && !st.lin_show_res && ty >= kContentY + 24 && ty < kSoftY - 8) {
        const int gy0 = kContentY + 24;
        const int cw = (kW - 16) / (st.lin_n + 1);
        const int ch = (kSoftY - gy0 - 8) / st.lin_n;
        const int r = (ty - gy0) / ch;
        const int c = (tx - 8) / cw;
        if (r >= 0 && r < st.lin_n && c >= 0 && c <= st.lin_n) {
            st.lin_r = static_cast<uint8_t>(r);
            st.lin_c = static_cast<uint8_t>(c);
            st.dirty = true;
        }
    } else if (st.tab == SolverTab::Nonlin && ty >= kContentY + 26 && ty < kContentY + 100) {
        const uint8_t idx = static_cast<uint8_t>((ty - (kContentY + 26)) / 24);
        if (idx < 3U) { st.nonlin_form.set_focus(idx, 3U); st.dirty = true; }
    } else if (st.tab == SolverTab::Ode && !st.ode_rk4_show && ty >= kContentY + 24 && ty < kSoftY) {
        if (!st.ode_rk4_mode) {
            const uint8_t idx = static_cast<uint8_t>((ty - (kContentY + 26)) / 24);
            if (idx < 3U) { st.ode_sym_form.set_focus(idx, 3U); st.dirty = true; }
        } else {
            const uint8_t idx = static_cast<uint8_t>(st.ode_rk4_form.scroll + (ty - (kContentY + 24)) / 24);
            if (idx < 7U) { st.ode_rk4_form.set_focus(idx, 6U); st.dirty = true; }
        }
    }
}

}  // namespace

int RunPrimeSolver(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_SOLVER_HOME;
    SolverState *st = new (std::nothrow) SolverState();
    if (!st) return PRIME_SOLVER_HOME;

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};
    TouchTracker touch{};

    while (st->exit_state == SolverExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) {
            st->dirty = false;
            renderPrimeSolver(disp, *st, mod, touch.pressed_softkey);
        }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = SolverExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = SolverExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = SolverExit::Shutdown; break; }

        flint::pal::KeyEvent kev{};
        while (st->exit_state == SolverExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, kev.key, mod, flint::pal::os::ticks_ms());
        }
        flint::pal::TouchEvent tev{};
        while (st->exit_state == SolverExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                touch.reset(); touch.active = true;
                touch.start_x = tev.x; touch.start_y = tev.y;
                const int sk = PrimeDisplay::hitTestSoftkey(tev.x, tev.y);
                if (sk >= 0) { touch.pressed_softkey = sk; st->dirty = true; }
            } else if (tev.kind == flint::pal::TouchKind::Up) {
                const int sk = touch.pressed_softkey;
                touch.reset();
                if (sk >= 0) {
                    st->dirty = true;
                    if (PrimeDisplay::hitTestSoftkey(tev.x, tev.y) == sk) {
                        static constexpr flint::pal::Key kSk[6] = {
                            flint::pal::Key::F1, flint::pal::Key::F2, flint::pal::Key::F3,
                            flint::pal::Key::F4, flint::pal::Key::F5, flint::pal::Key::F6,
                        };
                        dispatchKey(*st, kSk[sk], mod, flint::pal::os::ticks_ms());
                    }
                } else {
                    handleTouchTap(*st, tev.x, tev.y);
                }
            }
        }
        flint::pal::os::sleep_ms(st->is_cas_busy() ? 20U : 16U);
    }

    const SolverExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;
    if (ex == SolverExit::Shutdown) return PRIME_SOLVER_SHUTDOWN;
    if (ex == SolverExit::Handoff)  return PRIME_SOLVER_HANDOFF;
    return PRIME_SOLVER_HOME;
}
