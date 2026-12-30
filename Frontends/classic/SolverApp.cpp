/**
 * @file Frontends/classic/SolverApp.cpp
 * @brief Classic 256x127 / 131x64 frontend for standalone Solver App.
 */

#include "SolverApp.h"
#include "SolverState.hpp"
#include "UICore.h"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/caps.hpp"
#include "pal/input.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "services/AppHandoff.hpp"
#include "services/RemoteCalc.hpp"
#include "ui/KeyText.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void UI_OOM(void);

namespace {

using namespace flint::solver;
using flint::ee::cplx_deg;
using flint::ee::cplx_mag;
using flint::ee::format_polar;
using flint::ee::format_rect;

static constexpr bool kIsMono1 =
    (flint::pal::caps().display.format == flint::pal::PixelFormat::Mono1bpp);
static constexpr bool kCompact = flint::pal::caps().display.compact;

enum {
    kTopH  = UI_TOPBAR_H,
    kBodyY = UI_CONTENT_Y,
    kSoftY = UI_SOFTKEY_Y,
    kSoftH = UI_SOFTKEY_H,
    kBodyH = kSoftY - kBodyY,
    kW     = LCD_PIX_W,
};

void drawSoftkeys(UI_Display *d,
                  const char *s0, const char *s1, const char *s2,
                  const char *s3, const char *s4, const char *s5,
                  int active = -1) noexcept {
    const char *lbl[6] = {s0, s1, s2, s3, s4, s5};
    d->draw_rect(0, kSoftY, kW, kSoftH, -1, UI_COL_SURFACE);
    d->draw_hline(0, kW - 1, kSoftY, UI_COL_BORDER);
    for (int i = 0; i < 6; ++i) {
        const int x0 = (i * kW) / 6;
        const int x1 = ((i + 1) * kW) / 6;
        const int w = x1 - x0;
        const bool sel = (i == active);
        if (sel) d->draw_rect(x0 + 1, kSoftY + 1, w - 2, kSoftH - 2, -1, UI_COL_INK);
        if (i > 0) d->draw_vline(x0, kSoftY + 1, kSoftY + kSoftH - 1, UI_COL_BORDER);
        if (lbl[i] && lbl[i][0]) {
            const bool zh = UI_Display::hasNonAscii(lbl[i]) && !kCompact;
            const uint8_t fs = zh ? 12 : 8;
            const int ty = kSoftY + ((kSoftH - fs) > 0 ? (kSoftH - fs) / 2 : 0) + (zh ? 0 : 1);
            d->setClip(x0 + 1, kSoftY + 1, x1 - 2, kSoftY + kSoftH - 1);
            d->draw_text_centered(x0 + 1, ty, w - 2, fs, sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl[i]);
            d->resetClip();
        }
    }
}

void drawTopBar(UI_Display *d, const SolverState &st, const flint::input::StickyModifier &mod) noexcept {
    d->draw_rect(0, 0, kW, kTopH, -1, UI_COL_INK);
    const int ty = kCompact ? 0 : 3;
    d->draw_text_raw(kCompact ? 2 : 4, ty, 8, UI_COL_WHITE, -1, "SLV");
    const bool zh = st.chinese && !kCompact;
    int tx = kCompact ? 22 : 28;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<SolverTab>(i);
        const char *lbl = SolverState::tab_label(t, zh);
        const uint8_t fs = (zh && UI_Display::hasNonAscii(lbl)) ? 12 : 8;
        const int lw = d->measure_text_px(lbl, fs) + (kCompact ? 3 : 6);
        const bool cur = (st.tab == t);
        if (cur) {
            d->draw_rect(tx, 1, lw, kTopH - 2, -1, UI_COL_WHITE);
            d->draw_text_raw(tx + (kCompact ? 1 : 3), (fs == 12) ? 1 : ty, fs, UI_COL_INK, -1, lbl);
        } else {
            d->draw_text_raw(tx + (kCompact ? 1 : 3), (fs == 12) ? 1 : ty, fs,
                             kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, lbl);
        }
        tx += lw + 1;
    }
    char rbuf[16]{};
    if (st.is_cas_busy()) snprintf(rbuf, sizeof(rbuf), "CAS..");
    else if (mod.has_shift()) snprintf(rbuf, sizeof(rbuf), "SH");
    else if (mod.has_alpha()) snprintf(rbuf, sizeof(rbuf), "%s", mod.alpha() == flint::input::AlphaMode::Upper ? "AZ" : "az");
    if (rbuf[0]) d->draw_text_raw(kW - d->measure_text_px(rbuf, 8) - 3, ty, 8, UI_COL_WHITE, -1, rbuf);
}

