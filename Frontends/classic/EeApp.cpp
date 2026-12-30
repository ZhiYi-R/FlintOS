/**
 * @file Frontends/classic/EeApp.cpp
 * @brief Classic 256x127 Gray4bpp / 131x64 Mono1bpp frontend for standalone EE App.
 */

#include "EeApp.h"
#include "EeState.hpp"
#include "SystemUI.h"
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
#include <stdlib.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void UI_OOM(void);

namespace {

using namespace flint::ee;
using flint::ui::GridMenuState;

static constexpr bool kIsMono1 =
    (flint::pal::caps().display.format == flint::pal::PixelFormat::Mono1bpp);
static constexpr bool kCompact = flint::pal::caps().display.compact;

enum {
    kTopH   = UI_TOPBAR_H,
    kBodyY  = UI_CONTENT_Y,
    kSoftY  = UI_SOFTKEY_Y,
    kSoftH  = UI_SOFTKEY_H,
    kBodyH  = kSoftY - kBodyY,
    kW      = LCD_PIX_W,
};

inline int roundPx(double v) noexcept {
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? static_cast<int>(v + 0.5) : static_cast<int>(v - 0.5);
}

void drawSeg(UI_Display *d, int x0, int y0, int x1, int y1, uint8_t col) noexcept {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (x0 >= 0 && x0 < kW && y0 >= 0 && y0 < LCD_PIX_H) {
            d->draw_point(static_cast<uint32_t>(x0), static_cast<uint32_t>(y0), col);
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void drawDashedH(UI_Display *d, int x0, int x1, int y, uint8_t col) noexcept {
    for (int x = x0; x <= x1; x += 4) {
        int e = (x + 1 <= x1) ? x + 1 : x1;
        d->draw_hline(x, e, y, col);
    }
}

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
        if (sel) {
            d->draw_rect(x0 + 1, kSoftY + 1, w - 2, kSoftH - 2, -1, UI_COL_INK);
        }
        if (i > 0) d->draw_vline(x0, kSoftY + 1, kSoftY + kSoftH - 1, UI_COL_BORDER);
        if (lbl[i] && lbl[i][0] != '\0') {
            const bool zh = UI_Display::hasNonAscii(lbl[i]);
            const uint8_t fs = (zh && !kCompact) ? 12 : 8;
            const int ty = kSoftY + ((kSoftH - fs) > 0 ? (kSoftH - fs) / 2 : 0) + (zh ? 0 : 1);
            d->setClip(x0 + 1, kSoftY + 1, x1 - 2, kSoftY + kSoftH - 1);
            d->draw_text_centered(x0 + 1, ty, w - 2, fs,
                                  sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl[i]);
            d->resetClip();
        }
    }
}

void drawTopBar(UI_Display *d, const EeState &st, const flint::input::StickyModifier &mod) noexcept {
    d->draw_rect(0, 0, kW, kTopH, -1, UI_COL_INK);
    const int ty = kCompact ? 0 : 3;
    d->draw_text_raw(kCompact ? 2 : 4, ty, 8, UI_COL_WHITE, -1, "EE");

    // 4-tab header indicators
    const bool zh = st.chinese && !kCompact;
    int tx = kCompact ? 18 : 22;
    for (int i = 0; i < 4; ++i) {
        const auto t = static_cast<EeTab>(i);
        const char *lbl = EeState::tab_label(t, zh);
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

    // Right-side modifiers / busy indicator
    char rbuf[16]{};
    if (st.is_cas_busy()) {
        snprintf(rbuf, sizeof(rbuf), "CAS..");
    } else {
        const bool sh = mod.has_shift();
        const bool al = mod.has_alpha();
        if (sh && al) snprintf(rbuf, sizeof(rbuf), "S%s", mod.alpha() == flint::input::AlphaMode::Upper ? "A" : "a");
        else if (sh)  snprintf(rbuf, sizeof(rbuf), "SH");
        else if (al)  snprintf(rbuf, sizeof(rbuf), "%s", mod.alpha() == flint::input::AlphaMode::Upper ? "AZ" : "az");
    }
    if (rbuf[0] != '\0') {
        const int rw = d->measure_text_px(rbuf, 8);
        d->draw_text_raw(kW - rw - 3, ty, 8, UI_COL_WHITE, -1, rbuf);
    }
}

void drawToast(UI_Display *d, const EeState &st) noexcept {
    if (st.toast[0] == '\0') return;
    const bool zh = UI_Display::hasNonAscii(st.toast) && !kCompact;
    const uint8_t fs = zh ? 12 : 8;
    const int tw = d->measure_text_px(st.toast, fs) + 12;
    const int bw = (tw < kW - 12) ? tw : (kW - 12);
    const int bh = zh ? 16 : 12;
    const int bx = (kW - bw) / 2;
    const int by = kSoftY - bh - 3;
    d->draw_round_rect(bx, by, bw, bh, UI_COL_INK, UI_COL_INK);
    d->setClip(bx + 3, by + 1, bx + bw - 4, by + bh - 2);
    d->draw_text_centered(bx + 3, by + (bh - fs) / 2, bw - 6, fs, UI_COL_WHITE, -1, st.toast);
    d->resetClip();
}

void drawGrid2x4(UI_Display *d, const GridMenuState &g,
                 const char *(*title_fn)(int idx, bool zh), bool zh) noexcept {
    const int pad = kCompact ? 1 : 3;
    const int cols = g.cols;
    const int rows = g.rows;
    const int cw = (kW - pad * (cols + 1)) / cols;
    const int ch = (kBodyH - pad * (rows + 1)) / rows;
    const uint8_t start = g.page_start();
    const uint8_t end = g.page_end();

    for (uint8_t idx = start; idx < end; ++idx) {
        const uint8_t loc = static_cast<uint8_t>(idx - start);
        const int r = loc / cols;
        const int c = loc % cols;
        const int x = pad + c * (cw + pad);
        const int y = kBodyY + pad + r * (ch + pad);
        const bool sel = (idx == g.sel);
        d->draw_round_rect(x, y, cw, ch,
                           sel ? UI_COL_INK : UI_COL_BORDER,
                           sel ? UI_COL_INK : UI_COL_WHITE);
        char num[3] = {GridMenuState::slot_digit_char(loc), '\0', '\0'};
        d->draw_text_raw(x + 3, y + 2, 8, sel ? UI_COL_WHITE : UI_COL_MUTED, -1, num);

        const char *lbl = title_fn(idx, zh);
        if (lbl && lbl[0]) {
            const bool is_zh = UI_Display::hasNonAscii(lbl) && !kCompact;
            const uint8_t fs = is_zh ? 12 : 8;
            const int ty = y + (ch - fs) / 2 + (kCompact ? 1 : 3);
            d->setClip(x + 2, y + 1, x + cw - 3, y + ch - 2);
            d->draw_text_centered(x + 2, ty, cw - 4, fs,
                                  sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl);
            d->resetClip();
        }
    }
}

template <size_t N, size_t Cap>
void drawFormFields(UI_Display *d, const flint::ui::FormState<N, Cap> &form,
                    const char *const *labels, const char *const *units,
                    int y0, int max_rows) noexcept {
    const int row_h = kCompact ? 11 : 14;
    const int lbl_w = kCompact ? 34 : 58;
    const int val_x = lbl_w + 3;
    const int val_w = kW - val_x - 3;

    for (int r = 0; r < max_rows; ++r) {
        const uint8_t idx = static_cast<uint8_t>(form.scroll + r);
        if (idx >= form.count) break;
        const int y = y0 + r * row_h;
        const bool foc = (idx == form.focus);

        char lbuf[24];
        if (units && units[idx] && units[idx][0]) {
            snprintf(lbuf, sizeof(lbuf), "%s[%s]", labels[idx], units[idx]);
        } else {
            snprintf(lbuf, sizeof(lbuf), "%s:", labels[idx]);
        }
        d->draw_text_clipped(3, y + (kCompact ? 1 : 3), lbl_w, 8, UI_COL_INK, -1, lbuf);

        d->draw_rect(val_x, y, val_w, row_h - 1,
                     foc ? UI_COL_INK : UI_COL_BORDER,
                     UI_COL_WHITE);
        const char *txt = form.field(idx);
        const int vis_chars = (val_w - 6) / 6;
        int off = 0;
        if (foc && form.cursor > vis_chars) off = form.cursor - vis_chars;
        d->setClip(val_x + 2, y + 1, val_x + val_w - 3, y + row_h - 2);
        d->draw_text_clipped(val_x + 3, y + (kCompact ? 1 : 3), val_w - 6, 8, UI_COL_INK, -1, txt + off);
        if (foc) {
            const int cx = val_x + 3 + (static_cast<int>(form.cursor) - off) * 6;
            if (cx >= val_x + 2 && cx <= val_x + val_w - 3) {
                d->draw_vline(cx, y + 1, y + row_h - 3, UI_COL_INK);
            }
        }
        d->resetClip();
    }
}

// --- Tab 0: Formulas Renderer ---

const char *formulaCatTitle(int idx, bool zh) noexcept {
    return calcEeCatName(static_cast<uint8_t>(idx), zh);
}

void drawFormulas(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    if (st.f_view == FormulaView::CatGrid) {
        drawGrid2x4(d, st.f_cat_grid, formulaCatTitle, zh);
        drawSoftkeys(d, zh ? "打开" : "Open", zh ? "全部" : "All", "", "",
                     zh ? "切换" : "Tabs", zh ? "主页" : "Home", 0);
        return;
    }

    if (st.f_view == FormulaView::List) {
        // Search bar
        const int sb_h = kCompact ? 10 : 13;
        d->draw_rect(2, kBodyY + 1, kW - 4, sb_h, UI_COL_BORDER, UI_COL_WHITE);
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "%s: %s_",
                 calcEeCatName(st.f_cat, zh && !kCompact), st.f_query);
        d->draw_text_clipped(5, kBodyY + (kCompact ? 2 : 3), kW - 10,
                             (zh && !kCompact && UI_Display::hasNonAscii(sbuf)) ? 12 : 8,
                             UI_COL_INK, -1, sbuf);

        const int list_y = kBodyY + sb_h + 3;
        const int row_h = kCompact ? 10 : 15;
        const int vis = (kSoftY - list_y) / row_h;
        if (st.f_match_count == 0) {
            d->draw_text_centered(0, list_y + 12, kW, 8, UI_COL_MUTED, -1,
                                  calcEeUiStr(EE_STR_NO_MATCH, zh && !kCompact));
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
                if (sel) d->draw_rect(2, y, kW - 4, row_h - 1, -1, UI_COL_INK);
                const char *nm = (zh && !kCompact && e->name_zh) ? e->name_zh : e->name_en;
                const uint8_t fs = (UI_Display::hasNonAscii(nm) && !kCompact) ? 12 : 8;
                d->draw_text_clipped(5, y + (row_h - fs) / 2, kW - 10, fs,
                                     sel ? UI_COL_WHITE : UI_COL_INK, -1, nm);
            }
        }
        drawSoftkeys(d, zh ? "打开" : "Open", zh ? "清空" : "Clr", "", "",
                     zh ? "分类" : "Cats", zh ? "返回" : "Back", 0);
        return;
    }

