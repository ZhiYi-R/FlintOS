/**
 * @file Frontends/prime/PrimeProbApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink touch frontend for standalone Prob App.
 */

#include "PrimeProbApp.h"
#include "ProbState.hpp"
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

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::prob;
using namespace flint::prime;

struct TabPill { int x = 0, w = 0; };
static TabPill g_tabs[3]{};

void drawTopBar(PrimeDisplay *d, const ProbState &st, const flint::input::StickyModifier &mod) noexcept {
    d->fillRect(0, kTopY, kW, kTopH, kColPaper);
    d->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);
    d->drawPill(6, kTopY + 3, 36, 16, kColAccent, -1, kColWhite, 12U, "PRB", true);
    int tx = 48;
    for (int i = 0; i < 3; ++i) {
        const auto t = static_cast<ProbTab>(i);
        const char *lbl = ProbState::tab_label(t, st.chinese);
        const int lw = d->measureTextPx(lbl, 12U) + 14;
        g_tabs[i] = {tx, lw};
        const bool cur = (st.tab == t);
        d->drawPill(tx, kTopY + 3, lw, 16, cur ? kColAccentSoft : kColPaper,
                    cur ? kColAccentBorder : -1, cur ? kColAccent : kColMuted, 12U, lbl, cur);
        tx += lw + 4;
    }
    if (mod.has_shift()) d->drawPill(kW - 28, kTopY + 3, 22, 16, kColShift, -1, kColWhite, 8U, "SH", false);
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

void distFieldLabels(DistKind k, bool inv, const char *out[3]) noexcept {
    switch (k) {
    case DistKind::Normal:   out[0] = "mu"; out[1] = "sigma"; out[2] = inv ? "p" : "x"; break;
    case DistKind::StudentT: out[0] = "df"; out[1] = inv ? "p" : "t"; break;
    case DistKind::ChiSq:    out[0] = "df"; out[1] = inv ? "p" : "x"; break;
    case DistKind::FDist:    out[0] = "d1"; out[1] = "d2";    out[2] = inv ? "p" : "x"; break;
    case DistKind::Binomial: out[0] = "n";  out[1] = "p";     out[2] = inv ? "P" : "k"; break;
    case DistKind::Poisson:  out[0] = "lambda"; out[1] = inv ? "P" : "k"; break;
    case DistKind::Expon:    out[0] = "lambda"; out[1] = inv ? "p" : "x"; break;
    case DistKind::Uniform:  out[0] = "a";  out[1] = "b";     out[2] = inv ? "p" : "x"; break;
    case DistKind::Geom:     out[0] = "p";  out[1] = inv ? "P" : "k"; break;
    default: break;
    }
}