template <size_t N, size_t Cap>
void drawFormRows(UI_Display *d, const flint::ui::FormState<N, Cap> &form,
                  const char *const *labels, int y0, int max_rows, int lbl_w) noexcept {
    const int row_h = kCompact ? 11 : 14;
    const int val_x = lbl_w + 4;
    const int val_w = kW - val_x - 3;
    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);
        d->draw_text_clipped(3, y + (kCompact ? 1 : 3), lbl_w, 8, UI_COL_INK, -1, labels[idx]);
        d->draw_rect(val_x, y, val_w, row_h - 1, foc ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);
        const char *txt = form.field(idx);
        const int vis_c = (val_w - 6) / 6;
        int off = (foc && form.cursor > vis_c) ? (form.cursor - vis_c) : 0;
        d->setClip(val_x + 2, y + 1, val_x + val_w - 3, y + row_h - 2);
        d->draw_text_clipped(val_x + 3, y + (kCompact ? 1 : 3), val_w - 6, 8, UI_COL_INK, -1, txt + off);
        if (foc) {
            const int cx = val_x + 3 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 2 && cx <= val_x + val_w - 3) d->draw_vline(cx, y + 1, y + row_h - 3, UI_COL_INK);
        }
        d->resetClip();
    }
}

void drawPoly(UI_Display *d, SolverState &st) noexcept {
    const bool zh = st.chinese;
    char hdr[48];
    snprintf(hdr, sizeof(hdr), zh ? "多项式求根 (阶数 %u): sum a_k*s^k = 0"
                                  : "Poly Roots (deg %u): a_n*s^n + ... = 0",
             static_cast<unsigned>(st.poly_deg));
    d->draw_text_clipped(4, kBodyY + 1, kW - 8,
                         (zh && !kCompact && UI_Display::hasNonAscii(hdr)) ? 12 : 8, UI_COL_INK, -1, hdr);

    if (st.poly_show_res) {
        const int row_h = kCompact ? 10 : 12;
        const int y0 = kBodyY + (kCompact ? 11 : 15);
        const int vis = (kSoftY - y0) / row_h;
        if (st.poly_res_scroll > st.poly_n_roots - vis) {
            st.poly_res_scroll = (st.poly_n_roots > vis) ? (st.poly_n_roots - vis) : 0;
        }
        if (st.poly_res_scroll < 0) st.poly_res_scroll = 0;

        char line[64];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.poly_res_scroll + r;
            if (idx >= st.poly_n_roots) break;
            const SysCplx z = st.poly_roots[idx];
            if (st.poly_polar) {
                snprintf(line, sizeof(line), "r%d = %.4g < %.1fd",
                         idx + 1, hypot(z.re, z.im), atan2(z.im, z.re) * (180.0 / 3.14159265358979323846));
            } else if (fabs(z.im) < 1e-8) {
                snprintf(line, sizeof(line), "r%d = %.6g", idx + 1, z.re);
            } else {
                const double wn = hypot(z.re, z.im);
                const double zeta = (wn > 1e-12) ? (-z.re / wn) : 0.0;
                snprintf(line, sizeof(line), "r%d = %.4g%+.4gj (z=%.2f)", idx + 1, z.re, z.im, zeta);
            }
            d->draw_text_clipped(4, y0 + r * row_h, kW - 8, 8, UI_COL_INK, -1, line);
        }
        drawSoftkeys(d, zh ? "系数" : "Edit", st.poly_polar ? "Rect" : "Pol",
                     "->Calc", "Bode", "", zh ? "返回" : "Back", 0);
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
    const int y0 = kBodyY + (kCompact ? 11 : 15);
    const int max_rows = (kSoftY - y0) / (kCompact ? 11 : 14);
    st.poly_form.ensure_visible(static_cast<uint8_t>(max_rows > 0 ? max_rows : 1));
    drawFormRows(d, st.poly_form, labels, y0, max_rows > 0 ? max_rows : 1, kCompact ? 22 : 30);

    char dbtn[12];
    snprintf(dbtn, sizeof(dbtn), "Deg:%u", static_cast<unsigned>(st.poly_deg));
    drawSoftkeys(d, dbtn, zh ? "清空" : "Clr", "", "", zh ? "求根" : "Solve", zh ? "主页" : "Home", 4);
}

