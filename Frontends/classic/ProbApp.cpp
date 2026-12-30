/**
 * @file Frontends/classic/ProbApp.cpp
 * @brief Classic 256x127 / 131x64 frontend for standalone Prob App.
 */

#include "ProbApp.h"
#include "ProbState.hpp"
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

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void UI_OOM(void);

namespace {

using namespace flint::prob;
using flint::ui::GridMenuState;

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

void drawTopBar(UI_Display *d, const ProbState &st, const flint::input::StickyModifier &mod) noexcept {
    d->draw_rect(0, 0, kW, kTopH, -1, UI_COL_INK);
    const int ty = kCompact ? 0 : 3;
    d->draw_text_raw(kCompact ? 2 : 4, ty, 8, UI_COL_WHITE, -1, "PRB");
    const bool zh = st.chinese && !kCompact;
    int tx = kCompact ? 22 : 28;
    for (int i = 0; i < 3; ++i) {
        const auto t = static_cast<ProbTab>(i);
        const char *lbl = ProbState::tab_label(t, zh);
        const uint8_t fs = (zh && UI_Display::hasNonAscii(lbl)) ? 12 : 8;
        const int lw = d->measure_text_px(lbl, fs) + (kCompact ? 4 : 8);
        const bool cur = (st.tab == t);
        if (cur) {
            d->draw_rect(tx, 1, lw, kTopH - 2, -1, UI_COL_WHITE);
            d->draw_text_raw(tx + (kCompact ? 2 : 4), (fs == 12) ? 1 : ty, fs, UI_COL_INK, -1, lbl);
        } else {
            d->draw_text_raw(tx + (kCompact ? 2 : 4), (fs == 12) ? 1 : ty, fs,
                             kIsMono1 ? UI_COL_WHITE : UI_COL_SURFACE, -1, lbl);
        }
        tx += lw + 2;
    }
    if (mod.has_shift()) d->draw_text_raw(kW - 16, ty, 8, UI_COL_WHITE, -1, "SH");
}

template <size_t N, size_t Cap>
void drawFormRows(UI_Display *d, const flint::ui::FormState<N, Cap> &form,
                  const char *const *labels, int y0, int max_rows, int lbl_w) noexcept {
    const int row_h = kCompact ? 11 : 13;
    const int val_x = lbl_w + 4;
    const int val_w = kW - val_x - 3;
    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);
        d->draw_text_clipped(3, y + (kCompact ? 1 : 2), lbl_w, 8, UI_COL_INK, -1, labels[idx]);
        d->draw_rect(val_x, y, val_w, row_h - 1, foc ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);
        const char *txt = form.field(idx);
        const int vis_c = (val_w - 6) / 6;
        int off = (foc && form.cursor > vis_c) ? (form.cursor - vis_c) : 0;
        d->setClip(val_x + 2, y + 1, val_x + val_w - 3, y + row_h - 2);
        d->draw_text_clipped(val_x + 3, y + (kCompact ? 1 : 2), val_w - 6, 8, UI_COL_INK, -1, txt + off);
        if (foc) {
            const int cx = val_x + 3 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 2 && cx <= val_x + val_w - 3) d->draw_vline(cx, y + 1, y + row_h - 3, UI_COL_INK);
        }
        d->resetClip();
    }
}

void distFieldLabels(DistKind k, bool inv, const char *out[3]) noexcept {
    switch (k) {
    case DistKind::Normal:   out[0] = "mu"; out[1] = "sig"; out[2] = inv ? "p" : "x"; break;
    case DistKind::StudentT: out[0] = "df"; out[1] = inv ? "p" : "t"; break;
    case DistKind::ChiSq:    out[0] = "df"; out[1] = inv ? "p" : "x"; break;
    case DistKind::FDist:    out[0] = "d1"; out[1] = "d2";  out[2] = inv ? "p" : "x"; break;
    case DistKind::Binomial: out[0] = "n";  out[1] = "p";   out[2] = inv ? "P" : "k"; break;
    case DistKind::Poisson:  out[0] = "lam"; out[1] = inv ? "P" : "k"; break;
    case DistKind::Expon:    out[0] = "lam"; out[1] = inv ? "p" : "x"; break;
    case DistKind::Uniform:  out[0] = "a";  out[1] = "b";   out[2] = inv ? "p" : "x"; break;
    case DistKind::Geom:     out[0] = "p";  out[1] = inv ? "P" : "k"; break;
    default: break;
    }
}