    // Solve view
    const EeFormulaEntry *e = calcEeGet(st.f_active_idx);
    if (!e) return;
    const char *nm = (zh && !kCompact && e->name_zh) ? e->name_zh : e->name_en;
    const uint8_t nfs = (UI_Display::hasNonAscii(nm) && !kCompact) ? 12 : 8;
    d->draw_text_clipped(4, kBodyY + 1, kW - 8, nfs, UI_COL_INK, -1, nm);
    if (!kCompact && e->pretty) {
        d->draw_text_clipped(4, kBodyY + 13, kW - 8, 8, UI_COL_MUTED, -1, e->pretty);
    }

    const int form_y = kBodyY + (kCompact ? 11 : 23);
    const int res_h = kCompact ? 12 : 16;
    const int max_rows = (kSoftY - res_h - 2 - form_y) / (kCompact ? 11 : 14);
    st.f_form.ensure_visible(static_cast<uint8_t>(max_rows > 0 ? max_rows : 1));

    const char *labels[EE_MAX_PARAMS]{};
    const char *units[EE_MAX_PARAMS]{};
    for (uint8_t i = 0U; i < e->param_count; ++i) {
        labels[i] = e->params[i].sym;
        units[i] = e->params[i].unit;
    }
    drawFormFields(d, st.f_form, labels, units, form_y, max_rows > 0 ? max_rows : 1);

    // Result banner
    const int ry = kSoftY - res_h - 1;
    d->draw_rect(2, ry, kW - 4, res_h, UI_COL_BORDER, UI_COL_SURFACE);
    const char *banner = st.f_result_banner[0]
                             ? st.f_result_banner
                             : (zh ? "留空一项按 F1/ENTER 反解" : "Leave 1 blank -> Solve");
    const uint8_t bfs = (UI_Display::hasNonAscii(banner) && !kCompact) ? 12 : 8;
    d->draw_text_clipped(5, ry + (res_h - bfs) / 2, kW - 10, bfs, UI_COL_INK, -1, banner);

    drawSoftkeys(d, zh ? "求解" : "Solve", zh ? "清空" : "Clr",
                 "->Calc", e->plot_f1 ? (zh ? "绘图" : "Plot") : "",
                 "", zh ? "返回" : "Back", 0);
}

// --- Tab 1: Systems Renderer (Bode / Root Locus / Nyquist / Info) ---

const char *sysPresetTitle(int idx, bool zh) noexcept {
    const SysTfPreset *p = calcSysPresetGet(idx);
    if (!p) return "";
    return (zh && !kCompact && p->label_zh) ? p->label_zh : p->label_en;
}