void drawDist(PrimeDisplay *d, ProbState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (st.d_picking) {
        constexpr int pad = 7;
        const int cw = (kW - pad * 4) / 3;
        const int ch = (kContentH - pad * 4) / 3;
        for (uint8_t idx = 0U; idx < 9U; ++idx) {
            const int x = pad + (idx % 3) * (cw + pad);
            const int y = kContentY + pad + (idx / 3) * (ch + pad);
            const bool sel = (idx == st.d_grid.sel);
            d->drawRoundRectR(x, y, cw, ch, 6, sel ? kColAccent : kColBorder, sel ? kColAccentSoft : kColWhite);
            char num[3] = {static_cast<char>('1' + idx), '\0', '\0'};
            d->drawPill(x + 5, y + 5, 16, 14, sel ? kColAccent : kColPillBg, -1, sel ? kColWhite : kColMuted, 8U, num, true);
            d->drawTextCentered(x + 4, y + ch / 2 + 2, cw - 8, 12U, sel ? kColAccent : kColInk, -1,
                                ProbState::dist_label(idx, zh));
        }
        const char *sk[6] = {zh ? "打开" : "Open", "", "", "", "", zh ? "主页" : "Home"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }

    char hdr[64];
    snprintf(hdr, sizeof(hdr), "%s   [%s]",
             ProbState::dist_label(static_cast<int>(st.d_kind), zh),
             st.d_inverse ? "Inverse Quantile" : "PDF / CDF / Q");
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, hdr);

    const char *labels[3]{};
    distFieldLabels(st.d_kind, st.d_inverse, labels);
    drawFormRows(d, st.d_form, labels, kContentY + 24, 3, 56);

    const int ry = kContentY + 24 + st.d_form.count * 24 + 6;
    const int rh = kSoftY - ry - 6;
    d->drawRoundRectR(8, ry, kW - 16, rh, 6, kColAccentBorder, kColWhite);
    char l1[72]{}, l2[72]{}, l3[72]{};
    if (st.d_res.valid) {
        if (!st.d_inverse) {
            snprintf(l1, sizeof(l1), "PDF = %.7g     CDF = %.7g", st.d_res.pdf, st.d_res.cdf);
            if (st.d_kind == DistKind::Normal) {
                snprintf(l2, sizeof(l2), "Q(z) = %.7g    2-tail = %.6g", st.d_res.upper, 2.0 * fmin(st.d_res.cdf, st.d_res.upper));
            } else {
                snprintf(l2, sizeof(l2), "Upper Tail P(X > x) = %.7g", st.d_res.upper);
            }
        } else {
            if (st.d_kind == DistKind::Normal) {
                snprintf(l1, sizeof(l1), "F^-1(p) = %.8g", st.d_res.inv_x);
                snprintf(l2, sizeof(l2), "Comm Q^-1(p) = %.8g", st.d_res.q_inv);
            } else {
                snprintf(l1, sizeof(l1), "Quantile x_p = %.8g", st.d_res.inv_x);
            }
        }
        if (isfinite(st.d_res.stddev)) snprintf(l3, sizeof(l3), "Mean = %.5g    Std = %.5g", st.d_res.mean, st.d_res.stddev);
    } else {
        snprintf(l1, sizeof(l1), st.d_inverse ? "Enter probability 0 < p < 1" : "Check distribution parameters");
    }
    d->drawTextClipped(14, ry + 8, kW - 28, 12U, kColInk, -1, l1);
    if (rh >= 44 && l2[0]) d->drawTextClipped(14, ry + 26, kW - 28, 12U, kColText, -1, l2);
    if (rh >= 62 && l3[0]) d->drawTextClipped(14, ry + 44, kW - 28, 12U, kColMuted, -1, l3);

    const char *sk[6] = {zh ? "分布" : "List", st.d_inverse ? "CDF" : "Inv", "->Calc",
                         zh ? "清空" : "Clr", "", zh ? "返回" : "Back"};
    d->drawSoftkeyBar(sk, 1, false, pressed_sk);
}