void drawDist(UI_Display *d, ProbState &st) noexcept {
    const bool zh = st.chinese;
    if (st.d_picking) {
        const int pad = kCompact ? 1 : 3;
        const int cw = (kW - pad * 4) / 3;
        const int ch = (kBodyH - pad * 4) / 3;
        for (uint8_t idx = 0U; idx < 9U; ++idx) {
            const int x = pad + (idx % 3) * (cw + pad);
            const int y = kBodyY + pad + (idx / 3) * (ch + pad);
            const bool sel = (idx == st.d_grid.sel);
            d->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER, sel ? UI_COL_INK : UI_COL_WHITE);
            char num[3] = {static_cast<char>('1' + idx), '\0', '\0'};
            d->draw_text_raw(x + 2, y + 2, 8, sel ? UI_COL_WHITE : UI_COL_MUTED, -1, num);
            const char *lbl = ProbState::dist_label(idx, zh && !kCompact);
            const uint8_t fs = (UI_Display::hasNonAscii(lbl) && !kCompact) ? 12 : 8;
            d->setClip(x + 2, y + 1, x + cw - 3, y + ch - 2);
            d->draw_text_centered(x + 2, y + (ch - fs) / 2 + 2, cw - 4, fs, sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl);
            d->resetClip();
        }
        drawSoftkeys(d, zh ? "打开" : "Open", "", "", "", zh ? "切换" : "Tabs", zh ? "主页" : "Home", 0);
        return;
    }

    char hdr[48];
    snprintf(hdr, sizeof(hdr), "%s [%s]",
             ProbState::dist_label(static_cast<int>(st.d_kind), zh && !kCompact),
             st.d_inverse ? "Inv(p)" : "CDF(x)");
    const uint8_t hfs = (UI_Display::hasNonAscii(hdr) && !kCompact) ? 12 : 8;
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, hfs, UI_COL_INK, -1, hdr);

    const char *labels[3]{};
    distFieldLabels(st.d_kind, st.d_inverse, labels);
    const int fy = kBodyY + (kCompact ? 10 : 14);
    const int vis = kCompact ? 2 : 3;
    st.d_form.ensure_visible(static_cast<uint8_t>(vis));
    drawFormRows(d, st.d_form, labels, fy, vis, 26);

    const int rows_drawn = (st.d_form.count < vis) ? st.d_form.count : vis;
    const int ry = fy + rows_drawn * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{}, l3[64]{};
        if (st.d_res.valid) {
            if (!st.d_inverse) {
                snprintf(l1, sizeof(l1), "PDF=%.6g  CDF=%.6g", st.d_res.pdf, st.d_res.cdf);
                if (st.d_kind == DistKind::Normal) {
                    snprintf(l2, sizeof(l2), "Q(z)=%.6g  2-tail=%.5g", st.d_res.upper, 2.0 * fmin(st.d_res.cdf, st.d_res.upper));
                } else {
                    snprintf(l2, sizeof(l2), "P(X>x)=%.6g", st.d_res.upper);
                }
            } else {
                if (st.d_kind == DistKind::Normal) {
                    snprintf(l1, sizeof(l1), "F^-1(p) = %.6g", st.d_res.inv_x);
                    snprintf(l2, sizeof(l2), "Q^-1(p) = %.6g", st.d_res.q_inv);
                } else {
                    snprintf(l1, sizeof(l1), "Quantile x_p = %.6g", st.d_res.inv_x);
                }
            }
            if (isfinite(st.d_res.stddev)) snprintf(l3, sizeof(l3), "mu=%.4g  std=%.4g", st.d_res.mean, st.d_res.stddev);
            else if (isfinite(st.d_res.mean)) snprintf(l3, sizeof(l3), "mu=%.4g", st.d_res.mean);
        } else {
            snprintf(l1, sizeof(l1), st.d_inverse ? "Enter 0 < p < 1" : "Check distribution params");
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 21 && l2[0]) d->draw_text_clipped(5, ry + 11, kW - 10, 8, UI_COL_TEXT, -1, l2);
        if (rh >= 30 && l3[0]) d->draw_text_clipped(5, ry + 20, kW - 10, 8, UI_COL_MUTED, -1, l3);
    }
    drawSoftkeys(d, zh ? "分布" : "List", st.d_inverse ? "CDF" : "Inv", "->Calc",
                 zh ? "清空" : "Clr", "", zh ? "返回" : "Back");
}