void drawSystemsPlot(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    if (!st.sys) {
        d->draw_text_centered(0, kBodyY + 30, kW, 8, UI_COL_MUTED, -1, "No G(s)");
        return;
    }
    const EeSysSession &sp = *st.sys;
    const int info_h = kCompact ? 9 : 11;
    const int py0 = kBodyY;
    const int py1 = kSoftY - info_h - 1;
    const int ph = py1 - py0;
    const int px0 = 2, px1 = kW - 3, pw = px1 - px0;

    d->setClip(0, py0, kW - 1, py1);
    d->draw_rect(0, py0, kW, ph + 1, -1, UI_COL_WHITE);

    if (sp.kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp.bode;
        const int m_y0 = py0 + 1;
        const int m_y1 = py0 + ph / 2 - 2;
        const int p_y0 = m_y1 + 4;
        const int p_y1 = py1 - 1;
        const double lspan = (bd.log_w_max > bd.log_w_min) ? (bd.log_w_max - bd.log_w_min) : 1.0;

        for (int dec = static_cast<int>(ceil(bd.log_w_min)); dec <= static_cast<int>(floor(bd.log_w_max)); ++dec) {
            const int gx = px0 + roundPx(((dec - bd.log_w_min) / lspan) * pw);
            if (gx >= px0 && gx <= px1) {
                if constexpr (!kIsMono1) {
                    d->draw_vline(gx, m_y0, m_y1, UI_COL_PILL_BG);
                    d->draw_vline(gx, p_y0, p_y1, UI_COL_PILL_BG);
                }
                char dlbl[10];
                snprintf(dlbl, sizeof(dlbl), "1e%d", dec);
                int lx = gx - d->measure_text_px(dlbl, 8) / 2;
                if (lx < px0) lx = px0;
                if (lx + 20 > px1) lx = px1 - 20;
                d->draw_text_raw(lx, p_y1 - 8, 8, UI_COL_MUTED, -1, dlbl);
            }
        }
        d->draw_hline(0, kW - 1, m_y1 + 2, UI_COL_BORDER);

        double mspan = static_cast<double>(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            const int y0db = m_y0 + roundPx((bd.mag_max_db / mspan) * (m_y1 - m_y0));
            drawDashedH(d, px0, px1, y0db, UI_COL_MUTED);
        }
        double pspan = static_cast<double>(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            const int y180 = p_y0 + roundPx(((bd.ph_max_deg + 180.0) / pspan) * (p_y1 - p_y0));
            drawDashedH(d, px0, px1, y180, UI_COL_MUTED);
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
                drawSeg(d, prev_x, prev_my, x, my, UI_COL_INK);
                drawSeg(d, prev_x, prev_py, x, py, UI_COL_INK);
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
        for (int y = m_y0; y <= m_y1; y += 2) d->draw_point(static_cast<uint32_t>(tx), static_cast<uint32_t>(y), UI_COL_MUTED);
        for (int y = p_y0; y <= p_y1; y += 2) d->draw_point(static_cast<uint32_t>(tx), static_cast<uint32_t>(y), UI_COL_MUTED);
        d->draw_rect(tx - 2, tmy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
        d->draw_rect(tx - 2, tpy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);

        if (bd.has_pm || bd.has_gm) {
            char mbuf[32];
            if (bd.has_pm && bd.has_gm) snprintf(mbuf, sizeof(mbuf), "PM%.0f GM%.1f", bd.pm_deg, bd.gm_db);
            else if (bd.has_pm)         snprintf(mbuf, sizeof(mbuf), "PM %.1f", bd.pm_deg);
            else                        snprintf(mbuf, sizeof(mbuf), "GM %.1fdB", bd.gm_db);
            const int mw = d->measure_text_px(mbuf, 8) + 4;
            d->draw_round_rect(px1 - mw, m_y0, mw, 10, UI_COL_BORDER, UI_COL_SURFACE);
            d->draw_text_raw(px1 - mw + 2, m_y0 + 1, 8, UI_COL_INK, -1, mbuf);
        }
    } else {
        double xmin = sp.plane_xmin, xmax = sp.plane_xmax;
        double ymin = sp.plane_ymin, ymax = sp.plane_ymax;
        if (!(xmax > xmin) || !(ymax > ymin)) { xmin = -5; xmax = 5; ymin = -2; ymax = 2; }
        const double xs = static_cast<double>(pw) / (xmax - xmin);
        const double ys = static_cast<double>(ph) / (ymax - ymin);
        auto mx = [&](double v) { return px0 + roundPx((v - xmin) * xs); };
        auto my = [&](double v) { return py0 + roundPx((ymax - v) * ys); };

        if (0.0 >= ymin && 0.0 <= ymax) d->draw_hline(px0, px1, my(0.0), UI_COL_BORDER);
        if (0.0 >= xmin && 0.0 <= xmax) d->draw_vline(mx(0.0), py0, py1, UI_COL_BORDER);

        if (sp.kind == SYSPLOT_RLOCUS) {
            const SysRlocusData &rl = sp.rlocus;
            for (int b = 0; b < rl.n_branches; ++b) {
                const uint8_t col = (b == sp.rl_branch || kIsMono1) ? UI_COL_INK : UI_COL_MUTED;
                for (int s = 1; s < SYS_RL_STEPS; ++s) {
                    const double x0 = rl.re[s - 1][b], y0 = rl.im[s - 1][b];
                    const double x1 = rl.re[s][b],     y1 = rl.im[s][b];
                    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) continue;
                    const int sx0 = mx(x0), sy0 = my(y0), sx1 = mx(x1), sy1 = my(y1);
                    if ((sx0 < px0 - 16 && sx1 < px0 - 16) || (sx0 > px1 + 16 && sx1 > px1 + 16) ||
                        (sy0 < py0 - 16 && sy1 < py0 - 16) || (sy0 > py1 + 16 && sy1 > py1 + 16)) continue;
                    drawSeg(d, sx0, sy0, sx1, sy1, col);
                }
            }
            for (int i = 0; i < rl.n_poles; ++i) {
                const int x = mx(rl.poles[i].re), y = my(rl.poles[i].im);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    drawSeg(d, x - 2, y - 2, x + 2, y + 2, UI_COL_INK);
                    drawSeg(d, x - 2, y + 2, x + 2, y - 2, UI_COL_INK);
                }
            }
            for (int i = 0; i < rl.n_zeros; ++i) {
                const int x = mx(rl.zeros[i].re), y = my(rl.zeros[i].im);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->draw_round_rect(x - 2, y - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
                }
            }
            const int ti = (sp.trace_idx >= 0 && sp.trace_idx < SYS_RL_STEPS) ? sp.trace_idx : 0;
            if (sp.rl_branch < rl.n_branches) {
                const int x = mx(rl.re[ti][sp.rl_branch]), y = my(rl.im[ti][sp.rl_branch]);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->draw_rect(x - 3, y - 3, 7, 7, UI_COL_INK, UI_COL_WHITE);
                }
            }
        } else {
            const SysNyquistData &nq = sp.nyq;
            for (int i = 1; i < SYS_NYQ_N; ++i) {
                if (!nq.finite[i - 1] || !nq.finite[i]) continue;
                drawSeg(d, mx(nq.re[i - 1]), my(nq.im[i - 1]), mx(nq.re[i]), my(nq.im[i]), UI_COL_INK);
                if ((i & 1) == 0) {
                    drawSeg(d, mx(nq.re[i - 1]), my(-nq.im[i - 1]), mx(nq.re[i]), my(-nq.im[i]),
                            kIsMono1 ? UI_COL_INK : UI_COL_MUTED);
                }
            }
            const int cx = mx(-1.0), cy = my(0.0);
            if (cx >= px0 && cx <= px1 && cy >= py0 && cy <= py1) {
                d->draw_hline(cx - 3, cx + 3, cy, UI_COL_INK);
                d->draw_vline(cx, cy - 3, cy + 3, UI_COL_INK);
            }
            const int ti = (sp.trace_idx >= 0 && sp.trace_idx < SYS_NYQ_N) ? sp.trace_idx : 0;
            if (nq.finite[ti]) {
                const int x = mx(nq.re[ti]), y = my(nq.im[ti]);
                if (x >= px0 && x <= px1 && y >= py0 && y <= py1) {
                    d->draw_rect(x - 2, y - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
                }
            }
        }
    }
    d->resetClip();

    // Readout strip
    char info[72]{};
    const int ti = sp.trace_idx;
    if (sp.kind == SYSPLOT_BODE && ti >= 0 && ti < SYS_BODE_N) {
        const double logw = sp.bode.log_w_min +
                            (sp.bode.log_w_max - sp.bode.log_w_min) * (static_cast<double>(ti) / (SYS_BODE_N - 1));
        const double w = pow(10.0, logw);
        if (sp.use_hz) {
            snprintf(info, sizeof(info), "f=%.3gHz %.1fdB %.0fdeg",
                     w / (2.0 * kPi), sp.bode.mag_db[ti], sp.bode.phase_deg[ti]);
        } else {
            snprintf(info, sizeof(info), "w=%.3g %.1fdB %.0fdeg",
                     w, sp.bode.mag_db[ti], sp.bode.phase_deg[ti]);
        }
    } else if (sp.kind == SYSPLOT_RLOCUS && ti >= 0 && ti < SYS_RL_STEPS && sp.rl_branch < sp.rlocus.n_branches) {
        snprintf(info, sizeof(info), "K=%.3g s=%.2f%+.2fj",
                 sp.rlocus.k_vals[ti], sp.rlocus.re[ti][sp.rl_branch], sp.rlocus.im[ti][sp.rl_branch]);
    } else if (sp.kind == SYSPLOT_NYQUIST && ti >= 0 && ti < SYS_NYQ_N && sp.nyq.finite[ti]) {
        snprintf(info, sizeof(info), "w=%.3g G=%.2f%+.2fj",
                 sp.nyq.w_vals[ti], sp.nyq.re[ti], sp.nyq.im[ti]);
    } else {
        snprintf(info, sizeof(info), "G(s)=%s", sp.expr);
    }
    d->draw_hline(0, kW - 1, py1 + 1, UI_COL_BORDER);
    d->draw_text_clipped(3, py1 + 2, kW - 6, 8, UI_COL_INK, -1, info);

    const char *m_lbl = (sp.kind == SYSPLOT_BODE) ? "Bode"
                      : (sp.kind == SYSPLOT_RLOCUS) ? "RLoc" : "Nyq";
    drawSoftkeys(d, m_lbl, "G(s)", zh ? "预设" : "Pset",
                 zh ? "参数" : "Info",
                 (sp.kind == SYSPLOT_BODE) ? (sp.use_hz ? "rad/s" : "Hz") : "->Calc",
                 zh ? "主页" : "Home");
}

