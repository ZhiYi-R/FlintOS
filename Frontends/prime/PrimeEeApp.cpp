/**
 * @file Frontends/prime/PrimeEeApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink touch frontend for standalone EE App.
 */

#include "PrimeEeApp.h"
#include "EeState.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"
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
#include <stdlib.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);

namespace {

using namespace flint::ee;
using namespace flint::prime;
using flint::ui::GridMenuState;

struct TabPillRect {
    int x = 0;
    int w = 0;
};

static TabPillRect g_tab_rects[4]{};

inline int roundPx(double v) noexcept {
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? static_cast<int>(v + 0.5) : static_cast<int>(v - 0.5);
}

void drawDashedH(PrimeDisplay *d, int x0, int x1, int y, uint16_t col) noexcept {
    for (int x = x0; x <= x1; x += 6) {
        int e = (x + 2 <= x1) ? (x + 2) : x1;
        d->drawHLine(x, e, y, col);
    }
}

void drawDashedV(PrimeDisplay *d, int x, int y0, int y1, uint16_t col) noexcept {
    for (int y = y0; y <= y1; y += 6) {
        int e = (y + 2 <= y1) ? (y + 2) : y1;
        d->drawVLine(x, y, e, col);
    }
}

void drawTopBar(PrimeDisplay *d, const EeState &st, const flint::input::StickyModifier &mod) noexcept {
    d->fillRect(0, kTopY, kW, kTopH, kColPaper);
    d->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);

    d->drawPill(6, kTopY + 3, 28, 16, kColAccent, -1, kColWhite, 12U, "EE", true);

    int tx = 40;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<EeTab>(i);
        const char *lbl = EeState::tab_label(t, st.chinese);
        const uint8_t fs = hasNonAscii(lbl) ? 12U : 12U;
        const int lw = d->measureTextPx(lbl, fs) + 12;
        g_tab_rects[i] = {tx, lw};
        const bool cur = (st.tab == t);
        d->drawPill(tx, kTopY + 3, lw, 16,
                    cur ? kColAccentSoft : kColPaper,
                    cur ? kColAccentBorder : -1,
                    cur ? kColAccent : kColMuted,
                    fs, lbl, cur);
        tx += lw + 3;
    }

    int rx = kW - 6;
    if (st.is_cas_busy()) {
        rx -= 36;
        d->drawPill(rx, kTopY + 3, 34, 16, kColAccent, -1, kColWhite, 8U, "CAS..", false);
    } else {
        if (mod.has_alpha()) {
            rx -= 24;
            d->drawPill(rx, kTopY + 3, 22, 16, kColAccentSoft, kColAccentBorder, kColAccent,
                        8U, mod.alpha() == flint::input::AlphaMode::Upper ? "AZ" : "az", true);
        }
        if (mod.has_shift()) {
            rx -= 24;
            d->drawPill(rx, kTopY + 3, 22, 16, kColShift, -1, kColWhite, 8U, "SH", false);
        }
    }
}

void drawGrid2x4(PrimeDisplay *d, const GridMenuState &g,
                 const char *(*title_fn)(int idx, bool zh), bool zh) noexcept {
    constexpr int pad = 6;
    const int cols = g.cols;
    const int rows = g.rows;
    const int cw = (kW - pad * (cols + 1)) / cols;
    const int ch = (kContentH - pad * (rows + 1)) / rows;
    const uint8_t start = g.page_start();
    const uint8_t end = g.page_end();

    for (uint8_t idx = start; idx < end; ++idx) {
        const uint8_t loc = static_cast<uint8_t>(idx - start);
        const int r = loc / cols;
        const int c = loc % cols;
        const int x = pad + c * (cw + pad);
        const int y = kContentY + pad + r * (ch + pad);
        const bool sel = (idx == g.sel);
        d->drawRoundRectR(x, y, cw, ch, 6,
                          sel ? kColAccent : kColBorder,
                          sel ? kColAccentSoft : kColWhite);
        char num[3] = {GridMenuState::slot_digit_char(loc), '\0', '\0'};
        d->drawPill(x + 5, y + 5, 16, 14,
                    sel ? kColAccent : kColPillBg, -1,
                    sel ? kColWhite : kColMuted, 8U, num, true);

        const char *lbl = title_fn(idx, zh);
        if (lbl && lbl[0]) {
            const uint8_t fs = 12U;
            d->setClip(x + 4, y + 22, x + cw - 5, y + ch - 4);
            d->drawTextCentered(x + 4, y + ch / 2 + 2, cw - 8, fs,
                                sel ? kColAccent : kColInk, -1, lbl);
            d->resetClip();
        }
    }
}

int hitTestGrid2x4(const GridMenuState &g, int tx, int ty) noexcept {
    if (ty < kContentY || ty >= kSoftY) return -1;
    constexpr int pad = 6;
    const int cols = g.cols;
    const int rows = g.rows;
    const int cw = (kW - pad * (cols + 1)) / cols;
    const int ch = (kContentH - pad * (rows + 1)) / rows;
    const uint8_t start = g.page_start();
    const uint8_t end = g.page_end();
    for (uint8_t idx = start; idx < end; ++idx) {
        const uint8_t loc = static_cast<uint8_t>(idx - start);
        const int r = loc / cols;
        const int c = loc % cols;
        const int x = pad + c * (cw + pad);
        const int y = kContentY + pad + r * (ch + pad);
        if (tx >= x && tx < x + cw && ty >= y && ty < y + ch) return idx;
    }
    return -1;
}

template <size_t N, size_t Cap>
void drawFormFields(PrimeDisplay *d, const flint::ui::FormState<N, Cap> &form,
                    const char *const *labels, const char *const *units,
                    int y0, int max_rows) noexcept {
    constexpr int row_h = 26;
    constexpr int lbl_w = 78;
    constexpr int val_x = lbl_w + 8;
    constexpr int val_w = kW - val_x - 8;

    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);

        char lbuf[28];
        if (units && units[idx] && units[idx][0]) {
            snprintf(lbuf, sizeof(lbuf), "%s (%s)", labels[idx], units[idx]);
        } else {
            snprintf(lbuf, sizeof(lbuf), "%s", labels[idx]);
        }
        d->drawTextClipped(8, y + 6, lbl_w, 12U, foc ? kColAccent : kColText, -1, lbuf);
        d->drawRoundRectR(val_x, y + 1, val_w, row_h - 4, 4,
                          foc ? kColAccent : kColBorderStrong,
                          foc ? kColWhite : kColSurface);

        const char *txt = form.field(idx);
        const int vis_chars = (val_w - 14) / 6;
        int off = 0;
        if (foc && form.cursor > vis_chars) off = form.cursor - vis_chars;
        d->setClip(val_x + 5, y + 3, val_x + val_w - 6, y + row_h - 4);
        d->drawTextClipped(val_x + 6, y + 6, val_w - 12, 12U, kColInk, -1, txt + off);
        if (foc) {
            const int cx = val_x + 6 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 5 && cx <= val_x + val_w - 6) {
                d->drawVLine(cx, y + 4, y + row_h - 6, kColAccent);
            }
        }
        d->resetClip();
    }
}

// --- Tab 0: Formulas ---

const char *formulaCatTitle(int idx, bool zh) noexcept {
    return calcEeCatName(static_cast<uint8_t>(idx), zh);
}