void drawTest(UI_Display *d, ProbState &st) noexcept {
    const bool zh = st.chinese;
    const char *hdr = ProbState::test_label(st.t_kind, zh && !kCompact);
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, (UI_Display::hasNonAscii(hdr) && !kCompact) ? 12 : 8, UI_COL_INK, -1, hdr);

    const char *labels[6]{};
    switch (st.t_kind) {
    case HypTestKind::ZTest1:   labels[0]="xbar"; labels[1]="mu0"; labels[2]="sig"; labels[3]="n"; labels[4]="alp"; break;
    case HypTestKind::TTest1:   labels[0]="xbar"; labels[1]="mu0"; labels[2]="s";   labels[3]="n"; labels[4]="alp"; break;
    case HypTestKind::WelchT2:  labels[0]="x1"; labels[1]="s1"; labels[2]="n1"; labels[3]="x2"; labels[4]="s2"; labels[5]="n2"; break;
    case HypTestKind::PropZ1:   labels[0]="k"; labels[1]="n"; labels[2]="p0"; labels[3]="alp"; break;
    case HypTestKind::ChiSqVar: labels[0]="s"; labels[1]="sig0"; labels[2]="n"; labels[3]="alp"; break;
    default: break;
    }
    const int fy = kBodyY + (kCompact ? 10 : 14);
    const int vis = kCompact ? 2 : 3;
    st.t_form.ensure_visible(static_cast<uint8_t>(vis));
    drawFormRows(d, st.t_form, labels, fy, vis, 30);

    const int ry = fy + vis * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{};
        if (st.t_res.valid) {
            if (st.t_res.df > 0.0) {
                snprintf(l1, sizeof(l1), "%s=%.4g df=%.3g p2=%.4g %s",
                         st.t_res.stat_name, st.t_res.stat, st.t_res.df, st.t_res.p_two,
                         st.t_res.reject ? "[Rej]" : "[Acc]");
            } else {
                snprintf(l1, sizeof(l1), "%s=%.4g p2=%.4g p1=%.4g %s",
                         st.t_res.stat_name, st.t_res.stat, st.t_res.p_two, st.t_res.p_one,
                         st.t_res.reject ? "[Rej]" : "[Acc]");
            }
            if (st.t_res.has_ci) snprintf(l2, sizeof(l2), "CI: [%.4g, %.4g]", st.t_res.ci_lo, st.t_res.ci_hi);
        } else {
            snprintf(l1, sizeof(l1), "Check test parameters");
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 21 && l2[0]) d->draw_text_clipped(5, ry + 12, kW - 10, 8, UI_COL_TEXT, -1, l2);
    }
    drawSoftkeys(d, zh ? "检验" : "Test", "", "->Calc", zh ? "清空" : "Clr", "", zh ? "主页" : "Home");
}

void drawStats(UI_Display *d, ProbState &st) noexcept {
    const bool zh = st.chinese;
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, 8, UI_COL_INK, -1, "Comma-separated X (and optional Y):");
    const char *labels[2] = {"X", "Y"};
    drawFormRows(d, st.s_form, labels, kBodyY + 12, 2, 16);

    const int ry = kBodyY + 12 + 2 * (kCompact ? 11 : 13) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 12) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{}, l3[64]{};
        if (st.s_res.valid) {
            snprintf(l1, sizeof(l1), "n=%d mean=%.5g s=%.4g sig=%.4g",
                     st.s_res.n, st.s_res.mean_x, st.s_res.s_x, st.s_res.pop_x);
            snprintf(l2, sizeof(l2), "min=%.4g med=%.4g max=%.4g",
                     st.s_res.min_x, st.s_res.med_x, st.s_res.max_x);
            if (st.s_res.has_xy) {
                snprintf(l3, sizeof(l3), "y=%.4gx%+.4g  r=%.4f R2=%.4f",
                         st.s_res.reg_a, st.s_res.reg_b, st.s_res.corr_r, st.s_res.r2);
            } else {
                snprintf(l3, sizeof(l3), "Q1=%.4g  Q3=%.4g", st.s_res.q1_x, st.s_res.q3_x);
            }
        } else {
            snprintf(l1, sizeof(l1), "Ex: 10.1,10.3,9.9,10.2");
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 21 && l2[0]) d->draw_text_clipped(5, ry + 12, kW - 10, 8, UI_COL_TEXT, -1, l2);
        if (rh >= 31 && l3[0]) d->draw_text_clipped(5, ry + 22, kW - 10, 8, UI_COL_MUTED, -1, l3);
    }
    drawSoftkeys(d, ",", "", "->Calc", zh ? "清空" : "Clr", "", zh ? "主页" : "Home");
}