void drawSystems(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    if (st.s_view == SystemsView::Presets) {
        drawGrid2x4(d, st.s_preset_grid, sysPresetTitle, zh);
        drawSoftkeys(d, zh ? "载入" : "Load", "", "", "", "", zh ? "返回" : "Back", 0);
        return;
    }
    if (st.s_view == SystemsView::EditTf) {
        d->draw_text_clipped(4, kBodyY + 3, kW - 8, 8, UI_COL_INK, -1,
                             zh ? "输入 s 域传递函数 G(s):" : "Enter s-domain G(s):");
        const char *lbl[1] = {"G(s)"};
        drawFormFields(d, st.s_tf_form, lbl, nullptr, kBodyY + 18, 1);
        d->draw_text_clipped(4, kBodyY + 38, kW - 8, 8, UI_COL_MUTED, -1,
                             "Ex: 10/(s*(s+1)*(s+5))");
        drawSoftkeys(d, zh ? "绘图" : "Plot", "s", "(s+", ")/", zh ? "清空" : "Clr", zh ? "返回" : "Back", 0);
        return;
    }
    if (st.s_view == SystemsView::Info && st.sys) {
        const EeSysSession &sp = *st.sys;
        const int n_step = sp.step.valid ? 2 : 0;
        const int total = 3 + n_step + sp.n_poles + sp.n_zeros;
        const int row_h = kCompact ? 9 : 11;
        const int vis = (kBodyH - 2) / row_h;
        if (st.sys->info_scroll > total - vis) st.sys->info_scroll = (total > vis) ? (total - vis) : 0;
        if (st.sys->info_scroll < 0) st.sys->info_scroll = 0;

        char line[56];
        for (int r = 0; r < vis; ++r) {
            const int idx = st.sys->info_scroll + r;
            if (idx >= total) break;
            if (idx == 0) {
                snprintf(line, sizeof(line), "G(s) = %s", sp.expr);
            } else if (idx == 1) {
                if (sp.has_pm) snprintf(line, sizeof(line), "PM=%.2f deg @ w=%.3g", sp.pm_deg, sp.w_gc);
                else           snprintf(line, sizeof(line), "PM: N/A");
            } else if (idx == 2) {
                if (sp.has_gm) snprintf(line, sizeof(line), "GM=%.2f dB @ w=%.3g", sp.gm_db, sp.w_pc);
                else           snprintf(line, sizeof(line), "GM: inf");
            } else if (sp.step.valid && idx == 3) {
                snprintf(line, sizeof(line), "2nd: wn=%.3g z=%.3f", sp.step.wn, sp.step.zeta);
            } else if (sp.step.valid && idx == 4) {
                if (sp.step.underdamped) {
                    snprintf(line, sizeof(line), "Mp=%.1f%% tp=%.3gs ts=%.3gs",
                             sp.step.mp_pct, sp.step.tp, sp.step.ts2);
                } else {
                    snprintf(line, sizeof(line), "ts(2%%)=%.3gs", sp.step.ts2);
                }
            } else {
                const int pz = idx - (3 + n_step);
                if (pz < sp.n_poles) {
                    snprintf(line, sizeof(line), "P%d = %.4g%+.4gj", pz + 1, sp.poles[pz].re, sp.poles[pz].im);
                } else {
                    const int zi = pz - sp.n_poles;
                    snprintf(line, sizeof(line), "Z%d = %.4g%+.4gj", zi + 1, sp.zeros[zi].re, sp.zeros[zi].im);
                }
            }
            d->draw_text_clipped(4, kBodyY + 2 + r * row_h, kW - 8, 8,
                                 (idx == 0) ? UI_COL_INK : UI_COL_TEXT, -1, line);
        }
        drawSoftkeys(d, "", "", "->Calc", "", "", zh ? "返回" : "Back");
        return;
    }
    drawSystemsPlot(d, st);
}

// --- Tab 2: Block Diagram Auto-Reducer Renderer ---

const char *blockTmplTitle(int idx, bool zh) noexcept {
    const BlockTemplateInfo *t = block_template_info(idx);
    if (!t) return "";
    return (zh && !kCompact && t->name_zh) ? t->name_zh : t->name_en;
}