void drawLinear(UI_Display *d, SolverState &st) noexcept {
    const bool zh = st.chinese;
    if (st.lin_show_res) {
        char hdr[48];
        if (st.lin_ok) {
            char ds[28];
            format_rect(st.lin_det, ds, sizeof(ds));
            snprintf(hdr, sizeof(hdr), "Ax=b (%ux%u) det=%s",
                     static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n), ds);
        } else {
            snprintf(hdr, sizeof(hdr), zh ? "矩阵奇异 (det = 0)" : "Singular (det = 0)");
        }
        d->draw_text_clipped(4, kBodyY + 2, kW - 8, 8, UI_COL_INK, -1, hdr);

        if (st.lin_ok) {
            const int row_h = kCompact ? 10 : 14;
            const int y0 = kBodyY + 13;
            const int vis = (kSoftY - y0) / row_h;
            if (st.lin_res_scroll > st.lin_n - vis) st.lin_res_scroll = (st.lin_n > vis) ? (st.lin_n - vis) : 0;
            if (st.lin_res_scroll < 0) st.lin_res_scroll = 0;
            char line[64], val[36];
            for (int r = 0; r < vis; ++r) {
                const int idx = st.lin_res_scroll + r;
                if (idx >= st.lin_n) break;
                if (st.lin_polar) format_polar(st.lin_x[idx], val, sizeof(val));
                else              format_rect(st.lin_x[idx], val, sizeof(val));
                snprintf(line, sizeof(line), "x%d = %s", idx + 1, val);
                d->draw_text_clipped(4, y0 + r * row_h, kW - 8, 8, UI_COL_INK, -1, line);
            }
        }
        drawSoftkeys(d, zh ? "矩阵" : "Edit", st.lin_polar ? "Rect" : "Polar",
                     "->Calc", "", "", zh ? "返回" : "Back", 0);
        return;
    }

    // Augmented matrix grid A | b (supports complex phasors 50+20j, 12<30)
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "A*x=b (%ux%u) [%u,%s]: %s_",
             static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n),
             static_cast<unsigned>(st.lin_r + 1U),
             (st.lin_c == st.lin_n) ? "b" : "a",
             st.lin_cells[st.lin_r][st.lin_c]);
    d->draw_text_clipped(3, kBodyY + 1, kW - 6, 8, UI_COL_INK, -1, hdr);

    const int gy0 = kBodyY + 11;
    const int cols_total = st.lin_n + 1;
    const int cw = (kW - 6) / cols_total;
    const int ch = (kSoftY - gy0 - 2) / st.lin_n;
    for (int r = 0; r < st.lin_n; ++r) {
        for (int c = 0; c <= st.lin_n; ++c) {
            const int x = 3 + c * cw;
            const int y = gy0 + r * ch;
            const bool sel = (r == st.lin_r && c == st.lin_c);
            d->draw_rect(x, y, cw - 1, ch - 1,
                         sel ? UI_COL_INK : UI_COL_BORDER,
                         sel ? UI_COL_INK : (c == st.lin_n ? UI_COL_SURFACE : UI_COL_WHITE));
            d->setClip(x + 1, y + 1, x + cw - 3, y + ch - 2);
            d->draw_text_clipped(x + 2, y + (ch - 8) / 2, cw - 4, 8,
                                 sel ? UI_COL_WHITE : UI_COL_INK, -1, st.lin_cells[r][c]);
            d->resetClip();
        }
    }
    char sz[10];
    snprintf(sz, sizeof(sz), "%ux%u", static_cast<unsigned>(st.lin_n), static_cast<unsigned>(st.lin_n));
    drawSoftkeys(d, sz, "j / <", zh ? "清空" : "Clr", "", zh ? "求解" : "Solve", zh ? "主页" : "Home", 4);
}