void renderProb(UI_Display *d, ProbState &st, const flint::input::StickyModifier &mod) noexcept {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case ProbTab::Dist:  drawDist(d, st);  break;
    case ProbTab::Test:  drawTest(d, st);  break;
    case ProbTab::Stats: drawStats(d, st); break;
    default: break;
    }
    if (st.tab_picker_open) {
        const int mw = kCompact ? (kW - 10) : 180;
        const int mh = 46;
        const int mx = (kW - mw) / 2, my = (LCD_PIX_H - mh) / 2;
        d->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        d->draw_rect(mx + 1, my + 1, mw - 2, 11, -1, UI_COL_INK);
        d->draw_text_centered(mx + 2, my + 2, mw - 4, 8, UI_COL_WHITE, -1, "Prob Views (1-3)");
        const int cw = (mw - 8) / 3;
        for (int i = 0; i < 3; ++i) {
            const int cx = mx + 3 + i * cw;
            const bool sel = (st.tab_picker_sel == static_cast<uint8_t>(i));
            d->draw_round_rect(cx, my + 15, cw - 2, mh - 18, sel ? UI_COL_INK : UI_COL_BORDER,
                               sel ? UI_COL_INK : UI_COL_SURFACE);
            d->draw_text_centered(cx + 1, my + mh - 16, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1,
                                  ProbState::tab_label(static_cast<ProbTab>(i), false));
        }
    }
    d->endFrame();
}

template <size_t N, size_t Cap>
bool handleFormKey(flint::ui::FormState<N, Cap> &form, flint::pal::Key key,
                   flint::input::StickyModifier &mod, uint8_t vis_rows, bool &edited) noexcept {
    using K = flint::pal::Key;
    edited = false;
    switch (key) {
    case K::Up:        return form.focus_up(vis_rows);
    case K::Down:      return form.focus_down(vis_rows);
    case K::Left:      return form.cursor_left();
    case K::Right:     return form.cursor_right();
    case K::Backspace: edited = form.backspace(); return true;
    default: break;
    }
    char scratch[4]{};
    bool csh = false;
    const char *txt = flint::ui::key_to_form_text(key, mod, scratch, &csh);
    if (txt) { edited = form.insert(txt); if (csh) mod.consume_shift(); return true; }
    return false;
}