void drawTest(PrimeDisplay *d, ProbState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, ProbState::test_label(st.t_kind, zh));
    const char *labels[6]{};
    switch (st.t_kind) {
    case HypTestKind::ZTest1:   labels[0]="xbar"; labels[1]="mu0"; labels[2]="sigma"; labels[3]="n"; labels[4]="alpha"; break;
    case HypTestKind::TTest1:   labels[0]="xbar"; labels[1]="mu0"; labels[2]="s";     labels[3]="n"; labels[4]="alpha"; break;
    case HypTestKind::WelchT2:  labels[0]="x1"; labels[1]="s1"; labels[2]="n1"; labels[3]="x2"; labels[4]="s2"; labels[5]="n2"; break;
    case HypTestKind::PropZ1:   labels[0]="k"; labels[1]="n"; labels[2]="p0"; labels[3]="alpha"; break;
    case HypTestKind::ChiSqVar: labels[0]="s"; labels[1]="sig0"; labels[2]="n"; labels[3]="alpha"; break;
    default: break;
    }
    st.t_form.ensure_visible(4U);
    drawFormRows(d, st.t_form, labels, kContentY + 24, 4, 48);

    const int ry = kContentY + 124;
    d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
    char l1[72]{}, l2[72]{};
    if (st.t_res.valid) {
        if (st.t_res.df > 0.0) {
            snprintf(l1, sizeof(l1), "%s = %.5g   df = %.4g   p(2) = %.5g  [%s]",
                     st.t_res.stat_name, st.t_res.stat, st.t_res.df, st.t_res.p_two,
                     st.t_res.reject ? "Reject H0" : "Accept H0");
        } else {
            snprintf(l1, sizeof(l1), "%s = %.5g   p(2) = %.5g   p(1) = %.5g  [%s]",
                     st.t_res.stat_name, st.t_res.stat, st.t_res.p_two, st.t_res.p_one,
                     st.t_res.reject ? "Reject" : "Accept");
        }
        if (st.t_res.has_ci) snprintf(l2, sizeof(l2), "Confidence Interval:  [ %.5g ,  %.5g ]", st.t_res.ci_lo, st.t_res.ci_hi);
    } else {
        snprintf(l1, sizeof(l1), "Enter valid hypothesis test parameters");
    }
    d->drawTextClipped(14, ry + 8, kW - 28, 12U, kColInk, -1, l1);
    if (l2[0]) d->drawTextClipped(14, ry + 26, kW - 28, 12U, kColText, -1, l2);

    const char *sk[6] = {zh ? "检验" : "Test", "", "->Calc", zh ? "清空" : "Clr", "", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void drawStats(PrimeDisplay *d, ProbState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent,
                           zh ? "描述统计与线性回归 (逗号分隔)" : "Summary Stats & Linear Regression (CSV)");
    const char *labels[2] = {"X", "Y (opt)"};
    drawFormRows(d, st.s_form, labels, kContentY + 24, 2, 52);

    const int ry = kContentY + 78;
    d->drawRoundRectR(8, ry, kW - 16, kSoftY - ry - 6, 6, kColAccentBorder, kColWhite);
    char l1[72]{}, l2[72]{}, l3[72]{};
    if (st.s_res.valid) {
        snprintf(l1, sizeof(l1), "n = %d    mean = %.6g    s = %.5g    sig = %.5g",
                 st.s_res.n, st.s_res.mean_x, st.s_res.s_x, st.s_res.pop_x);
        snprintf(l2, sizeof(l2), "Min=%.4g   Q1=%.4g   Med=%.4g   Q3=%.4g   Max=%.4g",
                 st.s_res.min_x, st.s_res.q1_x, st.s_res.med_x, st.s_res.q3_x, st.s_res.max_x);
        if (st.s_res.has_xy) {
            snprintf(l3, sizeof(l3), "y = %.5g*x %+.5g     r = %.5f    R^2 = %.5f",
                     st.s_res.reg_a, st.s_res.reg_b, st.s_res.corr_r, st.s_res.r2);
        }
    } else {
        snprintf(l1, sizeof(l1), "Enter comma-separated values: 10.1, 10.3, 9.9");
    }
    d->drawTextClipped(14, ry + 10, kW - 28, 12U, kColInk, -1, l1);
    if (l2[0]) d->drawTextClipped(14, ry + 30, kW - 28, 12U, kColText, -1, l2);
    if (l3[0]) d->drawTextClipped(14, ry + 50, kW - 28, 12U, kColAccent, -1, l3);

    const char *sk[6] = {",", "", "->Calc", zh ? "清空" : "Clr", "", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, -1, false, pressed_sk);
}

void renderPrimeProb(PrimeDisplay *d, ProbState &st,
                     const flint::input::StickyModifier &mod, int pressed_sk) noexcept {
    d->clear(kColPaper);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case ProbTab::Dist:  drawDist(d, st, pressed_sk);  break;
    case ProbTab::Test:  drawTest(d, st, pressed_sk);  break;
    case ProbTab::Stats: drawStats(d, st, pressed_sk); break;
    default: break;
    }
    d->flush();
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
    if (key == K::Views) { st.open_tab(static_cast<ProbTab>((static_cast<uint8_t>(st.tab) + 1U) % 3U)); return; }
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
        bool edited = false;
        if (handleFormKey(st.d_form, key, mod, 3U, edited)) { if (edited) st.dist_recompute(); st.dirty = true; }
        return;
    }

    if (st.tab == ProbTab::Test) {
        if (key == K::F1) { st.test_select(static_cast<HypTestKind>((static_cast<uint8_t>(st.t_kind) + 1U) % static_cast<uint8_t>(HypTestKind::Count))); return; }
        if (key == K::F3) { (void)st.test_send_to_calc(); return; }
        if (key == K::F4) { st.t_form.clear_active(); st.test_recompute(); st.dirty = true; return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = ProbExit::Home; return; }
        bool edited = false;
        if (handleFormKey(st.t_form, key, mod, 4U, edited)) { if (edited) st.test_recompute(); st.dirty = true; }
        return;
    }

    if (key == K::F1) { st.s_form.insert(","); st.stats_recompute(); st.dirty = true; return; }
    if (key == K::F3) { (void)st.stats_send_to_calc(); return; }
    if (key == K::F4) { st.s_form.clear_active(); st.stats_recompute(); st.dirty = true; return; }
    if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = ProbExit::Home; return; }
    bool edited = false;
    if (handleFormKey(st.s_form, key, mod, 2U, edited)) { if (edited) st.stats_recompute(); st.dirty = true; }
}