void drawNonlin(UI_Display *d, SolverState &st) noexcept {
    const bool zh = st.chinese;
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1,
                         st.nonlin_symbolic ? "solve(Eq, Var) [Symbolic]" : "fsolve(Eq, Var=Guess) [Numeric]");
    const char *labels[3] = {"Eq", "Var", "x0"};
    const int y0 = kBodyY + 12;
    const int vis = kCompact ? 2 : 3;
    st.nonlin_form.ensure_visible(static_cast<uint8_t>(vis));
    drawFormRows(d, st.nonlin_form, labels, y0, vis, kCompact ? 22 : 28);

    const int ry = y0 + vis * (kCompact ? 11 : 14) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        d->draw_text_clipped(5, ry + 3, kW - 10, 8, UI_COL_INK, -1,
                             st.nonlin_out[0] ? st.nonlin_out : "ENTER / F5: Solve");
    }
    drawSoftkeys(d, st.nonlin_symbolic ? "Symb" : "Num", "=", "->Calc",
                 zh ? "清空" : "Clr", zh ? "求解" : "Solve", zh ? "主页" : "Home", 4);
}

void drawOde(UI_Display *d, SolverState &st) noexcept {
    const bool zh = st.chinese;
    if (!st.ode_rk4_mode) {
        d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, "ODE Symbolic: desolve([ODE, IC], t, y)");
        const char *labels[3] = {"ODE", "IC", "Var"};
        const int vis = kCompact ? 2 : 3;
        st.ode_sym_form.ensure_visible(static_cast<uint8_t>(vis));
        drawFormRows(d, st.ode_sym_form, labels, kBodyY + 12, vis, kCompact ? 24 : 28);
        const int ry = kBodyY + 12 + vis * (kCompact ? 11 : 14) + 2;
        const int rh = kSoftY - ry - 1;
        if (rh >= 12) {
            d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
            const char *out = st.ode_sym_out[0] ? st.ode_sym_out : "y'+10*y=5, y(0)=0";
            d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, out);
            if (rh >= 22 && strlen(out) > 38U) {
                d->draw_text_clipped(5, ry + 11, kW - 10, 8, UI_COL_INK, -1, out + 38U);
            }
        }
        drawSoftkeys(d, "RK4", "'", "->Calc", zh ? "清空" : "Clr", zh ? "求解" : "Solve", zh ? "主页" : "Home", 4);
        return;
    }

    if (st.ode_rk4_show) {
        d->draw_text_raw(4, kBodyY + 1, 8, UI_COL_INK, -1, "RK4:  t        y(t)       y'(t)");
        const int y0 = kBodyY + 11;
        const int row_h = kCompact ? 9 : 11;
        const int vis = (kSoftY - y0) / row_h;
        if (st.ode_rk4_scroll > st.ode_rk4_count - vis) {
            st.ode_rk4_scroll = (st.ode_rk4_count > vis) ? (st.ode_rk4_count - vis) : 0;
        }
        if (st.ode_rk4_scroll < 0) st.ode_rk4_scroll = 0;
        char line[56];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.ode_rk4_scroll + r;
            if (idx >= st.ode_rk4_count) break;
            const Rk4Point &pt = st.ode_rk4_pts[idx];
            snprintf(line, sizeof(line), "%-7.3g %-10.4g %-10.4g", pt.t, pt.y, pt.dy);
            d->draw_text_clipped(4, y0 + r * row_h, kW - 8, 8, UI_COL_INK, -1, line);
        }
        drawSoftkeys(d, zh ? "参数" : "Edit", "", "->Calc", "", "", zh ? "返回" : "Back", 0);
        return;
    }

    d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, "RK4: a*y'' + b*y' + c*y = u");
    const char *labels[7] = {"a", "b", "c", "u", "y(0)", "y'(0)", "h"};
    const int y0 = kBodyY + 12;
    const int vis = (kSoftY - y0) / (kCompact ? 11 : 14);
    st.ode_rk4_form.ensure_visible(static_cast<uint8_t>(vis > 0 ? vis : 1));
    drawFormRows(d, st.ode_rk4_form, labels, y0, vis > 0 ? vis : 1, kCompact ? 26 : 34);
    drawSoftkeys(d, "Symb", "", "", zh ? "清空" : "Clr", zh ? "计算" : "Run", zh ? "主页" : "Home", 4);
}

void drawToast(UI_Display *d, const SolverState &st) noexcept {
    if (st.toast[0] == '\0') return;
    const int tw = d->measure_text_px(st.toast, 8) + 10;
    const int bw = (tw < kW - 12) ? tw : (kW - 12);
    const int bx = (kW - bw) / 2;
    const int by = kSoftY - 15;
    d->draw_round_rect(bx, by, bw, 12, UI_COL_INK, UI_COL_INK);
    d->draw_text_centered(bx + 2, by + 2, bw - 4, 8, UI_COL_WHITE, -1, st.toast);
}