void dispatchKey(ProbState &st, flint::pal::Key key, flint::input::StickyModifier &mod) noexcept {
    using K = flint::pal::Key;
    if (key == K::Shift) { mod.toggle_primary_shift(); st.dirty = true; return; }
    if (key == K::Alpha) { mod.cycle_alpha(); st.dirty = true; return; }
    const bool sh = mod.has_shift();
    if (sh && key == K::On) { st.exit_state = ProbExit::Shutdown; return; }
    if (key == K::Home) { st.exit_state = ProbExit::Home; return; }

    if (st.tab_picker_open) {
        if (key == K::Views || key == K::Esc || key == K::On || key == K::F6) { st.tab_picker_open = false; st.dirty = true; return; }
        if (key == K::Left && st.tab_picker_sel > 0U) { --st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Right && st.tab_picker_sel < 2U) { ++st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Enter || key == K::F1) { st.open_tab(static_cast<ProbTab>(st.tab_picker_sel)); return; }
        const int d = flint::ui::key_to_digit(key);
        if (d >= 1 && d <= 3) { st.open_tab(static_cast<ProbTab>(d - 1)); return; }
        return;
    }
    if (key == K::Views) { st.tab_picker_open = true; st.tab_picker_sel = static_cast<uint8_t>(st.tab); st.dirty = true; return; }
    if (sh && (key == K::F1 || key == K::F2 || key == K::F3)) {
        const uint8_t idx = (key == K::F1) ? 0U : (key == K::F2) ? 1U : 2U;
        mod.consume_shift();
        st.open_tab(static_cast<ProbTab>(idx));
        return;
    }

    if (st.tab == ProbTab::Dist) {
        if (st.d_picking) {
            switch (key) {
            case K::Left:  if (st.d_grid.move_left()) st.dirty = true; return;
            case K::Right: if (st.d_grid.move_right()) st.dirty = true; return;
            case K::Up:    if (st.d_grid.move_up()) st.dirty = true; return;
            case K::Down:  if (st.d_grid.move_down()) st.dirty = true; return;
            case K::Enter: case K::F1: st.dist_open(static_cast<DistKind>(st.d_grid.sel)); return;
            case K::F5:    st.tab_picker_open = true; st.dirty = true; return;
            case K::F6: case K::On: case K::Esc: st.exit_state = ProbExit::Home; return;
            default: break;
            }
            const int d = flint::ui::key_to_digit(key);
            if (d >= 1 && d <= 9) { st.d_grid.set_sel(static_cast<uint8_t>(d - 1)); st.dist_open(static_cast<DistKind>(d - 1)); }
            return;
        }
        if (key == K::F1 || key == K::F6 || key == K::On || key == K::Esc) { st.d_picking = true; st.dirty = true; return; }
        if (key == K::F2) { st.d_inverse = !st.d_inverse; st.dist_recompute(); st.dirty = true; return; }
        if (key == K::F3) { (void)st.dist_send_to_calc(); return; }
        if (key == K::F4) { st.d_form.clear_active(); st.dist_recompute(); st.dirty = true; return; }
        if (key == K::Enter) { st.dist_recompute(); st.dirty = true; return; }
        bool edited = false;
        if (handleFormKey(st.d_form, key, mod, 3U, edited)) {
            if (edited) st.dist_recompute();
            st.dirty = true;
        }
        return;
    }

    if (st.tab == ProbTab::Test) {
        if (key == K::F1) {
            st.test_select(static_cast<HypTestKind>((static_cast<uint8_t>(st.t_kind) + 1U) % static_cast<uint8_t>(HypTestKind::Count)));
            return;
        }
        if (key == K::F3) { (void)st.test_send_to_calc(); return; }
        if (key == K::F4) { st.t_form.clear_active(); st.test_recompute(); st.dirty = true; return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = ProbExit::Home; return; }
        if (key == K::Enter) { st.test_recompute(); st.dirty = true; return; }
        bool edited = false;
        if (handleFormKey(st.t_form, key, mod, 3U, edited)) {
            if (edited) st.test_recompute();
            st.dirty = true;
        }
        return;
    }

    // Tab 2: Stats
    if (key == K::F1) { st.s_form.insert(","); st.stats_recompute(); st.dirty = true; return; }
    if (key == K::F3) { (void)st.stats_send_to_calc(); return; }
    if (key == K::F4) { st.s_form.clear_active(); st.stats_recompute(); st.dirty = true; return; }
    if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = ProbExit::Home; return; }
    if (key == K::Enter) { st.stats_recompute(); st.dirty = true; return; }
    bool edited = false;
    if (handleFormKey(st.s_form, key, mod, 2U, edited)) {
        if (edited) st.stats_recompute();
        st.dirty = true;
    }
}

}  // namespace

int RunProbApp(UI_Display *disp) {
    if (!disp || !disp->hasBuffer()) return PROB_APP_HOME;
    ProbState *st = new (std::nothrow) ProbState();
    if (!st) { UI_OOM(); return PROB_APP_HOME; }

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};

    while (st->exit_state == ProbExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) { st->dirty = false; renderProb(disp, *st, mod); }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = ProbExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = ProbExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = ProbExit::Shutdown; break; }

        flint::pal::KeyEvent ev{};
        while (st->exit_state == ProbExit::Running && flint::pal::input::pop_event(ev)) {
            if (!ev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, ev.key, mod);
        }
        flint::pal::os::sleep_ms(16U);
    }

    const ProbExit ex = st->exit_state;
    delete st;
    if (ex == ProbExit::Shutdown) return PROB_APP_SHUTDOWN;
    if (ex == ProbExit::Handoff)  return PROB_APP_HANDOFF;
    return PROB_APP_HOME;
}