void handleTouchTap(ProbState &st, int tx, int ty) noexcept {
    if (ty >= kTopY && ty < kTopY + kTopH) {
        for (int i = 0; i < 3; ++i) {
            if (tx >= g_tabs[i].x && tx < g_tabs[i].x + g_tabs[i].w) { st.open_tab(static_cast<ProbTab>(i)); return; }
        }
        return;
    }
    if (st.tab == ProbTab::Dist) {
        if (st.d_picking && ty >= kContentY && ty < kSoftY) {
            constexpr int pad = 7;
            const int cw = (kW - pad * 4) / 3, ch = (kContentH - pad * 4) / 3;
            for (uint8_t idx = 0U; idx < 9U; ++idx) {
                const int x = pad + (idx % 3) * (cw + pad), y = kContentY + pad + (idx / 3) * (ch + pad);
                if (tx >= x && tx < x + cw && ty >= y && ty < y + ch) {
                    st.d_grid.set_sel(idx); st.dist_open(static_cast<DistKind>(idx)); return;
                }
            }
        } else if (!st.d_picking && ty >= kContentY + 24) {
            const uint8_t r = static_cast<uint8_t>((ty - (kContentY + 24)) / 24);
            if (r < st.d_form.count) { st.d_form.set_focus(r, 3U); st.dirty = true; }
        }
    } else if (st.tab == ProbTab::Test && ty >= kContentY + 24 && ty < kContentY + 120) {
        const uint8_t idx = static_cast<uint8_t>(st.t_form.scroll + (ty - (kContentY + 24)) / 24);
        if (idx < st.t_form.count) { st.t_form.set_focus(idx, 4U); st.dirty = true; }
    } else if (st.tab == ProbTab::Stats && ty >= kContentY + 24 && ty < kContentY + 74) {
        const uint8_t r = static_cast<uint8_t>((ty - (kContentY + 24)) / 24);
        if (r < 2U) { st.s_form.set_focus(r, 2U); st.dirty = true; }
    }
}

}  // namespace

int RunPrimeProb(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_PROB_HOME;
    ProbState *st = new (std::nothrow) ProbState();
    if (!st) return PRIME_PROB_HOME;

    st->init(ui_is_zh());
    flint::input::StickyModifier mod{};
    TouchTracker touch{};

    while (st->exit_state == ProbExit::Running) {
        st->tick(flint::pal::os::ticks_ms());
        if (st->dirty) { st->dirty = false; renderPrimeProb(disp, *st, mod, touch.pressed_softkey); }
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) { st->exit_state = ProbExit::Shutdown; break; }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = ProbExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) { st->exit_state = ProbExit::Shutdown; break; }

        flint::pal::KeyEvent kev{};
        while (st->exit_state == ProbExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, kev.key, mod);
        }
        flint::pal::TouchEvent tev{};
        while (st->exit_state == ProbExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                touch.reset(); touch.active = true;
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
                        dispatchKey(*st, kSk[sk], mod);
                    }
                } else {
                    handleTouchTap(*st, tev.x, tev.y);
                }
            }
        }
        flint::pal::os::sleep_ms(16U);
    }

    const ProbExit ex = st->exit_state;
    delete st;
    if (ex == ProbExit::Shutdown) return PRIME_PROB_SHUTDOWN;
    if (ex == ProbExit::Handoff)  return PRIME_PROB_HANDOFF;
    return PRIME_PROB_HOME;
}