void renderSolver(UI_Display *d, SolverState &st, const flint::input::StickyModifier &mod) noexcept {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case SolverTab::Poly:   drawPoly(d, st);   break;
    case SolverTab::Linear: drawLinear(d, st); break;
    case SolverTab::Nonlin: drawNonlin(d, st); break;
    case SolverTab::Ode:    drawOde(d, st);    break;
    default: break;
    }
    if (st.tab_picker_open) {
        const int mw = kCompact ? (kW - 10) : 204;
        const int mh = kCompact ? 38 : 50;
        const int mx = (kW - mw) / 2;
        const int my = (LCD_PIX_H - mh) / 2;
        d->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        d->draw_rect(mx + 1, my + 1, mw - 2, 11, -1, UI_COL_INK);
        d->draw_text_centered(mx + 2, my + 2, mw - 4, 8, UI_COL_WHITE, -1, "Solver Views (1-4)");
        const int cw = (mw - 10) / 4;
        for (int i = 0; i < 4; ++i) {
            const int cx = mx + 4 + i * cw;
            const bool sel = (st.tab_picker_sel == static_cast<uint8_t>(i));
            d->draw_round_rect(cx, my + 15, cw - 2, mh - 19, sel ? UI_COL_INK : UI_COL_BORDER,
                               sel ? UI_COL_INK : UI_COL_SURFACE);
            d->draw_text_centered(cx + 1, my + mh - 16, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1,
                                  SolverState::tab_label(static_cast<SolverTab>(i), false));
        }
    }
    drawToast(d, st);
    d->endFrame();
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
    if (txt) {
        form.insert(txt);
        if (csh) mod.consume_shift();
        return true;
    }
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

    if (st.tab_picker_open) {
        if (key == K::Views || key == K::Esc || key == K::On || key == K::F6) { st.tab_picker_open = false; st.dirty = true; return; }
        if (key == K::Left && st.tab_picker_sel > 0U) { --st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Right && st.tab_picker_sel < 3U) { ++st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Enter || key == K::F1) { st.open_tab(static_cast<SolverTab>(st.tab_picker_sel)); return; }
        const int d = flint::ui::key_to_digit(key);
        if (d >= 1 && d <= 4) { st.open_tab(static_cast<SolverTab>(d - 1)); return; }
        return;
    }

    if (key == K::Views) { st.tab_picker_open = true; st.tab_picker_sel = static_cast<uint8_t>(st.tab); st.dirty = true; return; }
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
        if (handleFormKey(st.poly_form, key, mod, 5U)) st.dirty = true;
        return;
    }

    if (st.tab == SolverTab::Linear) {
        if (st.lin_show_res) {
            if (key == K::Up && st.lin_res_scroll > 0) { --st.lin_res_scroll; st.dirty = true; }
            else if (key == K::Down) { ++st.lin_res_scroll; st.dirty = true; }
            else if (key == K::F1 || key == K::F6 || key == K::On || key == K::Esc) { st.lin_show_res = false; st.dirty = true; }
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
        case K::F5:
        case K::Enter: (void)st.lin_solve(now_ms); return;
        case K::F6:
        case K::On:
        case K::Esc: st.exit_state = SolverExit::Home; return;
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

    // Tab 3: ODE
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
        if (handleFormKey(st.ode_rk4_form, key, mod, 5U)) st.dirty = true;
    }
}

}  // namespace

int RunSolverApp(UI_Display *disp) {
    if (!disp || !disp->hasBuffer()) return SOLVER_APP_HOME;
    SolverState *st = new (std::nothrow) SolverState();
    if (!st) { UI_OOM(); return SOLVER_APP_HOME; }

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};

    while (st->exit_state == SolverExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) {
            st->dirty = false;
            renderSolver(disp, *st, mod);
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

        flint::pal::KeyEvent ev{};
        while (st->exit_state == SolverExit::Running && flint::pal::input::pop_event(ev)) {
            if (!ev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, ev.key, mod, flint::pal::os::ticks_ms());
        }
        flint::pal::os::sleep_ms(st->is_cas_busy() ? 20U : 16U);
    }

    const SolverExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;
    if (ex == SolverExit::Shutdown) return SOLVER_APP_SHUTDOWN;
    if (ex == SolverExit::Handoff)  return SOLVER_APP_HANDOFF;
    return SOLVER_APP_HOME;
}