void drawBlockDiagram(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    const int bar_h = kCompact ? 9 : 12;
    const int diag_y0 = kBodyY;
    const int diag_y1 = kSoftY - bar_h - 1;

    BlockDiagramLayout &lay = st.b_layout;
    block_compute_layout(st.b_graph, kW, diag_y0 + 1, diag_y1 - 1, lay);

    // Center horizontally if smaller than viewport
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
    d->draw_rect(0, diag_y0, kW, diag_y1 - diag_y0 + 1, -1, UI_COL_WHITE);

    // 1. Draw branches (spine boxes, upper feedforward arcs, lower feedback/self-loop arcs)
    for (uint8_t i = 0U; i < st.b_graph.branch_count; ++i) {
        const BlockBranch &b = st.b_graph.branches[i];
        const BlockBranchRoute &r = lay.routes[i];
        const bool sel = (static_cast<int>(i) == st.b_sel_branch);
        const int x0 = r.x0 + x_off;
        const int x1 = r.x1 + x_off;
        const int sy = lay.spine_y;
        const uint8_t col = sel ? UI_COL_INK : (kIsMono1 ? UI_COL_INK : UI_COL_TEXT);

        if (r.kind == BranchRouteKind::Spine) {
            d->draw_hline(x0, x1, sy, col);
            const int mid = (x0 + x1) / 2;
            const int bw = (x1 - x0) - 10;
            if (bw >= 12) {
                const int bh = kCompact ? 9 : 12;
                d->draw_rect(mid - bw / 2, sy - bh / 2, bw, bh,
                             UI_COL_INK, sel ? UI_COL_INK : UI_COL_WHITE);
                char gbuf[24];
                snprintf(gbuf, sizeof(gbuf), "%s%s", b.sign < 0 ? "-" : "", b.gain);
                d->draw_text_centered(mid - bw / 2 + 1, sy - 4, bw - 2, 8,
                                      sel ? UI_COL_WHITE : UI_COL_INK, -1, gbuf);
            }
            // Right arrowhead near destination node
            d->draw_point(static_cast<uint32_t>(x1 - 5), static_cast<uint32_t>(sy - 2), col);
            d->draw_point(static_cast<uint32_t>(x1 - 4), static_cast<uint32_t>(sy - 1), col);
            d->draw_point(static_cast<uint32_t>(x1 - 5), static_cast<uint32_t>(sy + 2), col);
            d->draw_point(static_cast<uint32_t>(x1 - 4), static_cast<uint32_t>(sy + 1), col);
        } else if (r.kind == BranchRouteKind::SelfLoop) {
            const int ay = r.arc_y;
            d->draw_vline(x0 - 5, sy + 3, ay, col);
            d->draw_vline(x0 + 5, sy + 3, ay, col);
            d->draw_hline(x0 - 5, x0 + 5, ay, col);
            char gbuf[20];
            snprintf(gbuf, sizeof(gbuf), "%s%s", b.sign < 0 ? "-" : "+", b.gain);
            const int tw = d->measure_text_px(gbuf, 8) + 2;
            d->draw_rect(x0 - tw / 2, ay - 4, tw, 9, sel ? UI_COL_INK : -1,
                         sel ? UI_COL_INK : UI_COL_WHITE);
            d->draw_text_raw(x0 - tw / 2 + 1, ay - 3, 8, sel ? UI_COL_WHITE : col, -1, gbuf);
        } else {
            const int ay = r.arc_y;
            d->draw_vline(x0, sy, ay, col);
            d->draw_vline(x1, sy, ay, col);
            if (b.sign < 0 && !sel) {
                drawDashedH(d, (x0 < x1) ? x0 : x1, (x0 < x1) ? x1 : x0, ay, col);
            } else {
                d->draw_hline(x0, x1, ay, col);
            }
            // Arrow into destination node along vertical leg
            const int dir = (ay < sy) ? -1 : +1;
            d->draw_point(static_cast<uint32_t>(x1 - 2), static_cast<uint32_t>(sy + dir * 5), col);
            d->draw_point(static_cast<uint32_t>(x1 + 2), static_cast<uint32_t>(sy + dir * 5), col);
            d->draw_point(static_cast<uint32_t>(x1 - 1), static_cast<uint32_t>(sy + dir * 4), col);
            d->draw_point(static_cast<uint32_t>(x1 + 1), static_cast<uint32_t>(sy + dir * 4), col);

            char gbuf[24];
            snprintf(gbuf, sizeof(gbuf), "%s%s", b.sign < 0 ? "-" : "+", b.gain);
            const int mid = (x0 + x1) / 2;
            const int tw = d->measure_text_px(gbuf, 8) + 4;
            d->draw_rect(mid - tw / 2, ay - 4, tw, 9,
                         sel ? UI_COL_INK : UI_COL_BORDER,
                         sel ? UI_COL_INK : UI_COL_WHITE);
            d->draw_text_raw(mid - tw / 2 + 2, ay - 3, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1, gbuf);
        }
    }

    // 2. Draw nodes on top (summing junction / takeoff / R / C badges)
    for (uint8_t i = 0U; i < lay.node_count; ++i) {
        const int nx = lay.nodes[i].x + x_off;
        const int ny = lay.nodes[i].y;
        if (lay.nodes[i].is_sum) {
            d->draw_round_rect(nx - 3, ny - 3, 7, 7, UI_COL_INK, UI_COL_WHITE);
            d->draw_point(static_cast<uint32_t>(nx - 1), static_cast<uint32_t>(ny - 1), UI_COL_INK);
            d->draw_point(static_cast<uint32_t>(nx + 1), static_cast<uint32_t>(ny + 1), UI_COL_INK);
            d->draw_point(static_cast<uint32_t>(nx - 1), static_cast<uint32_t>(ny + 1), UI_COL_INK);
            d->draw_point(static_cast<uint32_t>(nx + 1), static_cast<uint32_t>(ny - 1), UI_COL_INK);
        } else {
            d->draw_rect(nx - 2, ny - 2, 5, 5, UI_COL_INK,
                         lay.nodes[i].is_takeoff ? UI_COL_INK : UI_COL_WHITE);
        }
        char nlbl[6];
        if (i == st.b_graph.in_node)       snprintf(nlbl, sizeof(nlbl), "R%u", static_cast<unsigned>(i + 1U));
        else if (i == st.b_graph.out_node) snprintf(nlbl, sizeof(nlbl), "C%u", static_cast<unsigned>(i + 1U));
        else                               snprintf(nlbl, sizeof(nlbl), "%u", static_cast<unsigned>(i + 1U));
        d->draw_text_raw(nx - 4, ny - 12, 8, UI_COL_MUTED, -1, nlbl);
    }
    d->resetClip();

    // Bottom focus bar
    d->draw_hline(0, kW - 1, diag_y1 + 1, UI_COL_BORDER);
    char bbar[72];
    if (st.b_graph.branch_count > 0U && st.b_sel_branch < st.b_graph.branch_count) {
        const BlockBranch &b = st.b_graph.branches[st.b_sel_branch];
        snprintf(bbar, sizeof(bbar), "[%d/%u] %u->%u (%c%s)  R=%u C=%u",
                 st.b_sel_branch + 1, static_cast<unsigned>(st.b_graph.branch_count),
                 static_cast<unsigned>(b.from + 1U), static_cast<unsigned>(b.to + 1U),
                 b.sign < 0 ? '-' : '+', b.gain,
                 static_cast<unsigned>(st.b_graph.in_node + 1U),
                 static_cast<unsigned>(st.b_graph.out_node + 1U));
    } else {
        snprintf(bbar, sizeof(bbar), "Empty graph");
    }
    d->draw_text_clipped(3, diag_y1 + 2, kW - 6, 8, UI_COL_INK, -1, bbar);

    drawSoftkeys(d, "+Ser", "+Fb", zh ? "模板" : "Tmpl", "R/C",
                 zh ? "化简" : "Solve", zh ? "编辑" : "Edit", 4);
}