void drawFormulas(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (st.f_view == FormulaView::CatGrid) {
        drawGrid2x4(d, st.f_cat_grid, formulaCatTitle, zh);
        const char *sk[6] = {zh ? "打开" : "Open", zh ? "全部" : "All", "", "", "", zh ? "主页" : "Home"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }

    if (st.f_view == FormulaView::List) {
        d->drawRoundRectR(8, kContentY + 4, kW - 16, 22, 4, kColBorderStrong, kColWhite);
        char sbuf[56];
        snprintf(sbuf, sizeof(sbuf), "%s: %s_", calcEeCatName(st.f_cat, zh), st.f_query);
        d->drawTextClipped(14, kContentY + 9, kW - 28, 12U, kColInk, -1, sbuf);

        const int list_y = kContentY + 30;
        constexpr int row_h = 22;
        const int vis = (kSoftY - list_y - 2) / row_h;
        if (st.f_match_count == 0) {
            d->drawTextCentered(0, list_y + 30, kW, 12U, kColMuted, -1,
                                calcEeUiStr(EE_STR_NO_MATCH, zh));
        } else {
            if (st.f_list_sel < st.f_list_scroll) st.f_list_scroll = st.f_list_sel;
            if (st.f_list_sel >= st.f_list_scroll + vis) st.f_list_scroll = st.f_list_sel - vis + 1;
            for (int r = 0; r < vis; ++r) {
                const int idx = st.f_list_scroll + r;
                if (idx >= st.f_match_count) break;
                const EeFormulaEntry *e = calcEeGet(st.f_matches[idx]);
                if (!e) continue;
                const int y = list_y + r * row_h;
                const bool sel = (idx == st.f_list_sel);
                d->drawRoundRectR(8, y, kW - 16, row_h - 2, 4,
                                  sel ? kColAccentBorder : kColPaper,
                                  sel ? kColAccentSoft : ((r & 1) ? kColAltRow : kColWhite));
                const char *nm = (zh && e->name_zh) ? e->name_zh : e->name_en;
                d->drawTextClipped(14, y + 4, kW - 28, 12U, sel ? kColAccent : kColInk, -1, nm);
            }
            d->drawScrollbar(kW - 5, list_y, vis * row_h,
                             static_cast<uint32_t>(st.f_match_count),
                             static_cast<uint32_t>(vis),
                             static_cast<uint32_t>(st.f_list_scroll));
        }
        const char *sk[6] = {zh ? "打开" : "Open", zh ? "清空" : "Clr", "", "",
                             zh ? "分类" : "Cats", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }

    // Solve view
    const EeFormulaEntry *e = calcEeGet(st.f_active_idx);
    if (!e) return;
    const char *nm = (zh && e->name_zh) ? e->name_zh : e->name_en;
    d->drawTextClippedBold(8, kContentY + 4, kW - 16, 12U, kColInk, nm);
    if (e->pretty) {
        d->drawTextClipped(8, kContentY + 20, kW - 16, 8U, kColMuted, -1, e->pretty);
    }

    const int form_y = kContentY + 34;
    const int max_rows = 4;
    st.f_form.ensure_visible(max_rows);
    const char *labels[EE_MAX_PARAMS]{};
    const char *units[EE_MAX_PARAMS]{};
    for (uint8_t i = 0U; i < e->param_count; ++i) {
        labels[i] = e->params[i].sym;
        units[i] = e->params[i].unit;
    }
    drawFormFields(d, st.f_form, labels, units, form_y, max_rows);

    const int ry = kSoftY - 30;
    d->drawRoundRectR(8, ry, kW - 16, 26, 5,
                      st.f_solve_ok ? kColAccentBorder : kColBorder,
                      st.f_solve_ok ? kColAccentSoft : kColWhite);
    const char *banner = st.f_result_banner[0]
                             ? st.f_result_banner
                             : (zh ? "留空一项按 F1 / ENTER 反解" : "Leave 1 blank -> Solve");
    d->drawTextClipped(14, ry + 7, kW - 28, 12U,
                       st.f_solve_ok ? kColAccent : kColText, -1, banner);

    const char *sk[6] = {zh ? "求解" : "Solve", zh ? "清空" : "Clr",
                         "->Calc", e->plot_f1 ? (zh ? "绘图" : "Plot") : "",
                         "", zh ? "返回" : "Back"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

// --- Tab 1: Systems (Color Bode / Root Locus / Nyquist / Info) ---

const char *sysPresetTitle(int idx, bool zh) noexcept {
    const SysTfPreset *p = calcSysPresetGet(idx);
    if (!p) return "";
    return (zh && p->label_zh) ? p->label_zh : p->label_en;
}

void drawSystemsPlot(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (!st.sys) return;
    const EeSysSession &sp = *st.sys;
    const int py0 = kContentY;
    const int py1 = kSoftY - 19;
    const int ph = py1 - py0;
    const int px0 = 6, px1 = kW - 7, pw = px1 - px0;

    d->setClip(0, py0, kW - 1, py1);
    d->fillRect(0, py0, kW, ph + 1, kColPaper);

    if (sp.kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp.bode;
        const int m_y0 = py0 + 4;
        const int m_y1 = py0 + ph / 2 - 4;
        const int p_y0 = m_y1 + 8;
        const int p_y1 = py1 - 4;
        const double lspan = (bd.log_w_max > bd.log_w_min) ? (bd.log_w_max - bd.log_w_min) : 1.0;

        for (int dec = static_cast<int>(ceil(bd.log_w_min)); dec <= static_cast<int>(floor(bd.log_w_max)); ++dec) {
            const int gx = px0 + roundPx(((dec - bd.log_w_min) / lspan) * pw);
            if (gx >= px0 && gx <= px1) {
                d->drawVLine(gx, m_y0, m_y1, kColGrid);
                d->drawVLine(gx, p_y0, p_y1, kColGrid);
                char dlbl[10];
                snprintf(dlbl, sizeof(dlbl), "1e%d", dec);
                int lx = gx - d->measureTextPx(dlbl, 8U) / 2;
                if (lx < px0) lx = px0;
                if (lx + 24 > px1) lx = px1 - 24;
                d->drawTextRaw(lx, p_y1 - 9, 8U, kColMuted, -1, dlbl);
            }
        }
        d->drawHLine(0, kW - 1, m_y1 + 4, kColBorder);

        double mspan = static_cast<double>(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            drawDashedH(d, px0, px1, m_y0 + roundPx((bd.mag_max_db / mspan) * (m_y1 - m_y0)), kColMuted);
        }
        double pspan = static_cast<double>(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            drawDashedH(d, px0, px1, p_y0 + roundPx(((bd.ph_max_deg + 180.0) / pspan) * (p_y1 - p_y0)), kColMuted);
        }

        int prev_x = -1, prev_my = -1, prev_py = -1;
        for (int i = 0; i < SYS_BODE_N; ++i) {
            const int x = px0 + roundPx((static_cast<double>(i) / (SYS_BODE_N - 1)) * pw);
            int my = m_y0 + roundPx(((bd.mag_max_db - bd.mag_db[i]) / mspan) * (m_y1 - m_y0));
            int py = p_y0 + roundPx(((bd.ph_max_deg - bd.phase_deg[i]) / pspan) * (p_y1 - p_y0));
            if (my < m_y0) my = m_y0;
            if (my > m_y1) my = m_y1;
            if (py < p_y0) py = p_y0;
            if (py > p_y1) py = p_y1;
            if (prev_x >= 0) {
                d->drawLineThick(prev_x, prev_my, x, my, kColCurve[0]);
                d->drawLineThick(prev_x, prev_py, x, py, kColCurve[1]);
            }
            prev_x = x; prev_my = my; prev_py = py;
        }

        const int ti = (sp.trace_idx >= 0 && sp.trace_idx < SYS_BODE_N) ? sp.trace_idx : 0;
        const int tx = px0 + roundPx((static_cast<double>(ti) / (SYS_BODE_N - 1)) * pw);
        int tmy = m_y0 + roundPx(((bd.mag_max_db - bd.mag_db[ti]) / mspan) * (m_y1 - m_y0));
        int tpy = p_y0 + roundPx(((bd.ph_max_deg - bd.phase_deg[ti]) / pspan) * (p_y1 - p_y0));
        if (tmy < m_y0) tmy = m_y0;
        if (tmy > m_y1) tmy = m_y1;
        if (tpy < p_y0) tpy = p_y0;
        if (tpy > p_y1) tpy = p_y1;
        drawDashedV(d, tx, m_y0, m_y1, kColBorderStrong);
        drawDashedV(d, tx, p_y0, p_y1, kColBorderStrong);
        d->drawRect(tx - 3, tmy - 3, 7, 7, kColCurve[0], kColWhite);
        d->drawRect(tx - 3, tpy - 3, 7, 7, kColCurve[1], kColWhite);

        d->drawTextRaw(px0 + 2, m_y0 + 1, 8U, kColCurve[0], -1, "Mag (dB)");
        d->drawTextRaw(px0 + 2, p_y0 + 1, 8U, kColCurve[1], -1, "Phase (deg)");
        if (bd.has_pm || bd.has_gm) {
            char mbuf[36];
            if (bd.has_pm && bd.has_gm) snprintf(mbuf, sizeof(mbuf), "PM %.1f  GM %.1fdB", bd.pm_deg, bd.gm_db);
            else if (bd.has_pm)         snprintf(mbuf, sizeof(mbuf), "PM %.1f deg", bd.pm_deg);
            else                        snprintf(mbuf, sizeof(mbuf), "GM %.1f dB", bd.gm_db);
            const int mw = d->measureTextPx(mbuf, 8U) + 10;
            d->drawRoundRectR(px1 - mw, m_y0, mw, 13, 4, kColBorder, kColWhite);
            d->drawTextRaw(px1 - mw + 5, m_y0 + 3, 8U, kColInk, -1, mbuf);
        }
    } else {
        double xmin = sp.plane_xmin, xmax = sp.plane_xmax;
        double ymin = sp.plane_ymin, ymax = sp.plane_ymax;
        if (!(xmax > xmin) || !(ymax > ymin)) { xmin = -5; xmax = 5; ymin = -2.5; ymax = 2.5; }
        const double xs = static_cast<double>(pw) / (xmax - xmin);
        const double ys = static_cast<double>(ph) / (ymax - ymin);
        auto mx = [&](double v) { return px0 + roundPx((v - xmin) * xs); };
        auto my = [&](double v) { return py0 + roundPx((ymax - v) * ys); };

        if (0.0 >= ymin && 0.0 <= ymax) d->drawHLine(px0, px1, my(0.0), kColBorderStrong);
        if (0.0 >= xmin && 0.0 <= xmax) d->drawVLine(mx(0.0), py0, py1, kColBorderStrong);

        if (sp.kind == SYSPLOT_RLOCUS) {
            const SysRlocusData &rl = sp.rlocus;
            for (int b = 0; b < rl.n_branches; ++b) {
                const uint16_t col = kColCurve[b & 3];
                for (int s = 1; s < SYS_RL_STEPS; ++s) {
                    const double x0 = rl.re[s - 1][b], y0 = rl.im[s - 1][b];
                    const double x1 = rl.re[s][b],     y1 = rl.im[s][b];
                    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) continue;
                    const int sx0 = mx(x0), sy0 = my(y0), sx1 = mx(x1), sy1 = my(y1);
                    if ((sx0 < px0 - 20 && sx1 < px0 - 20) || (sx0 > px1 + 20 && sx1 > px1 + 20) ||
                        (sy0 < py0 - 20 && sy1 < py0 - 20) || (sy0 > py1 + 20 && sy1 > py1 + 20)) continue;
                    if (b == sp.rl_branch) d->drawLineThick(sx0, sy0, sx1, sy1, col);
                    else                   d->drawLine(sx0, sy0, sx1, sy1, col);
                }
            }
            for (int i = 0; i < rl.n_poles; ++i) {
                const int x = mx(rl.poles[i].re), y = my(rl.poles[i].im);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->drawLineThick(x - 3, y - 3, x + 3, y + 3, kColDanger);
                    d->drawLineThick(x - 3, y + 3, x + 3, y - 3, kColDanger);
                }
            }
            for (int i = 0; i < rl.n_zeros; ++i) {
                const int x = mx(rl.zeros[i].re), y = my(rl.zeros[i].im);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->drawRoundRectR(x - 3, y - 3, 7, 7, 2, kColAccent, kColWhite);
                }
            }
            const int ti = (sp.trace_idx >= 0 && sp.trace_idx < SYS_RL_STEPS) ? sp.trace_idx : 0;
            if (sp.rl_branch < rl.n_branches) {
                const int x = mx(rl.re[ti][sp.rl_branch]), y = my(rl.im[ti][sp.rl_branch]);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->drawRect(x - 3, y - 3, 7, 7, kColCurve[sp.rl_branch & 3], kColWhite);
                }
            }
            if (rl.has_kcrit) {
                char kb[24];
                snprintf(kb, sizeof(kb), "Kcr=%.3g", rl.k_crit);
                const int kw = d->measureTextPx(kb, 8U) + 10;
                d->drawRoundRectR(px1 - kw, py1 - 16, kw, 13, 4, kColBorder, kColWhite);
                d->drawTextRaw(px1 - kw + 5, py1 - 13, 8U, kColInk, -1, kb);
            }
        } else {
            const SysNyquistData &nq = sp.nyq;
            for (int i = 1; i < SYS_NYQ_N; ++i) {
                if (!nq.finite[i - 1] || !nq.finite[i]) continue;
                d->drawLineThick(mx(nq.re[i - 1]), my(nq.im[i - 1]), mx(nq.re[i]), my(nq.im[i]), kColCurve[0]);
                if ((i & 1) == 0) {
                    d->drawLine(mx(nq.re[i - 1]), my(-nq.im[i - 1]), mx(nq.re[i]), my(-nq.im[i]), kColMuted);
                }
            }
            const int cx = mx(-1.0), cy = my(0.0);
            if (cx >= px0 && cx <= px1 && cy >= py0 && cy <= py1) {
                d->drawLineThick(cx - 4, cy, cx + 4, cy, kColDanger);
                d->drawLineThick(cx, cy - 4, cx, cy + 4, kColDanger);
                d->drawTextRaw(cx - 8, cy + 6, 8U, kColDanger, -1, "-1");
            }
            const int ti = (sp.trace_idx >= 0 && sp.trace_idx < SYS_NYQ_N) ? sp.trace_idx : 0;
            if (nq.finite[ti]) {
                const int x = mx(nq.re[ti]), y = my(nq.im[ti]);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->drawRect(x - 3, y - 3, 7, 7, kColCurve[0], kColWhite);
                }
            }
        }
    }
    d->resetClip();

    // Info footer bar
    d->fillRect(0, py1 + 1, kW, 18, kColWhite);
    d->drawHLine(0, kW - 1, py1 + 1, kColBorder);
    char info[80]{};
    const int ti = sp.trace_idx;
    if (sp.kind == SYSPLOT_BODE && ti >= 0 && ti < SYS_BODE_N) {
        const double logw = sp.bode.log_w_min +
                            (sp.bode.log_w_max - sp.bode.log_w_min) * (static_cast<double>(ti) / (SYS_BODE_N - 1));
        const double w = pow(10.0, logw);
        if (sp.use_hz) {
            snprintf(info, sizeof(info), "f = %.4g Hz   |G| = %.2f dB   Ph = %.1f deg",
                     w / (2.0 * kPi), sp.bode.mag_db[ti], sp.bode.phase_deg[ti]);
        } else {
            snprintf(info, sizeof(info), "w = %.4g rad/s   |G| = %.2f dB   Ph = %.1f deg",
                     w, sp.bode.mag_db[ti], sp.bode.phase_deg[ti]);
        }
    } else if (sp.kind == SYSPLOT_RLOCUS && ti >= 0 && ti < SYS_RL_STEPS && sp.rl_branch < sp.rlocus.n_branches) {
        snprintf(info, sizeof(info), "K = %.4g   s = %.3f %+.3fj",
                 sp.rlocus.k_vals[ti], sp.rlocus.re[ti][sp.rl_branch], sp.rlocus.im[ti][sp.rl_branch]);
    } else if (sp.kind == SYSPLOT_NYQUIST && ti >= 0 && ti < SYS_NYQ_N && sp.nyq.finite[ti]) {
        snprintf(info, sizeof(info), "w = %.4g   G(jw) = %.3f %+.3fj",
                 sp.nyq.w_vals[ti], sp.nyq.re[ti], sp.nyq.im[ti]);
    } else {
        snprintf(info, sizeof(info), "G(s) = %s", sp.expr);
    }
    d->drawTextClipped(8, py1 + 6, kW - 16, 8U, kColInk, -1, info);

    const char *m_lbl = (sp.kind == SYSPLOT_BODE) ? "Bode"
                      : (sp.kind == SYSPLOT_RLOCUS) ? "RLoc" : "Nyq";
    const char *sk[6] = {m_lbl, "G(s)", zh ? "预设" : "Pset", zh ? "参数" : "Info",
                         (sp.kind == SYSPLOT_BODE) ? (sp.use_hz ? "rad/s" : "Hz") : "->Calc",
                         zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void drawSystems(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (st.s_view == SystemsView::Presets) {
        drawGrid2x4(d, st.s_preset_grid, sysPresetTitle, zh);
        const char *sk[6] = {zh ? "载入" : "Load", "", "", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    if (st.s_view == SystemsView::EditTf) {
        d->drawTextClippedBold(8, kContentY + 8, kW - 16, 12U, kColInk,
                               zh ? "输入 s 域传递函数 G(s)" : "Enter s-domain Transfer Function G(s)");
        const char *lbl[1] = {"G(s)"};
        drawFormFields(d, st.s_tf_form, lbl, nullptr, kContentY + 34, 1);
        d->drawTextClipped(8, kContentY + 70, kW - 16, 12U, kColMuted, -1,
                           "Ex: 10/(s*(s+1)*(s+5))");
        const char *sk[6] = {zh ? "绘图" : "Plot", "s", "(s+", ")/", zh ? "清空" : "Clr", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    if (st.s_view == SystemsView::Info && st.sys) {
        const EeSysSession &sp = *st.sys;
        const int n_step = sp.step.valid ? 2 : 0;
        const int total = 3 + n_step + sp.n_poles + sp.n_zeros;
        d->drawRoundRectR(8, kContentY + 6, kW - 16, kContentH - 12, 6, kColBorder, kColWhite);
        constexpr int row_h = 18;
        const int vis = (kContentH - 22) / row_h;
        if (st.sys->info_scroll > total - vis) st.sys->info_scroll = (total > vis) ? (total - vis) : 0;
        if (st.sys->info_scroll < 0) st.sys->info_scroll = 0;

        char line[72];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.sys->info_scroll + r;
            if (idx >= total) break;
            if (idx == 0) {
                snprintf(line, sizeof(line), "G(s) = %s", sp.expr);
            } else if (idx == 1) {
                if (sp.has_pm) snprintf(line, sizeof(line), "PM = %.2f deg  (w_gc = %.4g rad/s)", sp.pm_deg, sp.w_gc);
                else           snprintf(line, sizeof(line), "PM = N/A");
            } else if (idx == 2) {
                if (sp.has_gm) snprintf(line, sizeof(line), "GM = %.2f dB   (w_pc = %.4g rad/s)", sp.gm_db, sp.w_pc);
                else           snprintf(line, sizeof(line), "GM = inf");
            } else if (sp.step.valid && idx == 3) {
                snprintf(line, sizeof(line), "2nd-Order: wn=%.4g  zeta=%.4f", sp.step.wn, sp.step.zeta);
            } else if (sp.step.valid && idx == 4) {
                if (sp.step.underdamped) {
                    snprintf(line, sizeof(line), "Mp=%.1f%%  tp=%.4gs  ts(2%%)=%.4gs",
                             sp.step.mp_pct, sp.step.tp, sp.step.ts2);
                } else {
                    snprintf(line, sizeof(line), "ts(2%%) = %.4g s", sp.step.ts2);
                }
            } else {
                const int pz = idx - (3 + n_step);
                if (pz < sp.n_poles) {
                    snprintf(line, sizeof(line), "Pole %d: %.5g %+.5gj", pz + 1, sp.poles[pz].re, sp.poles[pz].im);
                } else {
                    const int zi = pz - sp.n_poles;
                    snprintf(line, sizeof(line), "Zero %d: %.5g %+.5gj", zi + 1, sp.zeros[zi].re, sp.zeros[zi].im);
                }
            }
            d->drawTextClipped(16, kContentY + 13 + r * row_h, kW - 32, 12U,
                               (idx == 0) ? kColAccent : kColInk, -1, line);
        }
        const char *sk[6] = {"", "", "->Calc", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, -1, false, pressed_sk);
        return;
    }
    drawSystemsPlot(d, st, pressed_sk);
}

// --- Tab 2: Block Diagram Auto-Reducer (Color Spine Schematic + Mason Steps) ---

const char *blockTmplTitle(int idx, bool zh) noexcept {
    const BlockTemplateInfo *t = block_template_info(idx);
    if (!t) return "";
    return (zh && t->name_zh) ? t->name_zh : t->name_en;
}

void drawBlockDiagram(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    const int diag_y0 = kContentY;
    const int diag_y1 = kSoftY - 21;

    BlockDiagramLayout &lay = st.b_layout;
    block_compute_layout(st.b_graph, kW, diag_y0 + 4, diag_y1 - 4, lay);

    int x_off = 0;
    if (lay.total_w > kW) {
        const int sel = (st.b_sel_branch >= 0 && st.b_sel_branch < st.b_graph.branch_count)
                            ? st.b_sel_branch : 0;
        const int focus_x = (lay.routes[sel].x0 + lay.routes[sel].x1) / 2;
        x_off = kW / 2 - focus_x;
        if (x_off > 0) x_off = 0;
        if (x_off < kW - lay.total_w) x_off = kW - lay.total_w;
    }

    d->setClip(0, diag_y0, kW - 1, diag_y1);
    d->fillRect(0, diag_y0, kW, diag_y1 - diag_y0 + 1, kColPaper);

    // 1. Branches
    for (uint8_t i = 0U; i < st.b_graph.branch_count; ++i) {
        const BlockBranch &b = st.b_graph.branches[i];
        const BlockBranchRoute &r = lay.routes[i];
        const bool sel = (static_cast<int>(i) == st.b_sel_branch);
        const int x0 = r.x0 + x_off;
        const int x1 = r.x1 + x_off;
        const int sy = lay.spine_y;

        if (r.kind == BranchRouteKind::Spine) {
            const uint16_t line_col = sel ? kColAccent : kColInk;
            d->drawHLine(x0, x1, sy, line_col);
            const int mid = (x0 + x1) / 2;
            const int bw = (x1 - x0) - 16;
            if (bw >= 18) {
                d->drawRoundRectR(mid - bw / 2, sy - 10, bw, 20, 4,
                                  sel ? kColAccent : kColBorderStrong,
                                  sel ? kColAccent : kColWhite);
                char gbuf[24];
                snprintf(gbuf, sizeof(gbuf), "%s%s", b.sign < 0 ? "-" : "", b.gain);
                d->drawTextCentered(mid - bw / 2 + 2, sy - 4, bw - 4, 8U,
                                    sel ? kColWhite : kColInk, -1, gbuf);
            }
            // Arrowhead
            d->drawLine(x1 - 8, sy - 3, x1 - 4, sy, line_col);
            d->drawLine(x1 - 8, sy + 3, x1 - 4, sy, line_col);
        } else {
            const uint16_t arc_col = (r.kind == BranchRouteKind::Feedforward) ? kColAccent
                                   : (b.sign < 0) ? kColDanger : kColSuccess;
            const int ay = r.arc_y;
            if (r.kind == BranchRouteKind::SelfLoop) {
                d->drawVLine(x0 - 8, sy + 4, ay, arc_col);
                d->drawVLine(x0 + 8, sy + 4, ay, arc_col);
                d->drawHLine(x0 - 8, x0 + 8, ay, arc_col);
            } else {
                d->drawVLine(x0, sy, ay, arc_col);
                d->drawVLine(x1, sy, ay, arc_col);
                if (sel) d->drawLineThick(x0, ay, x1, ay, arc_col);
                else     d->drawHLine(x0, x1, ay, arc_col);
                const int dir = (ay < sy) ? -1 : +1;
                d->drawLine(x1 - 3, sy + dir * 8, x1, sy + dir * 4, arc_col);
                d->drawLine(x1 + 3, sy + dir * 8, x1, sy + dir * 4, arc_col);
            }
            char gbuf[24];
            snprintf(gbuf, sizeof(gbuf), "%s%s", b.sign < 0 ? "-" : "+", b.gain);
            const int mid = (x0 + x1) / 2;
            const int tw = d->measureTextPx(gbuf, 8U) + 8;
            d->drawRoundRectR(mid - tw / 2, ay - 6, tw, 12, 3,
                              arc_col, sel ? arc_col : kColWhite);
            d->drawTextRaw(mid - tw / 2 + 4, ay - 4, 8U, sel ? kColWhite : arc_col, -1, gbuf);
        }
    }

    // 2. Nodes
    for (uint8_t i = 0U; i < lay.node_count; ++i) {
        const int nx = lay.nodes[i].x + x_off;
        const int ny = lay.nodes[i].y;
        const bool is_in = (i == st.b_graph.in_node);
        const bool is_out = (i == st.b_graph.out_node);
        if (lay.nodes[i].is_sum) {
            d->drawRoundRectR(nx - 5, ny - 5, 11, 11, 4, kColInk, kColWhite);
            d->drawLine(nx - 3, ny - 3, nx + 3, ny + 3, kColInk);
            d->drawLine(nx - 3, ny + 3, nx + 3, ny - 3, kColInk);
        } else {
            d->drawRoundRectR(nx - 3, ny - 3, 7, 7, 2,
                              is_in ? kColAccent : (is_out ? kColSuccess : kColInk),
                              lay.nodes[i].is_takeoff ? kColInk : kColWhite);
        }
        char nlbl[6];
        if (is_in)       snprintf(nlbl, sizeof(nlbl), "R%u", static_cast<unsigned>(i + 1U));
        else if (is_out) snprintf(nlbl, sizeof(nlbl), "C%u", static_cast<unsigned>(i + 1U));
        else             snprintf(nlbl, sizeof(nlbl), "%u", static_cast<unsigned>(i + 1U));
        d->drawTextCentered(nx - 10, ny - 17, 20, 8U,
                            is_in ? kColAccent : (is_out ? kColSuccess : kColMuted), -1, nlbl);
    }
    d->resetClip();

    // Footer status strip
    d->fillRect(0, diag_y1 + 1, kW, 20, kColWhite);
    d->drawHLine(0, kW - 1, diag_y1 + 1, kColBorder);
    char bbar[80];
    if (st.b_graph.branch_count > 0U && st.b_sel_branch < st.b_graph.branch_count) {
        const BlockBranch &b = st.b_graph.branches[st.b_sel_branch];
        snprintf(bbar, sizeof(bbar), "[%d/%u] %u -> %u  (%c%s)   R=N%u  C=N%u",
                 st.b_sel_branch + 1, static_cast<unsigned>(st.b_graph.branch_count),
                 static_cast<unsigned>(b.from + 1U), static_cast<unsigned>(b.to + 1U),
                 b.sign < 0 ? '-' : '+', b.gain,
                 static_cast<unsigned>(st.b_graph.in_node + 1U),
                 static_cast<unsigned>(st.b_graph.out_node + 1U));
    } else {
        snprintf(bbar, sizeof(bbar), "Empty graph");
    }
    d->drawTextClipped(8, diag_y1 + 6, kW - 16, 8U, kColInk, -1, bbar);

    const char *sk[6] = {"+Ser", "+Fb", zh ? "模板" : "Tmpl", "R/C",
                         zh ? "化简" : "Solve", zh ? "编辑" : "Edit"};
    d->drawSoftkeyBar(sk, 4, false, pressed_sk);
}

void drawBlock(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    if (st.b_view == BlockView::Templates) {
        drawGrid2x4(d, st.b_tmpl_grid, blockTmplTitle, zh);
        const char *sk[6] = {zh ? "载入" : "Load", "", "", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    if (st.b_view == BlockView::EditBranch) {
        char hdr[56];
        snprintf(hdr, sizeof(hdr), "%s (Nodes 1..%u)",
                 st.b_edit_idx >= 0 ? (zh ? "编辑支路" : "Edit Branch")
                                    : (zh ? "新增支路" : "Add Branch"),
                 static_cast<unsigned>(st.b_graph.node_count));
        d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, kColInk, hdr);
        const char *lbl[4] = {"From", "To", "Sign", "Gain"};
        st.b_branch_form.ensure_visible(4U);
        drawFormFields(d, st.b_branch_form, lbl, nullptr, kContentY + 26, 4);
        const char *sk[6] = {zh ? "保存" : "Save", "s", "(s+", "+/-",
                             st.b_edit_idx >= 0 ? (zh ? "删除" : "Del") : "",
                             zh ? "取消" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk, st.b_edit_idx >= 0 ? 4 : -1);
        return;
    }
    if (st.b_view == BlockView::Nodes) {
        d->drawTextClippedBold(8, kContentY + 8, kW - 16, 12U, kColInk,
                               zh ? "设置传递函数输入 (R/N) / 输出 (C/E) 节点"
                                  : "Select Input (R/N) & Output (C/E) Nodes");
        for (int r = 0; r < 2; ++r) {
            const int y = kContentY + 36 + r * 38;
            const bool foc = (st.b_nodes_focus == static_cast<uint8_t>(r));
            d->drawRoundRectR(12, y, kW - 24, 30, 6,
                              foc ? kColAccent : kColBorder,
                              foc ? kColAccentSoft : kColWhite);
            char buf[48];
            const unsigned nd = (r == 0) ? (st.b_graph.in_node + 1U) : (st.b_graph.out_node + 1U);
            snprintf(buf, sizeof(buf), "%s :   <  Node %u / %u  >",
                     (r == 0) ? "Input  (R/N)" : "Output (C/E)",
                     nd, static_cast<unsigned>(st.b_graph.node_count));
            d->drawTextCentered(16, y + 9, kW - 32, 12U, foc ? kColAccent : kColInk, -1, buf);
        }
        const char *sk[6] = {zh ? "化简" : "Solve", "", "", "", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    if (st.b_view == BlockView::Result && st.b_res) {
        const BlockSolveResult &r = *st.b_res;
        char hdr[72];
        snprintf(hdr, sizeof(hdr), "T = N%u / N%u    P:%u  L:%u  NT:%u%s",
                 static_cast<unsigned>(st.b_graph.out_node + 1U),
                 static_cast<unsigned>(st.b_graph.in_node + 1U),
                 static_cast<unsigned>(r.path_count),
                 static_cast<unsigned>(r.loop_count),
                 static_cast<unsigned>(r.pair_count),
                 st.is_cas_busy() ? "  [CAS..]" : "");
        d->drawTextClippedBold(8, kContentY + 6, kW - 16, 12U, kColAccent, hdr);

        d->drawRoundRectR(8, kContentY + 24, kW - 16, kContentH - 46, 6, kColBorder, kColWhite);
        if (st.b_show_steps && r.status == BlockSolveStatus::Ok) {
            const int n_pairs = (r.pair_count < kBlockMaxPairsShown) ? r.pair_count : kBlockMaxPairsShown;
            const int total = static_cast<int>(r.path_count) + static_cast<int>(r.loop_count) + n_pairs + 1;
            constexpr int row_h = 16;
            const int vis = (kContentH - 56) / row_h;
            if (st.b_steps_scroll > total - vis) st.b_steps_scroll = (total > vis) ? (total - vis) : 0;
            if (st.b_steps_scroll < 0) st.b_steps_scroll = 0;
            char line[80];
            for (int row = 0; row < vis; ++row) {
                const int idx = st.b_steps_scroll + row;
                if (idx >= total) break;
                if (idx < r.path_count) {
                    snprintf(line, sizeof(line), "P%d = %s   (D%d = %s)",
                             idx + 1, r.paths[idx].expr, idx + 1, r.paths[idx].cofactor);
                } else if (idx < r.path_count + r.loop_count) {
                    const int li = idx - r.path_count;
                    snprintf(line, sizeof(line), "L%d = %s", li + 1, r.loops[li].expr);
                } else if (idx < r.path_count + r.loop_count + n_pairs) {
                    const int pi = idx - r.path_count - r.loop_count;
                    snprintf(line, sizeof(line), "NT%d: (L%u, L%u)",
                             pi + 1, static_cast<unsigned>(r.pairs[pi].a + 1U),
                             static_cast<unsigned>(r.pairs[pi].b + 1U));
                } else {
                    snprintf(line, sizeof(line), "Delta = %s", r.delta_expr);
                }
                d->drawTextClipped(14, kContentY + 30 + row * row_h, kW - 28, 12U, kColInk, -1, line);
            }
        } else {
            const char *tf = st.block_best_tf();
            const int cpl = (kW - 36) / 6;
            const size_t len = strlen(tf);
            for (int l = 0; l < 6; ++l) {
                const size_t off = static_cast<size_t>(l * cpl);
                if (off >= len) break;
                char chunk[56]{};
                size_t cn = len - off;
                if (cn > static_cast<size_t>(cpl)) cn = static_cast<size_t>(cpl);
                if (cn >= sizeof(chunk)) cn = sizeof(chunk) - 1U;
                memcpy(chunk, tf + off, cn);
                chunk[cn] = '\0';
                d->drawTextRaw(16, kContentY + 34 + l * 16, 12U, kColInk, -1, chunk);
            }
        }
        const char *sub = st.b_giac_ok
                              ? (zh ? "Giac 有理化简完成 (F1 梅森步骤 / F3->Calc / F4 Bode)"
                                    : "Simplified via Giac (F1 Steps / F3->Calc / F4 Bode)")
                              : (st.is_cas_busy() ? (zh ? "正在用 Giac 化简... 按 ESC 取消"
                                                        : "Simplifying via Giac... ESC to cancel")
                                                 : (zh ? "梅森公式原式 (F1 查看步骤)"
                                                       : "Mason raw formula (F1 Steps)"));
        d->drawTextClipped(8, kSoftY - 16, kW - 16, 12U, kColMuted, -1, sub);

        const char *sk[6] = {st.b_show_steps ? (zh ? "结果" : "Res") : (zh ? "步骤" : "Steps"),
                             "", "->Calc", "Bode", "", zh ? "返回" : "Back"};
        d->drawSoftkeyBar(sk, 0, false, pressed_sk);
        return;
    }
    drawBlockDiagram(d, st, pressed_sk);
}

// --- Tab 3: Circuit / Phasor / RLC / TransLine / Divider ---

void drawCircuit(PrimeDisplay *d, EeState &st, int pressed_sk) noexcept {
    const bool zh = st.chinese;
    char hdr[64];
    if (st.c_tool == CircuitTool::Phasor) {
        snprintf(hdr, sizeof(hdr), "%s   [Op: %s]",
                 EeState::circuit_tool_label(st.c_tool, zh),
                 EeState::phasor_op_label(st.c_phasor_op));
    } else if (st.c_tool == CircuitTool::Rlc) {
        snprintf(hdr, sizeof(hdr), "%s   [%s]",
                 EeState::circuit_tool_label(st.c_tool, zh),
                 st.c_rlc_parallel ? (zh ? "并联 Parallel" : "Parallel")
                                   : (zh ? "串联 Series" : "Series"));
    } else {
        snprintf(hdr, sizeof(hdr), "%s", EeState::circuit_tool_label(st.c_tool, zh));
    }
    d->drawTextClippedBold(8, kContentY + 5, kW - 16, 12U, kColAccent, hdr);

    const char *labels[3]{};
    const char *units[3]{};
    if (st.c_tool == CircuitTool::Phasor) {
        labels[0] = "Z1"; labels[1] = "Z2";
    } else if (st.c_tool == CircuitTool::Rlc) {
        labels[0] = "R"; units[0] = "Ohm";
        labels[1] = "L"; units[1] = "H";
        labels[2] = "C"; units[2] = "F";
    } else if (st.c_tool == CircuitTool::TransLine) {
        labels[0] = "Z0"; units[0] = "Ohm";
        labels[1] = "ZL"; units[1] = "Ohm";
        labels[2] = "l/lam";
    } else {
        labels[0] = "Vin"; units[0] = "V";
        labels[1] = "R1";  units[1] = "Ohm";
        labels[2] = "R2";  units[2] = "Ohm";
    }

    drawFormFields(d, st.c_form, labels, units, kContentY + 24, 3);

    const int ry = kContentY + 24 + st.c_form.count * 26 + 4;
    const int rh = kSoftY - ry - 6;
    if (rh >= 36) {
        d->drawRoundRectR(8, ry, kW - 16, rh, 6, kColAccentBorder, kColWhite);
        char l1[72]{}, l2[72]{}, l3[72]{};
        if (st.c_tool == CircuitTool::Phasor) {
            if (st.c_phasor_ok) {
                char r1[32], p1[32];
                format_rect(st.c_zres, r1, sizeof(r1));
                format_polar(st.c_zres, p1, sizeof(p1));
                snprintf(l1, sizeof(l1), "Rect = %s", r1);
                snprintf(l2, sizeof(l2), "Polar = %s", p1);
                if (st.c_y1_ok) {
                    char ys[32];
                    format_rect(st.c_y1, ys, sizeof(ys));
                    snprintf(l3, sizeof(l3), "Y1 = 1/Z1 = %s S", ys);
                }
            } else {
                snprintf(l1, sizeof(l1), "Syntax: 50+20j, -j10k, 10<30");
            }
        } else if (st.c_tool == CircuitTool::Rlc) {
            if (st.c_rlc.valid) {
                char f0s[20], bws[20], x0s[20], fl[20], fh[20];
                calcEeFormatEngScalar(st.c_rlc.f0, f0s, sizeof(f0s));
                calcEeFormatEngScalar(st.c_rlc.bw, bws, sizeof(bws));
                calcEeFormatEngScalar(st.c_rlc.x0, x0s, sizeof(x0s));
                calcEeFormatEngScalar(st.c_rlc.f_lo, fl, sizeof(fl));
                calcEeFormatEngScalar(st.c_rlc.f_hi, fh, sizeof(fh));
                snprintf(l1, sizeof(l1), "f0 = %sHz   Q = %.4g   zeta = %.3g", f0s, st.c_rlc.q, st.c_rlc.zeta);
                snprintf(l2, sizeof(l2), "BW = %sHz   X0 = %sOhm", bws, x0s);
                snprintf(l3, sizeof(l3), "fL = %sHz   fH = %sHz", fl, fh);
            } else {
                snprintf(l1, sizeof(l1), "Enter positive R, L, C (e.g. 100, 10m, 1u)");
            }
        } else if (st.c_tool == CircuitTool::TransLine) {
            if (st.c_tl.valid) {
                snprintf(l1, sizeof(l1), "Gamma = %.4f < %.1f deg   VSWR = %.4g",
                         st.c_tl.gamma_mag, st.c_tl.gamma_deg, st.c_tl.vswr);
                snprintf(l2, sizeof(l2), "RL = %.2f dB   ML = %.2f dB", st.c_tl.rl_db, st.c_tl.ml_db);
                if (st.c_tl.zin_open) snprintf(l3, sizeof(l3), "Zin = Open circuit (inf)");
                else {
                    char zs[32];
                    format_rect(st.c_tl.zin, zs, sizeof(zs));
                    snprintf(l3, sizeof(l3), "Zin = %s Ohm", zs);
                }
            } else {
                snprintf(l1, sizeof(l1), "Enter Z0 > 0, ZL (rect/polar), l/lambda");
            }
        } else {
            if (st.c_div.valid) {
                char rts[20], is[20], ps[20], e1[20], e2[20];
                calcEeFormatEngScalar(st.c_div.rth, rts, sizeof(rts));
                calcEeFormatEngScalar(st.c_div.current, is, sizeof(is));
                calcEeFormatEngScalar(st.c_div.p_r1 + st.c_div.p_r2, ps, sizeof(ps));
                calcEeFormatEngScalar(st.c_div.e24_r1, e1, sizeof(e1));
                calcEeFormatEngScalar(st.c_div.e24_r2, e2, sizeof(e2));
                snprintf(l1, sizeof(l1), "Vout = %.5g V   Rth = %sOhm", st.c_div.vout, rts);
                snprintf(l2, sizeof(l2), "I = %sA   Ptot = %sW", is, ps);
                snprintf(l3, sizeof(l3), "Nearest E24: R1 ~ %s   R2 ~ %s", e1, e2);
            } else {
                snprintf(l1, sizeof(l1), "Enter Vin, R1 > 0, R2 > 0");
            }
        }
        d->drawTextClipped(14, ry + 7, kW - 28, 12U, kColInk, -1, l1);
        if (rh >= 44 && l2[0]) d->drawTextClipped(14, ry + 24, kW - 28, 12U, kColText, -1, l2);
        if (rh >= 60 && l3[0]) d->drawTextClipped(14, ry + 41, kW - 28, 12U, kColMuted, -1, l3);
    }

    const char *m2 = (st.c_tool == CircuitTool::Phasor) ? EeState::phasor_op_label(st.c_phasor_op)
                   : (st.c_tool == CircuitTool::Rlc) ? (st.c_rlc_parallel ? "Par" : "Ser") : "";
    const char *m3 = (st.c_tool == CircuitTool::Phasor || st.c_tool == CircuitTool::TransLine) ? "j / <" : "";
    const char *sk[6] = {zh ? "工具" : "Tool", m2, m3, zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home"};
    d->drawSoftkeyBar(sk, 0, false, pressed_sk);
}

void renderPrimeEe(PrimeDisplay *d, EeState &st,
                   const flint::input::StickyModifier &mod, int pressed_sk) noexcept {
    d->clear(kColPaper);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case EeTab::Formulas: drawFormulas(d, st, pressed_sk); break;
    case EeTab::Systems:  drawSystems(d, st, pressed_sk);  break;
    case EeTab::Block:    drawBlock(d, st, pressed_sk);    break;
    case EeTab::Circuit:  drawCircuit(d, st, pressed_sk);  break;
    default: break;
    }
    if (st.toast[0] != '\0') d->drawToast(st.toast);
    d->flush();
}

// Form & grid helpers (shared logic with classic)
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
    if (txt) {
        edited = form.insert(txt);
        if (csh) mod.consume_shift();
        return true;
    }
    return false;
}

bool handleGridNav(GridMenuState &g, flint::pal::Key key, int &chosen_out) noexcept {
    using K = flint::pal::Key;
    chosen_out = -1;
    switch (key) {
    case K::Left:  return g.move_left();
    case K::Right: return g.move_right();
    case K::Up:    return g.move_up();
    case K::Down:  return g.move_down();
    case K::Enter:
    case K::F1:    chosen_out = g.sel; return true;
    default: break;
    }
    const int d = flint::ui::key_to_digit(key);
    if (d >= 0) {
        const int idx = g.digit_to_index(d);
        if (idx >= 0) {
            g.set_sel(static_cast<uint8_t>(idx));
            chosen_out = idx;
            return true;
        }
    }
    return false;
}

void dispatchKey(EeState &st, flint::pal::Key key,
                 flint::input::StickyModifier &mod, uint32_t now_ms) noexcept {
    using K = flint::pal::Key;
    if (key == K::Shift) { mod.toggle_primary_shift(); st.dirty = true; return; }
    if (key == K::Alpha) { mod.cycle_alpha(); st.dirty = true; return; }

    const bool sh = mod.has_shift();
    if (sh && key == K::On) { st.exit_state = EeExit::Shutdown; return; }
    if (key == K::Home) { st.exit_state = EeExit::Home; return; }
    if (st.is_cas_busy() && (key == K::On || key == K::Esc)) { st.cancel_cas(now_ms); return; }

    if (key == K::Views) {
        const uint8_t nt = static_cast<uint8_t>((static_cast<uint8_t>(st.tab) + 1U) % 4U);
        st.open_tab(static_cast<EeTab>(nt));
        return;
    }
    if (sh && (key == K::F1 || key == K::F2 || key == K::F3 || key == K::F4)) {
        const uint8_t idx = (key == K::F1) ? 0U : (key == K::F2) ? 1U : (key == K::F3) ? 2U : 3U;
        mod.consume_shift();
        st.open_tab(static_cast<EeTab>(idx));
        return;
    }

    if (st.tab == EeTab::Formulas) {
        if (st.f_view == FormulaView::CatGrid) {
            int chosen = -1;
            if (handleGridNav(st.f_cat_grid, key, chosen)) {
                if (chosen >= 0) st.formula_select_cat(static_cast<uint8_t>(chosen));
                st.dirty = true;
            } else if (key == K::F2) {
                st.formula_select_cat(EE_CAT_ALL);
            } else if (key == K::F6 || key == K::On || key == K::Esc) {
                st.exit_state = EeExit::Home;
            }
            return;
        }
        if (st.f_view == FormulaView::List) {
            if (key == K::Up && st.f_list_sel > 0) { --st.f_list_sel; st.dirty = true; return; }
            if (key == K::Down && st.f_list_sel + 1 < st.f_match_count) { ++st.f_list_sel; st.dirty = true; return; }
            if (key == K::Enter || key == K::F1) {
                if (st.f_match_count > 0) st.formula_open_entry(st.f_matches[st.f_list_sel]);
                return;
            }
            if (key == K::F2) { st.f_query[0] = '\0'; st.f_query_len = 0U; st.formula_refresh_filter(); return; }
            if (key == K::F5 || key == K::F6 || key == K::On || key == K::Esc) {
                st.f_view = FormulaView::CatGrid; st.dirty = true; return;
            }
            if (key == K::Backspace && st.f_query_len > 0U) {
                st.f_query[--st.f_query_len] = '\0'; st.formula_refresh_filter(); return;
            }
            const char ch = flint::pal::keymap::alpha_char(key, false);
            if (ch != '\0' && st.f_query_len + 1U < sizeof(st.f_query)) {
                st.f_query[st.f_query_len++] = ch;
                st.f_query[st.f_query_len] = '\0';
                st.formula_refresh_filter();
            }
            return;
        }
        if (key == K::Enter || key == K::F1) { (void)st.formula_begin_solve(now_ms); return; }
        if (key == K::F2) { st.f_form.clear_active(); st.dirty = true; return; }
        if (key == K::F3) { (void)st.formula_send_to_calc(); return; }
        if (key == K::F4) { (void)st.formula_open_plot(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) { st.f_view = FormulaView::List; st.dirty = true; return; }
        bool edited = false;
        if (handleFormKey(st.f_form, key, mod, 4U, edited)) st.dirty = true;
        return;
    }

    if (st.tab == EeTab::Systems) {
        if (st.s_view == SystemsView::Presets) {
            int chosen = -1;
            if (handleGridNav(st.s_preset_grid, key, chosen)) {
                if (chosen >= 0) {
                    const SysTfPreset *p = calcSysPresetGet(chosen);
                    if (p) (void)st.sys_load_expr(p->expr, now_ms, true);
                }
                st.dirty = true;
            } else if (key == K::F6 || key == K::On || key == K::Esc) {
                st.s_view = SystemsView::Plot; st.dirty = true;
            }
            return;
        }
        if (st.s_view == SystemsView::EditTf) {
            if (key == K::Enter || key == K::F1) { (void)st.sys_load_expr(st.s_tf_form.field(0U), now_ms, true); return; }
            if (key == K::F2) { st.s_tf_form.insert("s"); st.dirty = true; return; }
            if (key == K::F3) { st.s_tf_form.insert("(s+"); st.dirty = true; return; }
            if (key == K::F4) { st.s_tf_form.insert(")/"); st.dirty = true; return; }
            if (key == K::F5) { st.s_tf_form.clear_active(); st.dirty = true; return; }
            if (key == K::F6 || key == K::On || key == K::Esc) { st.s_view = SystemsView::Plot; st.dirty = true; return; }
            bool edited = false;
            if (handleFormKey(st.s_tf_form, key, mod, 1U, edited)) st.dirty = true;
            return;
        }
        if (st.s_view == SystemsView::Info) {
            if (key == K::Up && st.sys && st.sys->info_scroll > 0) { --st.sys->info_scroll; st.dirty = true; }
            else if (key == K::Down && st.sys) { ++st.sys->info_scroll; st.dirty = true; }
            else if (key == K::F3) { st.sys_send_to_calc(); }
            else if (key == K::F6 || key == K::On || key == K::Esc) { st.s_view = SystemsView::Plot; st.dirty = true; }
            return;
        }
        if (!st.sys) return;
        switch (key) {
        case K::Left:  st.sys_trace_move(sh ? -8 : -1); if (sh) mod.consume_shift(); break;
        case K::Right: st.sys_trace_move(sh ? 8 : 1);   if (sh) mod.consume_shift(); break;
        case K::Up:
            if (st.sys->kind == SYSPLOT_RLOCUS && st.sys->rlocus.n_branches > 0) {
                st.sys->rl_branch = (st.sys->rl_branch + 1) % st.sys->rlocus.n_branches;
                st.dirty = true;
            } else {
                st.sys_zoom(true);
            }
            break;
        case K::Down:
            if (st.sys->kind == SYSPLOT_RLOCUS && st.sys->rlocus.n_branches > 0) {
                st.sys->rl_branch = (st.sys->rl_branch + st.sys->rlocus.n_branches - 1) % st.sys->rlocus.n_branches;
                st.dirty = true;
            } else {
                st.sys_zoom(false);
            }
            break;
        case K::Plus:        st.sys_zoom(true); break;
        case K::Subtraction: st.sys_zoom(false); break;
        case K::F1: {
            const uint8_t nk = static_cast<uint8_t>((static_cast<uint8_t>(st.sys->kind) + 1U) % 3U);
            st.sys_set_kind(static_cast<SysPlotKind>(nk));
            break;
        }
        case K::F2:
        case K::Symb:
            st.s_tf_form.reset(1U);
            st.s_tf_form.set_field(0U, st.sys->expr);
            st.s_view = SystemsView::EditTf;
            st.dirty = true;
            break;
        case K::F3: st.s_view = SystemsView::Presets; st.dirty = true; break;
        case K::F4: st.s_view = SystemsView::Info; st.dirty = true; break;
        case K::F5:
            if (st.sys->kind == SYSPLOT_BODE && !sh) { st.sys->use_hz = !st.sys->use_hz; st.dirty = true; }
            else { if (sh) mod.consume_shift(); st.sys_send_to_calc(); }
            break;
        case K::F6: case K::On: case K::Esc: st.exit_state = EeExit::Home; break;
        default: break;
        }
        return;
    }

    if (st.tab == EeTab::Block) {
        if (st.b_view == BlockView::Templates) {
            int chosen = -1;
            if (handleGridNav(st.b_tmpl_grid, key, chosen)) {
                if (chosen >= 0) st.block_load_tmpl(chosen);
                st.dirty = true;
            } else if (key == K::F6 || key == K::On || key == K::Esc) {
                st.b_view = BlockView::Diagram; st.dirty = true;
            }
            return;
        }
        if (st.b_view == BlockView::EditBranch) {
            if (key == K::Enter || key == K::F1) { (void)st.block_commit_branch(now_ms); return; }
            if (key == K::F2) { st.b_branch_form.insert("s"); st.dirty = true; return; }
            if (key == K::F3) { st.b_branch_form.insert("(s+"); st.dirty = true; return; }
            if (key == K::F4) {
                const char *cur = st.b_branch_form.field(2U);
                st.b_branch_form.set_field(2U, (cur[0] == '-') ? "+" : "-");
                st.dirty = true;
                return;
            }
            if (key == K::F5 && st.b_edit_idx >= 0) { (void)st.block_delete_branch(st.b_edit_idx); return; }
            if (key == K::F6 || key == K::On || key == K::Esc) { st.b_view = BlockView::Diagram; st.dirty = true; return; }
            bool edited = false;
            if (handleFormKey(st.b_branch_form, key, mod, 4U, edited)) st.dirty = true;
            return;
        }
        if (st.b_view == BlockView::Nodes) {
            if (key == K::Up || key == K::Down) { st.b_nodes_focus = static_cast<uint8_t>(1U - st.b_nodes_focus); st.dirty = true; return; }
            if (key == K::Left || key == K::Right) {
                uint8_t &nd = (st.b_nodes_focus == 0U) ? st.b_graph.in_node : st.b_graph.out_node;
                const uint8_t n = st.b_graph.node_count;
                if (n > 0U) {
                    nd = (key == K::Left) ? static_cast<uint8_t>((nd + n - 1U) % n)
                                          : static_cast<uint8_t>((nd + 1U) % n);
                    st.dirty = true;
                }
                return;
            }
            if (key == K::Enter || key == K::F1) { (void)st.block_run_solve(now_ms); return; }
            if (key == K::F6 || key == K::On || key == K::Esc) { st.b_view = BlockView::Diagram; st.dirty = true; return; }
            return;
        }
        if (st.b_view == BlockView::Result) {
            if (key == K::F1) { st.b_show_steps = !st.b_show_steps; st.dirty = true; return; }
            if (key == K::Up && st.b_show_steps && st.b_steps_scroll > 0) { --st.b_steps_scroll; st.dirty = true; return; }
            if (key == K::Down && st.b_show_steps) { ++st.b_steps_scroll; st.dirty = true; return; }
            if (key == K::F3) { (void)st.block_send_to_calc(); return; }
            if (key == K::F4) { (void)st.block_send_to_bode(now_ms); return; }
            if (key == K::F6 || key == K::On || key == K::Esc) { st.b_view = BlockView::Diagram; st.dirty = true; return; }
            return;
        }
        switch (key) {
        case K::Left: case K::Up:
            if (st.b_graph.branch_count > 0U) {
                st.b_sel_branch = (st.b_sel_branch + st.b_graph.branch_count - 1) % st.b_graph.branch_count;
                st.dirty = true;
            }
            break;
        case K::Right: case K::Down:
            if (st.b_graph.branch_count > 0U) {
                st.b_sel_branch = (st.b_sel_branch + 1) % st.b_graph.branch_count;
                st.dirty = true;
            }
            break;
        case K::F1: st.block_append_series(); break;
        case K::F2: st.block_begin_add_feedback(); break;
        case K::F3: st.b_view = BlockView::Templates; st.dirty = true; break;
        case K::F4: st.b_view = BlockView::Nodes; st.dirty = true; break;
        case K::F5: (void)st.block_run_solve(now_ms); break;
        case K::Enter: case K::F6: st.block_begin_edit_branch(st.b_sel_branch); break;
        case K::Backspace:
            if (st.b_graph.branch_count > 1U) (void)st.block_delete_branch(st.b_sel_branch);
            break;
        case K::On: case K::Esc: st.exit_state = EeExit::Home; break;
        default: break;
        }
        return;
    }

    // Tab 3: Circuit
    if (key == K::F1) {
        const uint8_t nt = static_cast<uint8_t>((static_cast<uint8_t>(st.c_tool) + 1U) %
                                                static_cast<uint8_t>(CircuitTool::Count));
        st.circuit_select_tool(static_cast<CircuitTool>(nt));
        return;
    }
    if (key == K::F2) { st.circuit_cycle_mode(); return; }
    if (key == K::F3 && (st.c_tool == CircuitTool::Phasor || st.c_tool == CircuitTool::TransLine)) {
        const char *cur = st.c_form.field(st.c_form.focus);
        st.c_form.insert(strchr(cur, 'j') ? "<" : "j");
        st.circuit_recompute();
        st.dirty = true;
        return;
    }
    if (key == K::F4) { st.c_form.clear_active(); st.circuit_recompute(); st.dirty = true; return; }
    if (key == K::F5) { (void)st.circuit_send_to_calc(); return; }
    if (key == K::F6 || key == K::On || key == K::Esc) { st.exit_state = EeExit::Home; return; }
    if (key == K::Enter) { st.circuit_recompute(); st.dirty = true; return; }
    bool edited = false;
    if (handleFormKey(st.c_form, key, mod, 3U, edited)) {
        if (edited) st.circuit_recompute();
        st.dirty = true;
    }
}

void dispatchTouchTap(EeState &st, int tx, int ty,
                      flint::input::StickyModifier &mod, uint32_t now_ms) noexcept {
    // 1. Top tab pills
    if (ty >= kTopY && ty < kTopY + kTopH) {
        for (int i = 0; i < 4; ++i) {
            if (tx >= g_tab_rects[i].x && tx < g_tab_rects[i].x + g_tab_rects[i].w) {
                st.open_tab(static_cast<EeTab>(i));
                return;
            }
        }
        return;
    }
    // 2. Content area taps
    if (st.tab == EeTab::Formulas) {
        if (st.f_view == FormulaView::CatGrid) {
            const int idx = hitTestGrid2x4(st.f_cat_grid, tx, ty);
            if (idx >= 0) { st.f_cat_grid.set_sel(static_cast<uint8_t>(idx)); st.formula_select_cat(static_cast<uint8_t>(idx)); }
        } else if (st.f_view == FormulaView::List && ty >= kContentY + 30 && ty < kSoftY) {
            const int idx = st.f_list_scroll + (ty - (kContentY + 30)) / 22;
            if (idx >= 0 && idx < st.f_match_count) {
                if (idx == st.f_list_sel) st.formula_open_entry(st.f_matches[idx]);
                else { st.f_list_sel = idx; st.dirty = true; }
            }
        } else if (st.f_view == FormulaView::Solve && ty >= kContentY + 34 && ty < kSoftY - 30) {
            const int r = (ty - (kContentY + 34)) / 26;
            const uint8_t idx = static_cast<uint8_t>(st.f_form.scroll + r);
            if (idx < st.f_form.count) { st.f_form.set_focus(idx, 4U); st.dirty = true; }
        }
    } else if (st.tab == EeTab::Systems) {
        if (st.s_view == SystemsView::Presets) {
            const int idx = hitTestGrid2x4(st.s_preset_grid, tx, ty);
            if (idx >= 0) {
                const SysTfPreset *p = calcSysPresetGet(idx);
                if (p) (void)st.sys_load_expr(p->expr, now_ms, true);
            }
        } else if (st.s_view == SystemsView::Plot && st.sys && ty >= kContentY && ty < kSoftY - 19) {
            const int n = (st.sys->kind == SYSPLOT_BODE) ? SYS_BODE_N
                        : (st.sys->kind == SYSPLOT_RLOCUS) ? SYS_RL_STEPS : SYS_NYQ_N;
            int idx = roundPx((static_cast<double>(tx - 6) / static_cast<double>(kW - 13)) * (n - 1));
            if (idx < 0) idx = 0;
            if (idx >= n) idx = n - 1;
            st.sys->trace_idx = idx;
            st.dirty = true;
        }
    } else if (st.tab == EeTab::Block) {
        if (st.b_view == BlockView::Templates) {
            const int idx = hitTestGrid2x4(st.b_tmpl_grid, tx, ty);
            if (idx >= 0) st.block_load_tmpl(idx);
        } else if (st.b_view == BlockView::EditBranch && ty >= kContentY + 26 && ty < kSoftY) {
            const int r = (ty - (kContentY + 26)) / 26;
            if (r >= 0 && r < 4) { st.b_branch_form.set_focus(static_cast<uint8_t>(r), 4U); st.dirty = true; }
        } else if (st.b_view == BlockView::Diagram && ty >= kContentY && ty < kSoftY - 21) {
            if (st.b_graph.branch_count > 0U) {
                st.b_sel_branch = (st.b_sel_branch + 1) % st.b_graph.branch_count;
                st.dirty = true;
            }
        }
    } else if (st.tab == EeTab::Circuit && ty >= kContentY + 24 && ty < kSoftY) {
        const int r = (ty - (kContentY + 24)) / 26;
        if (r >= 0 && r < static_cast<int>(st.c_form.count)) {
            st.c_form.set_focus(static_cast<uint8_t>(r), 3U);
            st.dirty = true;
        }
    }
    (void)mod;
}

}  // namespace

int RunPrimeEe(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return PRIME_EE_HOME;

    EeState *st = new (std::nothrow) EeState();
    if (!st) return PRIME_EE_HOME;

    const double aspect = static_cast<double>(kContentH - 20) / static_cast<double>(kW - 14);
    st->init(aspect, ui_is_zh());
    flint::input::StickyModifier mod{};
    TouchTracker touch{};

    while (st->exit_state == EeExit::Running) {
        const uint32_t now_ms = flint::pal::os::ticks_ms();
        st->tick(now_ms);
        if (st->dirty) {
            st->dirty = false;
            renderPrimeEe(disp, *st, mod, touch.pressed_softkey);
        }

        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) {
            st->exit_state = EeExit::Shutdown;
            break;
        }
        flint::pal::os::check_ui_suspend_point();
        if (flint::services::remote_calc::has_pending()) {
            flint::services::handoff::send_calc_expr("");
            st->exit_state = EeExit::Handoff;
            break;
        }
        if (SystemCheckAutoPowerOff()) {
            st->exit_state = EeExit::Shutdown;
            break;
        }

        flint::pal::KeyEvent kev{};
        while (st->exit_state == EeExit::Running && flint::pal::input::pop_event(kev)) {
            if (!kev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, kev.key, mod, flint::pal::os::ticks_ms());
        }

        flint::pal::TouchEvent tev{};
        while (st->exit_state == EeExit::Running && flint::pal::touch::pop_event(tev)) {
            SystemNotifyUserActivity();
            if (tev.kind == flint::pal::TouchKind::Down) {
                touch.reset();
                touch.active = true;
                touch.start_x = touch.last_x = tev.x;
                touch.start_y = touch.last_y = tev.y;
                const int sk = PrimeDisplay::hitTestSoftkey(tev.x, tev.y);
                if (sk >= 0) {
                    touch.pressed_softkey = sk;
                    st->dirty = true;
                }
            } else if (tev.kind == flint::pal::TouchKind::Move && touch.active) {
                touch.last_x = tev.x;
                touch.last_y = tev.y;
                if (touch.pressed_softkey >= 0 &&
                    PrimeDisplay::hitTestSoftkey(tev.x, tev.y) != touch.pressed_softkey) {
                    touch.pressed_softkey = -1;
                    touch.dragging = true;
                    st->dirty = true;
                } else if (st->tab == EeTab::Systems && st->s_view == SystemsView::Plot &&
                           st->sys && tev.y >= kContentY && tev.y < kSoftY - 19) {
                    const int n = (st->sys->kind == SYSPLOT_BODE) ? SYS_BODE_N
                                : (st->sys->kind == SYSPLOT_RLOCUS) ? SYS_RL_STEPS : SYS_NYQ_N;
                    int idx = roundPx((static_cast<double>(tev.x - 6) / static_cast<double>(kW - 13)) * (n - 1));
                    if (idx < 0) idx = 0;
                    if (idx >= n) idx = n - 1;
                    if (idx != st->sys->trace_idx) {
                        st->sys->trace_idx = idx;
                        st->dirty = true;
                    }
                }
            } else if (tev.kind == flint::pal::TouchKind::Up) {
                const int sk = touch.pressed_softkey;
                const bool drag = touch.dragging;
                touch.reset();
                if (sk >= 0) {
                    st->dirty = true;
                    if (!drag && PrimeDisplay::hitTestSoftkey(tev.x, tev.y) == sk) {
                        static constexpr flint::pal::Key kSkKeys[6] = {
                            flint::pal::Key::F1, flint::pal::Key::F2, flint::pal::Key::F3,
                            flint::pal::Key::F4, flint::pal::Key::F5, flint::pal::Key::F6,
                        };
                        dispatchKey(*st, kSkKeys[sk], mod, flint::pal::os::ticks_ms());
                    }
                } else if (!drag) {
                    dispatchTouchTap(*st, tev.x, tev.y, mod, flint::pal::os::ticks_ms());
                }
            }
        }

        if (st->is_cas_busy()) flint::pal::os::sleep_ms(20);
        else                   flint::pal::os::sleep_ms(16);
    }

    const EeExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;

    if (ex == EeExit::Shutdown) return PRIME_EE_SHUTDOWN;
    if (ex == EeExit::Handoff)  return PRIME_EE_HANDOFF;
    return PRIME_EE_HOME;
}