void drawBlock(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    if (st.b_view == BlockView::Templates) {
        drawGrid2x4(d, st.b_tmpl_grid, blockTmplTitle, zh);
        drawSoftkeys(d, zh ? "载入" : "Load", "", "", "", "", zh ? "返回" : "Back", 0);
        return;
    }
    if (st.b_view == BlockView::EditBranch) {
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "%s (Nodes 1..%u)",
                 st.b_edit_idx >= 0 ? (zh ? "编辑支路" : "Edit Branch")
                                    : (zh ? "新增支路" : "Add Branch"),
                 static_cast<unsigned>(st.b_graph.node_count));
        d->draw_text_clipped(4, kBodyY + 2, kW - 8,
                             (zh && !kCompact && UI_Display::hasNonAscii(hdr)) ? 12 : 8,
                             UI_COL_INK, -1, hdr);
        const char *lbl[4] = {"From", "To", "Sign", "Gain"};
        const int max_rows = kCompact ? 3 : 4;
        st.b_branch_form.ensure_visible(static_cast<uint8_t>(max_rows));
        drawFormFields(d, st.b_branch_form, lbl, nullptr, kBodyY + (kCompact ? 12 : 16), max_rows);
        drawSoftkeys(d, zh ? "确定" : "Save", "s", "(s+", "+/-",
                     st.b_edit_idx >= 0 ? (zh ? "删除" : "Del") : "",
                     zh ? "取消" : "Back", 0);
        return;
    }
    if (st.b_view == BlockView::Nodes) {
        d->draw_text_clipped(4, kBodyY + 4, kW - 8, (zh && !kCompact) ? 12 : 8, UI_COL_INK, -1,
                             zh ? "设置传递函数输入/输出节点:" : "Select Input(R) / Output(C):");
        for (int r = 0; r < 2; ++r) {
            const int y = kBodyY + (kCompact ? 16 : 24) + r * 18;
            const bool foc = (st.b_nodes_focus == static_cast<uint8_t>(r));
            d->draw_round_rect(8, y, kW - 16, 15, foc ? UI_COL_INK : UI_COL_BORDER,
                               foc ? UI_COL_INK : UI_COL_WHITE);
            char buf[40];
            const unsigned nd = (r == 0) ? (st.b_graph.in_node + 1U) : (st.b_graph.out_node + 1U);
            snprintf(buf, sizeof(buf), "%s : < Node %u / %u >",
                     (r == 0) ? "Input  (R/N)" : "Output (C/E)",
                     nd, static_cast<unsigned>(st.b_graph.node_count));
            d->draw_text_centered(10, y + 4, kW - 20, 8, foc ? UI_COL_WHITE : UI_COL_INK, -1, buf);
        }
        drawSoftkeys(d, zh ? "化简" : "Solve", "", "", "", "", zh ? "返回" : "Back", 0);
        return;
    }
    if (st.b_view == BlockView::Result && st.b_res) {
        const BlockSolveResult &r = *st.b_res;
        char hdr[64];
        snprintf(hdr, sizeof(hdr), "N%u/N%u  P:%u L:%u NT:%u%s",
                 static_cast<unsigned>(st.b_graph.out_node + 1U),
                 static_cast<unsigned>(st.b_graph.in_node + 1U),
                 static_cast<unsigned>(r.path_count),
                 static_cast<unsigned>(r.loop_count),
                 static_cast<unsigned>(r.pair_count),
                 st.is_cas_busy() ? " [CAS..]" : "");
        d->draw_text_clipped(4, kBodyY + 2, kW - 8, 8, UI_COL_MUTED, -1, hdr);

        if (st.b_show_steps && r.status == BlockSolveStatus::Ok) {
            const int n_pairs = (r.pair_count < kBlockMaxPairsShown) ? r.pair_count : kBlockMaxPairsShown;
            const int total = static_cast<int>(r.path_count) + static_cast<int>(r.loop_count) + n_pairs + 1;
            const int row_h = kCompact ? 9 : 11;
            const int vis = (kSoftY - (kBodyY + 13)) / row_h;
            if (st.b_steps_scroll > total - vis) st.b_steps_scroll = (total > vis) ? (total - vis) : 0;
            if (st.b_steps_scroll < 0) st.b_steps_scroll = 0;
            char line[72];
            for (int row = 0; row < vis; ++row) {
                const int idx = st.b_steps_scroll + row;
                if (idx >= total) break;
                if (idx < r.path_count) {
                    snprintf(line, sizeof(line), "P%d=%s (D%d=%s)",
                             idx + 1, r.paths[idx].expr, idx + 1, r.paths[idx].cofactor);
                } else if (idx < r.path_count + r.loop_count) {
                    const int li = idx - r.path_count;
                    snprintf(line, sizeof(line), "L%d=%s", li + 1, r.loops[li].expr);
                } else if (idx < r.path_count + r.loop_count + n_pairs) {
                    const int pi = idx - r.path_count - r.loop_count;
                    snprintf(line, sizeof(line), "NT%d: (L%u, L%u)",
                             pi + 1, static_cast<unsigned>(r.pairs[pi].a + 1U),
                             static_cast<unsigned>(r.pairs[pi].b + 1U));
                } else {
                    snprintf(line, sizeof(line), "Delta=%s", r.delta_expr);
                }
                d->draw_text_clipped(4, kBodyY + 13 + row * row_h, kW - 8, 8, UI_COL_INK, -1, line);
            }
        } else {
            // Primary TF box (wrapped across up to 4 lines)
            const char *tf = st.block_best_tf();
            d->draw_round_rect(3, kBodyY + 13, kW - 6, kSoftY - kBodyY - 26, UI_COL_INK, UI_COL_WHITE);
            const int cpl = (kW - 14) / 6;
            const size_t len = strlen(tf);
            const int max_lines = kCompact ? 2 : 4;
            for (int l = 0; l < max_lines; ++l) {
                const size_t off = static_cast<size_t>(l * cpl);
                if (off >= len) break;
                char chunk[48]{};
                size_t cn = len - off;
                if (cn > static_cast<size_t>(cpl)) cn = static_cast<size_t>(cpl);
                if (cn >= sizeof(chunk)) cn = sizeof(chunk) - 1U;
                memcpy(chunk, tf + off, cn);
                chunk[cn] = '\0';
                d->draw_text_raw(7, kBodyY + 17 + l * 10, 8, UI_COL_INK, -1, chunk);
            }
            const char *sub = st.b_giac_ok
                                  ? (zh ? "Giac 化简完成 (F1 梅森步骤 / F4 Bode)" : "Simplified (F1 Steps / F4 Bode)")
                                  : (st.is_cas_busy() ? (zh ? "正在用 Giac 化简... ON 可取消" : "Simplifying via Giac...")
                                                     : (zh ? "梅森原式 (F1 查看步骤)" : "Mason raw (F1 Steps)"));
            d->draw_text_clipped(4, kSoftY - 11, kW - 8, 8, UI_COL_MUTED, -1, sub);
        }
        drawSoftkeys(d, st.b_show_steps ? (zh ? "结果" : "Res") : (zh ? "步骤" : "Steps"),
                     "", "->Calc", "Bode", "", zh ? "返回" : "Back", 0);
        return;
    }
    drawBlockDiagram(d, st);
}

// --- Tab 3: Circuit / Phasor / RLC / TransLine / Divider Renderer ---

void drawCircuit(UI_Display *d, EeState &st) noexcept {
    const bool zh = st.chinese;
    // Tool header strip
    char hdr[56];
    if (st.c_tool == CircuitTool::Phasor) {
        snprintf(hdr, sizeof(hdr), "%s  [Op: %s]",
                 EeState::circuit_tool_label(st.c_tool, zh && !kCompact),
                 EeState::phasor_op_label(st.c_phasor_op));
    } else if (st.c_tool == CircuitTool::Rlc) {
        snprintf(hdr, sizeof(hdr), "%s  [%s]",
                 EeState::circuit_tool_label(st.c_tool, zh && !kCompact),
                 st.c_rlc_parallel ? (zh ? "并联" : "Parallel") : (zh ? "串联" : "Series"));
    } else {
        snprintf(hdr, sizeof(hdr), "%s", EeState::circuit_tool_label(st.c_tool, zh && !kCompact));
    }
    d->draw_text_clipped(4, kBodyY + 1, kW - 8,
                         (zh && !kCompact && UI_Display::hasNonAscii(hdr)) ? 12 : 8,
                         UI_COL_INK, -1, hdr);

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

    const int form_y = kBodyY + (kCompact ? 10 : 14);
    const int vis_f = kCompact ? 2 : 3;
    st.c_form.ensure_visible(static_cast<uint8_t>(vis_f));
    drawFormFields(d, st.c_form, labels, units, form_y, vis_f);

    // Live zero-CAS result box
    const int ry = form_y + (st.c_form.count < vis_f ? st.c_form.count : vis_f) * (kCompact ? 11 : 14) + 2;
    const int rh = kSoftY - ry - 1;
    if (rh >= 11) {
        d->draw_rect(2, ry, kW - 4, rh, UI_COL_BORDER, UI_COL_SURFACE);
        char l1[64]{}, l2[64]{}, l3[64]{};
        if (st.c_tool == CircuitTool::Phasor) {
            if (st.c_phasor_ok) {
                char r1[32], p1[32];
                format_rect(st.c_zres, r1, sizeof(r1));
                format_polar(st.c_zres, p1, sizeof(p1));
                snprintf(l1, sizeof(l1), "Res = %s", r1);
                snprintf(l2, sizeof(l2), "Pol = %s", p1);
                if (st.c_y1_ok) {
                    char ys[32];
                    format_rect(st.c_y1, ys, sizeof(ys));
                    snprintf(l3, sizeof(l3), "Y1=1/Z1=%s S", ys);
                }
            } else {
                snprintf(l1, sizeof(l1), "Fmt: 50+20j or 10<30");
            }
        } else if (st.c_tool == CircuitTool::Rlc) {
            if (st.c_rlc.valid) {
                char f0s[20], bws[20], x0s[20];
                calcEeFormatEngScalar(st.c_rlc.f0, f0s, sizeof(f0s));
                calcEeFormatEngScalar(st.c_rlc.bw, bws, sizeof(bws));
                calcEeFormatEngScalar(st.c_rlc.x0, x0s, sizeof(x0s));
                snprintf(l1, sizeof(l1), "f0=%sHz  Q=%.4g  z=%.3g", f0s, st.c_rlc.q, st.c_rlc.zeta);
                snprintf(l2, sizeof(l2), "BW=%sHz  X0=%sOhm", bws, x0s);
                char fl[20], fh[20];
                calcEeFormatEngScalar(st.c_rlc.f_lo, fl, sizeof(fl));
                calcEeFormatEngScalar(st.c_rlc.f_hi, fh, sizeof(fh));
                snprintf(l3, sizeof(l3), "fL=%sHz  fH=%sHz", fl, fh);
            } else {
                snprintf(l1, sizeof(l1), "Enter R, L, C > 0");
            }
        } else if (st.c_tool == CircuitTool::TransLine) {
            if (st.c_tl.valid) {
                snprintf(l1, sizeof(l1), "G=%.4f<%.1fd  VSWR=%.3g",
                         st.c_tl.gamma_mag, st.c_tl.gamma_deg, st.c_tl.vswr);
                snprintf(l2, sizeof(l2), "RL=%.2fdB  ML=%.2fdB", st.c_tl.rl_db, st.c_tl.ml_db);
                if (st.c_tl.zin_open) {
                    snprintf(l3, sizeof(l3), "Zin = Open (inf)");
                } else {
                    char zs[32];
                    format_rect(st.c_tl.zin, zs, sizeof(zs));
                    snprintf(l3, sizeof(l3), "Zin = %s Ohm", zs);
                }
            } else {
                snprintf(l1, sizeof(l1), "Enter Z0>0, ZL, l/lambda");
            }
        } else {
            if (st.c_div.valid) {
                char rts[20], is[20], ps[20];
                calcEeFormatEngScalar(st.c_div.rth, rts, sizeof(rts));
                calcEeFormatEngScalar(st.c_div.current, is, sizeof(is));
                calcEeFormatEngScalar(st.c_div.p_r1 + st.c_div.p_r2, ps, sizeof(ps));
                snprintf(l1, sizeof(l1), "Vout=%.4gV  Rth=%sOhm", st.c_div.vout, rts);
                snprintf(l2, sizeof(l2), "I=%sA  Ptot=%sW", is, ps);
                char e1[20], e2[20];
                calcEeFormatEngScalar(st.c_div.e24_r1, e1, sizeof(e1));
                calcEeFormatEngScalar(st.c_div.e24_r2, e2, sizeof(e2));
                snprintf(l3, sizeof(l3), "E24: R1~%s  R2~%s", e1, e2);
            } else {
                snprintf(l1, sizeof(l1), "Enter Vin, R1>0, R2>0");
            }
        }
        d->draw_text_clipped(5, ry + 2, kW - 10, 8, UI_COL_INK, -1, l1);
        if (rh >= 22 && l2[0]) d->draw_text_clipped(5, ry + 11, kW - 10, 8, UI_COL_TEXT, -1, l2);
        if (rh >= 32 && l3[0]) d->draw_text_clipped(5, ry + 20, kW - 10, 8, UI_COL_MUTED, -1, l3);
    }

    const char *m2 = (st.c_tool == CircuitTool::Phasor) ? EeState::phasor_op_label(st.c_phasor_op)
                   : (st.c_tool == CircuitTool::Rlc) ? (st.c_rlc_parallel ? "Par" : "Ser") : "";
    const char *m3 = (st.c_tool == CircuitTool::Phasor || st.c_tool == CircuitTool::TransLine) ? "j / <" : "";
    drawSoftkeys(d, zh ? "工具" : "Tool", m2, m3, zh ? "清空" : "Clr", "->Calc", zh ? "主页" : "Home");
}

void drawTabPicker(UI_Display *d, const EeState &st) noexcept {
    const int mw = kCompact ? (kW - 10) : 210;
    const int mh = kCompact ? 40 : 54;
    const int mx = (kW - mw) / 2;
    const int my = (LCD_PIX_H - mh) / 2;
    d->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
    d->draw_rect(mx + 1, my + 1, mw - 2, 12, -1, UI_COL_INK);
    d->draw_text_centered(mx + 2, my + 2, mw - 4, 8, UI_COL_WHITE, -1,
                          st.chinese && !kCompact ? "EE 视图 (1-4)" : "EE Views (1-4)");
    const int cw = (mw - 10) / 4;
    for (int i = 0; i < 4; ++i) {
        const int cx = mx + 4 + i * cw;
        const int cy = my + 16;
        const int ch = mh - 20;
        const bool sel = (st.tab_picker_sel == static_cast<uint8_t>(i));
        d->draw_round_rect(cx, cy, cw - 2, ch, sel ? UI_COL_INK : UI_COL_BORDER,
                           sel ? UI_COL_INK : UI_COL_SURFACE);
        char num[3] = {static_cast<char>('1' + i), '\0', '\0'};
        d->draw_text_raw(cx + 2, cy + 2, 8, sel ? UI_COL_WHITE : UI_COL_MUTED, -1, num);
        const char *lbl = EeState::tab_label(static_cast<EeTab>(i), st.chinese && !kCompact);
        const uint8_t fs = (UI_Display::hasNonAscii(lbl) && !kCompact) ? 12 : 8;
        d->draw_text_centered(cx + 1, cy + ch - fs - 3, cw - 4, fs,
                              sel ? UI_COL_WHITE : UI_COL_INK, -1, lbl);
    }
}

void renderEe(UI_Display *d, EeState &st, const flint::input::StickyModifier &mod) noexcept {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    drawTopBar(d, st, mod);
    switch (st.tab) {
    case EeTab::Formulas: drawFormulas(d, st); break;
    case EeTab::Systems:  drawSystems(d, st);  break;
    case EeTab::Block:    drawBlock(d, st);    break;
    case EeTab::Circuit:  drawCircuit(d, st);  break;
    default: break;
    }
    if (st.tab_picker_open) drawTabPicker(d, st);
    drawToast(d, st);
    d->endFrame();
}

// Generic form key handler; returns true if key was consumed.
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
    if (sh && key == K::On) {
        st.exit_state = EeExit::Shutdown;
        return;
    }
    if (key == K::Home) {
        st.exit_state = EeExit::Home;
        return;
    }

    // Cancel running CAS with ON/Esc
    if (st.is_cas_busy() && (key == K::On || key == K::Esc)) {
        st.cancel_cas(now_ms);
        return;
    }

    // VIEWS tab picker modal
    if (st.tab_picker_open) {
        if (key == K::Views || key == K::Esc || key == K::On || key == K::F6) {
            st.tab_picker_open = false;
            st.dirty = true;
            return;
        }
        if (key == K::Left && st.tab_picker_sel > 0U) { --st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Right && st.tab_picker_sel < 3U) { ++st.tab_picker_sel; st.dirty = true; return; }
        if (key == K::Enter || key == K::F1) {
            st.open_tab(static_cast<EeTab>(st.tab_picker_sel));
            return;
        }
        const int d = flint::ui::key_to_digit(key);
        if (d >= 1 && d <= 4) {
            st.open_tab(static_cast<EeTab>(d - 1));
            return;
        }
        return;
    }

    // Global tab switching: VIEWS or SH+F1..F4
    if (key == K::Views) {
        st.toggle_tab_picker();
        if (sh) mod.consume_shift();
        return;
    }
    if (sh && (key == K::F1 || key == K::F2 || key == K::F3 || key == K::F4)) {
        const uint8_t idx = (key == K::F1) ? 0U : (key == K::F2) ? 1U : (key == K::F3) ? 2U : 3U;
        mod.consume_shift();
        st.open_tab(static_cast<EeTab>(idx));
        return;
    }

    // Per-tab dispatch
    if (st.tab == EeTab::Formulas) {
        if (st.f_view == FormulaView::CatGrid) {
            int chosen = -1;
            if (handleGridNav(st.f_cat_grid, key, chosen)) {
                if (chosen >= 0) st.formula_select_cat(static_cast<uint8_t>(chosen));
                st.dirty = true;
            } else if (key == K::F2) {
                st.formula_select_cat(EE_CAT_ALL);
            } else if (key == K::F5) {
                st.toggle_tab_picker();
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
            if (key == K::F2) {
                st.f_query[0] = '\0'; st.f_query_len = 0U; st.formula_refresh_filter(); return;
            }
            if (key == K::F5 || key == K::F6 || key == K::On || key == K::Esc) {
                st.f_view = FormulaView::CatGrid; st.dirty = true; return;
            }
            if (key == K::Backspace && st.f_query_len > 0U) {
                st.f_query[--st.f_query_len] = '\0';
                st.formula_refresh_filter();
                return;
            }
            const char ch = flint::pal::keymap::alpha_char(key, false);
            if (ch != '\0' && st.f_query_len + 1U < sizeof(st.f_query)) {
                st.f_query[st.f_query_len++] = ch;
                st.f_query[st.f_query_len] = '\0';
                st.formula_refresh_filter();
            }
            return;
        }
        // FormulaView::Solve
        if (key == K::Enter || key == K::F1) { (void)st.formula_begin_solve(now_ms); return; }
        if (key == K::F2) { st.f_form.clear_active(); st.dirty = true; return; }
        if (key == K::F3) { (void)st.formula_send_to_calc(); return; }
        if (key == K::F4) { (void)st.formula_open_plot(now_ms); return; }
        if (key == K::F6 || key == K::On || key == K::Esc) {
            st.f_view = FormulaView::List; st.dirty = true; return;
        }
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
            if (key == K::Enter || key == K::F1) {
                (void)st.sys_load_expr(st.s_tf_form.field(0U), now_ms, true);
                return;
            }
            if (key == K::F2) { st.s_tf_form.insert("s"); st.dirty = true; return; }
            if (key == K::F3) { st.s_tf_form.insert("(s+"); st.dirty = true; return; }
            if (key == K::F4) { st.s_tf_form.insert(")/"); st.dirty = true; return; }
            if (key == K::F5) { st.s_tf_form.clear_active(); st.dirty = true; return; }
            if (key == K::F6 || key == K::On || key == K::Esc) {
                st.s_view = SystemsView::Plot; st.dirty = true; return;
            }
            bool edited = false;
            if (handleFormKey(st.s_tf_form, key, mod, 1U, edited)) st.dirty = true;
            return;
        }
        if (st.s_view == SystemsView::Info) {
            if (key == K::Up && st.sys && st.sys->info_scroll > 0) { --st.sys->info_scroll; st.dirty = true; }
            else if (key == K::Down && st.sys) { ++st.sys->info_scroll; st.dirty = true; }
            else if (key == K::F3) { st.sys_send_to_calc(); }
            else if (key == K::F6 || key == K::On || key == K::Esc) {
                st.s_view = SystemsView::Plot; st.dirty = true;
            }
            return;
        }
        // SystemsView::Plot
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
        case K::F3:
            st.s_view = SystemsView::Presets;
            st.dirty = true;
            break;
        case K::F4:
            st.s_view = SystemsView::Info;
            st.dirty = true;
            break;
        case K::F5:
            if (st.sys->kind == SYSPLOT_BODE && !sh) {
                st.sys->use_hz = !st.sys->use_hz;
                st.dirty = true;
            } else {
                if (sh) mod.consume_shift();
                st.sys_send_to_calc();
            }
            break;
        case K::F6:
        case K::On:
        case K::Esc:
            st.exit_state = EeExit::Home;
            break;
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
            if (key == K::F5 && st.b_edit_idx >= 0) {
                (void)st.block_delete_branch(st.b_edit_idx);
                return;
            }
            if (key == K::F6 || key == K::On || key == K::Esc) {
                st.b_view = BlockView::Diagram; st.dirty = true; return;
            }
            bool edited = false;
            if (handleFormKey(st.b_branch_form, key, mod, 4U, edited)) st.dirty = true;
            return;
        }
        if (st.b_view == BlockView::Nodes) {
            if (key == K::Up || key == K::Down) {
                st.b_nodes_focus = static_cast<uint8_t>(1U - st.b_nodes_focus);
                st.dirty = true;
                return;
            }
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
            if (key == K::F6 || key == K::On || key == K::Esc) {
                st.b_view = BlockView::Diagram; st.dirty = true; return;
            }
            return;
        }
        if (st.b_view == BlockView::Result) {
            if (key == K::F1) { st.b_show_steps = !st.b_show_steps; st.dirty = true; return; }
            if (key == K::Up && st.b_show_steps && st.b_steps_scroll > 0) { --st.b_steps_scroll; st.dirty = true; return; }
            if (key == K::Down && st.b_show_steps) { ++st.b_steps_scroll; st.dirty = true; return; }
            if (key == K::F3) { (void)st.block_send_to_calc(); return; }
            if (key == K::F4) { (void)st.block_send_to_bode(now_ms); return; }
            if (key == K::F6 || key == K::On || key == K::Esc) {
                st.b_view = BlockView::Diagram; st.dirty = true; return;
            }
            return;
        }
        // BlockView::Diagram
        switch (key) {
        case K::Left:
        case K::Up:
            if (st.b_graph.branch_count > 0U) {
                st.b_sel_branch = (st.b_sel_branch + st.b_graph.branch_count - 1) % st.b_graph.branch_count;
                st.dirty = true;
            }
            break;
        case K::Right:
        case K::Down:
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
        case K::Enter:
        case K::F6: st.block_begin_edit_branch(st.b_sel_branch); break;
        case K::Backspace:
            if (st.b_graph.branch_count > 1U) (void)st.block_delete_branch(st.b_sel_branch);
            break;
        case K::On:
        case K::Esc:
            st.exit_state = EeExit::Home;
            break;
        default: break;
        }
        return;
    }

    // Tab 3: Circuit tools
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
    if (key == K::F6 || key == K::On || key == K::Esc) {
        st.exit_state = EeExit::Home;
        return;
    }
    if (key == K::Enter) {
        st.circuit_recompute();
        st.dirty = true;
        return;
    }
    bool edited = false;
    if (handleFormKey(st.c_form, key, mod, 3U, edited)) {
        if (edited) st.circuit_recompute();
        st.dirty = true;
    }
}

}  // namespace

int RunEeApp(UI_Display *disp) {
    if (!disp || !disp->hasBuffer()) return EE_APP_HOME;

    EeState *st = new (std::nothrow) EeState();
    if (!st) {
        UI_OOM();
        return EE_APP_HOME;
    }

    const double aspect = static_cast<double>(kBodyH - 12) / static_cast<double>(kW - 4);
    st->init(aspect, ui_is_zh());
    flint::input::StickyModifier mod{};

    while (st->exit_state == EeExit::Running) {
        const uint32_t now_ms = flint::pal::os::ticks_ms();
        st->tick(now_ms);
        if (st->dirty) {
            st->dirty = false;
            renderEe(disp, *st, mod);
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

        flint::pal::KeyEvent ev{};
        while (st->exit_state == EeExit::Running && flint::pal::input::pop_event(ev)) {
            if (!ev.pressed) continue;
            SystemNotifyUserActivity();
            dispatchKey(*st, ev.key, mod, flint::pal::os::ticks_ms());
        }

        if (st->is_cas_busy()) flint::pal::os::sleep_ms(20);
        else                   flint::pal::os::sleep_ms(16);
    }

    const EeExit ex = st->exit_state;
    st->shutdown_resources();
    delete st;

    if (ex == EeExit::Shutdown) return EE_APP_SHUTDOWN;
    if (ex == EeExit::Handoff)  return EE_APP_HANDOFF;
    return EE_APP_HOME;
}
