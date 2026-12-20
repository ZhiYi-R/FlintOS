/**
 * @file Frontends/prime/PrimeCalcPopups.cpp
 * @brief Complete 39GII-style popup suite (all 24 CalcPopup views + List Stats view) for HP Prime.
 */
#include "PrimeCalcInternal.hpp"

#include "CalcCatalog.h"
#include "CalcDecimal.h"
#include "CalcEE.h"
#include "CalcStats.h"
#include "CalcSysPlot.h"
#include "pal/caps.hpp"
#include "pal/keymap.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace flint::prime::calc_ui {

namespace {

static const char *const kMenuItemsZh[MENU_ITEM_COUNT] = {
    "CAS 函数目录",
    "电子工程公式 (%s)",
    "用户变量 (%s)",
    "矩阵编辑器 (%s)",
    "列表编辑器 (%s)",
    "2D 函数绘图 (%s)",
    "2D 自然排版查看",
    "模式设置 (%s)",
    "清空历史记录",
    "重启 CAS 引擎"
};

static const char *const kPlotCalcZh[PLOT_CALC_COUNT] = {
    "求零点 (f = 0)",
    "局部极小值",
    "局部极大值",
    "曲线交点",
    "斜率 dy/dx [5:实时]",
    "跳转 x [6 / 0=原点]",
    "绘图窗口设置",
    "数值表 (NUM)",
    "数值定积分 [9]",
    "波特 / 根轨迹 / 奈氏图"
};

void formatMenuItem(int idx, bool zh, char *buf, size_t cap) {
    if (idx < 0 || idx >= MENU_ITEM_COUNT) { if (cap > 0U) buf[0] = '\0'; return; }
    const char *fmt = zh ? kMenuItemsZh[idx] : kMenuItems[idx];
    const auto &lbl = flint::pal::keymap::labels();
    switch (idx) {
    case 1: snprintf(buf, cap, fmt, lbl.ee_combo); break;
    case 2: snprintf(buf, cap, fmt, lbl.vars); break;
    case 3: snprintf(buf, cap, fmt, lbl.matrix_combo); break;
    case 4: snprintf(buf, cap, fmt, lbl.list_combo); break;
    case 5: snprintf(buf, cap, fmt, lbl.symb); break;
    case 7: snprintf(buf, cap, fmt, lbl.modes_combo); break;
    default: snprintf(buf, cap, "%s", fmt); break;
    }
}

void fmtStatNum(char (&buf)[32], double v) {
    if (isnan(v)) strcpy(buf, ui_tr("n/a", "无"));
    else if (!isfinite(v)) strcpy(buf, ui_tr("overflow", "超出范围"));
    else if (fabs(v) >= 1e12 && fabs(v) <= 9007199254740992.0 && floor(v) == v) {
        calc_decimal::format(buf, v, 17);
    } else {
        calc_decimal::format(buf, (v == 0.0) ? 0.0 : v, 13);
    }
}

void drawStatsView(PrimeDisplay *disp, const CalcStats &s, StatsPage page, unsigned point, int slot,
                   int mx, int my, int mw, int mh) {
    const bool pair = (page == STAT_FIT || page == STAT_GRAPH);
    const bool flatX = (s.x.low == s.x.high);
    const bool flatY = (s.y.low == s.y.high);
    const bool box = (page == STAT_BOX_X || page == STAT_BOX_Y);
    const bool second = (page == STAT_Y || page == STAT_BOX_Y);
    const bool zh = isZh();

    char title[64];
    const char *t_graph = zh ? "散点 < >" : "Scatter < >";
    const char *t_fit   = zh ? "Y = aX + b" : "Y = aX + b";
    const char *t_box   = zh ? "箱线图" : "Box Plot";
    const char *t_stat  = zh ? "统计摘要" : "Stats";
    if (pair) snprintf(title, sizeof(title), "%s  X:L%d Y:L%d n=%d", page == STAT_GRAPH ? t_graph : t_fit, slot, s.ySlot, s.n);
    else snprintf(title, sizeof(title), "%s  %c:L%d  n=%d", box ? t_box : t_stat, second ? 'Y' : 'X', second ? s.ySlot : slot, s.n);
    drawPopupFrame(disp, mx, my, mw, mh, title);

    if (box) {
        calc_stats::Box bx;
        if (!calc_stats::box(s, second, bx)) return;
        const auto &c = second ? s.y : s.x;
        const int x0 = mx + 20, x1 = mx + mw - 20;
        const int by = my + 50;
        auto px = [&](unsigned t) { return x0 + static_cast<int>((t * static_cast<unsigned>(x1 - x0) + 127U) / 255U); };
        const int l = px(bx.mark[0]), mid = px(bx.mark[1]), r = px(bx.mark[2]);
        if (c.low != c.high) {
            disp->drawHLine(x0, x1, by, kColInk);
            disp->drawVLine(x0, by - 5, by + 5, kColInk);
            disp->drawVLine(x1, by - 5, by + 5, kColInk);
        }
        if (r > l) disp->drawRect(l, by - 7, r - l + 1, 15, kColInk, kColSurface);
        disp->drawVLine(mid, by - 8, by + 8, kColCurve[0]);
        char a[32], b[32];
        fmtStatNum(a, c.low); fmtStatNum(b, c.high);
        disp->drawTextRaw(x0, by + 12, 8, kColMuted, -1, a);
        disp->drawTextRight(x1, by + 12, 8, kColMuted, -1, b);
        for (int i = 0; i < 3; ++i) {
            const int ry = my + 82 + i * 20;
            if (i == 1) disp->fillRect(mx + 2, ry - 2, mw - 4, 19, kColAltRow);
            disp->drawTextRaw(mx + 12, ry + 3, 12, kColText, -1,
                              i == 0 ? "Q1" : (i == 1 ? ui_tr("Median", "中位数") : "Q3"));
            fmtStatNum(a, bx.value[i]);
            if (i == 1 && bx.belowRange) strcpy(a, ui_tr("below", "低于范围"));
            disp->drawTextRight(mx + mw - 12, ry + 3, 12, kColInk, -1, a);
        }
        return;
    }

    if (page == STAT_GRAPH) {
        const int gx0 = mx + 12, gy0 = my + 26, gw = mw - 24, gh = mh - 48;
        disp->drawRect(gx0, gy0, gw, gh, kColBorder, kColWhite);
        auto sx = [&](unsigned t) { return gx0 + 6 + static_cast<int>((t * static_cast<unsigned>(gw - 12) + 127U) / 255U); };
        auto sy = [&](unsigned t) { return gy0 + gh - 6 - static_cast<int>((t * static_cast<unsigned>(gh - 12) + 127U) / 255U); };
        if (!flatX) disp->drawLine(sx(s.line[0]), sy(s.line[1]), sx(s.line[2]), sy(s.line[3]), kColCurve[1]);
        for (int i = 0; i < s.n; ++i) {
            disp->fillRect(sx(s.point[i][0]) - 2, sy(s.point[i][1]) - 2, 5, 5, kColCurve[0]);
        }
        if (point < static_cast<unsigned>(s.n)) {
            const int px = sx(s.point[point][0]), py = sy(s.point[point][1]);
            disp->drawRect(px - 4, py - 4, 9, 9, kColInk, -1);
            char xa[32], ya[32], rbuf[72];
            fmtStatNum(xa, s.pair[point][0]);
            fmtStatNum(ya, s.pair[point][1]);
            snprintf(rbuf, sizeof(rbuf), "#%u  X=%s  Y=%s", point + 1U, xa, ya);
            disp->drawTextCentered(mx + 6, my + mh - 16, mw - 12, 8, kColInk, -1, rbuf);
        }
        return;
    }

    static const char *const one_en[5] = {"Mean", "Pop. SD", "Sample SD", "Minimum", "Maximum"};
    static const char *const one_zh[5] = {"均值", "总体标准差", "样本标准差", "最小值", "最大值"};
    static const char *const fit_en[5] = {"Slope a", "Intercept b", "Pearson r", "Mean X", "Mean Y"};
    static const char *const fit_zh[5] = {"斜率 a", "截距 b", "相关系数 r", "X 均值", "Y 均值"};
    const auto &c = second ? s.y : s.x;
    const double vals[5] = {
        pair ? s.slope : c.mean, pair ? s.intercept : c.population,
        pair ? s.r : c.sample,   pair ? s.x.mean : c.low, pair ? s.y.mean : c.high,
    };
    for (int i = 0; i < 5; ++i) {
        const int ry = my + 28 + i * 24;
        if (i & 1) disp->fillRect(mx + 2, ry - 2, mw - 4, 23, kColAltRow);
        disp->drawTextRaw(mx + 12, ry + 5, 12, kColText, -1, pair ? (zh ? fit_zh[i] : fit_en[i]) : (zh ? one_zh[i] : one_en[i]));
        char buf[32];
        fmtStatNum(buf, vals[i]);
        disp->drawTextRight(mx + mw - 12, ry + 5, 12, kColInk, -1, buf);
    }
    const char *hint = pair && flatX ? ui_tr("Constant X: no unique fit", "X 为常数: 无法唯一拟合")
                     : pair && flatY ? ui_tr("Constant Y: r is undefined", "Y 为常数: r 无定义")
                                     : ui_tr("F1-F4: View   F5: Next Y   F6: Back", "F1-F4: 视图   F5: 换Y   F6: 返回");
    disp->drawTextCentered(mx + 6, my + mh - 18, mw - 12, hasNonAscii(hint) ? 12 : 8, kColMuted, -1, hint);
}

void drawPrettyBand(PrimeDisplay *disp, CalcState *st, const CalcHistEntry &e) {
    const int mode = st->pretty_view_mode % 3;
    const char *text = (mode == 2) ? e.expr : e.visibleResult(st->live_matrix);
    const int top_off = (mode == 0) ? (kPrettyH - st->pretty_last_res_h) : 0;
    flint::gfx::Canvas cv = make_canvas(disp);
    calcPrettyRenderEx(&cv, text, kPrettyX, kPrettyY + top_off, kPrettyW, st->pretty_last_res_h,
                       st->pretty_pan_x, st->pretty_pan_y, PRETTY_ALIGN_CENTER, false,
                       flint::gfx::Color::Ink, &st->pretty_bounds);
}

}  // namespace

void drawPopupFrame(PrimeDisplay *disp, int mx, int my, int mw, int mh,
                    const char *title, const char *right_hint) {
    disp->resetClip();
    disp->drawRect(mx, my, mw, mh, kColInk, kColWhite);
    disp->fillRect(mx + 1, my + 1, mw - 2, 19, kColInk);
    int max_tw = mw - 16;
    if (right_hint && right_hint[0]) {
        const uint8_t rf = hasNonAscii(right_hint) ? 12 : 8;
        const int rw = disp->measureTextPx(right_hint, rf);
        disp->drawTextRaw(mx + mw - 7 - rw, my + (rf == 12 ? 4 : 6), rf, kColPillBg, -1, right_hint);
        max_tw -= rw + 10;
    }
    if (title && max_tw > 10) {
        disp->drawTextClipped(mx + 7, my + 4, max_tw, 12, kColWhite, -1, title);
    }
}

void drawPopupOverlay(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    if (st->popup == POPUP_NONE) return;
    const bool zh = isZh();

    int mx = 16, my = kContentY + 10, mw = kW - 32, mh = kContentH - 20;
    view.last_popup_x = mx;
    view.last_popup_y = my;
    view.last_popup_w = mw;
    view.last_popup_h = mh;
    view.last_popup_scroll = 0;
    view.last_popup_rows = 0;

    if (st->popup == POPUP_VIEWS) {
        mx = 22; my = kContentY + 16; mw = kW - 44; mh = kContentH - 32;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("VIEWS", "切换视图"), "1-6 / ENTER");
        static const char *const views_en[6] = {"1  Calc", "2  SYMB", "3  Plot", "4  NUM", "5  Matrix", "6  List"};
        static const char *const views_zh[6] = {"1  计算", "2  函数", "3  绘图", "4  数表", "5  矩阵", "6  列表"};
        const char *const *views = zh ? views_zh : views_en;
        const int cw = (mw - 24) / 2;
        const int ch = 38;
        for (int i = 0; i < 6; ++i) {
            const int cx = mx + 8 + (i % 2) * (cw + 8);
            const int cy = my + 28 + (i / 2) * (ch + 8);
            const bool sel = (i == st->popup_sel);
            disp->drawRoundRect(cx, cy, cw, ch, sel ? kColInk : kColBorder, sel ? kColFocusBg : kColAltRow);
            disp->drawTextRaw(cx + 12, cy + 13, 12, sel ? kColWhite : kColText, -1, views[i]);
        }
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        return;
    }

    if (st->popup == POPUP_CONFIRM) {
        mx = 28; my = kContentY + 54; mw = kW - 56; mh = 86;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Confirm", "确认操作"));
        disp->drawTextCentered(mx + 8, my + 32, mw - 16, 12, kColInk, -1,
                               st->popup_sel == 8
                                   ? ui_tr("Clear all history?", "清空全部历史记录?")
                                   : ui_tr("Erase all vars incl. M1-L9?", "清除全部变量(含M1-L9)?"));
        disp->drawTextCentered(mx + 8, my + 60, mw - 16, hasNonAscii(ui_tr("OK", "确定")) ? 12 : 8, kColMuted, -1,
                               ui_tr("ENTER / F5: OK     F6: Cancel", "ENTER / F5: 确定   F6: 取消"));
        return;
    }

    if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const CalcTemplateItem *items = (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
        const int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const char *title = (st->popup == POPUP_CAS) ? ui_tr("CAS Templates", "CAS 常用模板")
                                                     : ui_tr("Math Functions", "常用数学函数");
        mx = 14; my = kContentY + 12; mw = kW - 28; mh = kContentH - 24;
        drawPopupFrame(disp, mx, my, mw, mh, title, "1-0 / ENTER");
        const int cw = (mw - 20) / 2;
        const int ch = 26;
        for (int i = 0; i < count; ++i) {
            const int r = i / 2, c = i % 2;
            const int cx = mx + 6 + c * (cw + 8);
            const int cy = my + 26 + r * (ch + 3);
            const bool sel = (i == st->popup_sel);
            disp->drawRoundRect(cx, cy, cw, ch, sel ? kColInk : (r & 1 ? kColAltRow : kColWhite),
                                sel ? kColFocusBg : (r & 1 ? kColAltRow : kColWhite));
            snprintf(st->scratch, sizeof(st->scratch), "%c  %s", (i < 9) ? static_cast<char>('1' + i) : '0', items[i].label);
            disp->drawTextClipped(cx + 8, cy + 8, cw - 12, 8, sel ? kColWhite : kColText, -1, st->scratch);
        }
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        return;
    }

    if (st->popup == POPUP_MENU) {
        mx = 30; my = kContentY + 10; mw = kW - 60; mh = kContentH - 20;
        const int vis = 7;
        const int scroll = menuFirst(st->popup_sel);
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = scroll; view.last_popup_rows = vis;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Menu", "主菜单"), ui_tr("1-0 / OK", "1-0 / 确定"));
        for (int r = 0; r < vis; ++r) {
            const int i = scroll + r;
            if (i >= MENU_ITEM_COUNT) break;
            const int ry = my + 23 + r * 21;
            const bool sel = (i == st->popup_sel);
            disp->fillRect(mx + 4, ry, mw - 12, 20, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            char label[64];
            formatMenuItem(i, zh, label, sizeof(label));
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", (i < 9) ? (i + 1) : 0, label);
            disp->drawTextClipped(mx + 10, ry + 4, mw - 24, 12, sel ? kColWhite : kColText, -1, st->scratch);
        }
        disp->drawScrollbar(mx + mw - 6, my + 23, vis * 21, MENU_ITEM_COUNT, vis, static_cast<uint32_t>(scroll));
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        mx = 10; my = kContentY + 8; mw = kW - 20; mh = kContentH - 16;
        const int vis = 7;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->cat_scroll; view.last_popup_rows = vis;
        char hdr[64], cnt[12];
        snprintf(hdr, sizeof(hdr), "CAS [%s] %s_", calcCatalogCatName(st->cat_id, zh), st->cat_query);
        snprintf(cnt, sizeof(cnt), "%d", st->cat_match_count);
        drawPopupFrame(disp, mx, my, mw, mh, hdr, cnt);
        if (st->cat_match_count <= 0) {
            disp->drawTextCentered(mx + 8, my + 78, mw - 16, 12, kColMuted, -1, ui_tr("No matching commands", "无匹配命令"));
            return;
        }
        for (int r = 0; r < vis; ++r) {
            const int idx = st->cat_scroll + r;
            if (idx >= st->cat_match_count) break;
            const CalcCatalogEntry *e = calcCatalogGet(static_cast<int>(st->cat_matches[idx]));
            if (!e) continue;
            const int ry = my + 23 + r * 19;
            const bool sel = (idx == st->popup_sel);
            disp->fillRect(mx + 4, ry, mw - 12, 18, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            disp->drawTextClipped(mx + 8, ry + 5, 134, 8, sel ? kColWhite : kColInk, -1, e->tmpl);
            const char *eh = (zh && e->hint_zh) ? e->hint_zh : e->hint;
            disp->drawTextClipped(mx + 146, ry + 3, mw - 160, hasNonAscii(eh) ? 12 : 8,
                                  sel ? kColPillBg : kColMuted, -1, eh);
        }
        disp->drawScrollbar(mx + mw - 6, my + 23, vis * 19,
                            static_cast<uint32_t>(st->cat_match_count), vis, static_cast<uint32_t>(st->cat_scroll));
        disp->drawHLine(mx + 4, mx + mw - 5, my + mh - 20, kColBorder);
        const CalcCatalogEntry *cur = calcCatalogGet(static_cast<int>(st->cat_matches[st->popup_sel]));
        if (cur) {
            const char *ch = (zh && cur->hint_zh) ? cur->hint_zh : cur->hint;
            disp->drawTextClipped(mx + 8, my + mh - 15, mw - 16, hasNonAscii(ch) ? 12 : 8, kColMuted, -1, ch);
        }
        return;
    }

    if (st->popup == POPUP_EE) {
        mx = 8; my = kContentY + 8; mw = kW - 16; mh = kContentH - 16;
        const int vis = 6;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->ee.scroll; view.last_popup_rows = vis;
        char hdr[64], cnt[12];
        snprintf(hdr, sizeof(hdr), "EE [%s] %s_", calcEeCatName(st->ee.cat_id, zh), st->ee.query);
        snprintf(cnt, sizeof(cnt), "%d", st->ee.match_count);
        drawPopupFrame(disp, mx, my, mw, mh, hdr, cnt);
        if (st->ee.match_count <= 0) {
            disp->drawTextCentered(mx + 8, my + 78, mw - 16, 12, kColMuted, -1, calcEeUiStr(EE_STR_NO_MATCH, zh));
            return;
        }
        for (int r = 0; r < vis; ++r) {
            const int idx = st->ee.scroll + r;
            if (idx >= st->ee.match_count) break;
            const EeFormulaEntry *e = calcEeGet(static_cast<int>(st->ee.matches[idx]));
            if (!e) continue;
            const int ry = my + 22 + r * 18;
            const bool sel = (idx == st->popup_sel);
            disp->fillRect(mx + 4, ry, mw - 12, 17, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            const char *title = (zh && e->name_zh) ? e->name_zh : e->name_en;
            const char *badge = (e->kind == EE_KIND_CONST) ? "[C]"
                              : (e->kind == EE_KIND_TMPL) ? "[CAS]"
                              : e->plot_f1 ? "[EQ+P]" : "[EQ]";
            const int bw = disp->measureTextPx(badge, 8);
            disp->drawTextClipped(mx + 8, ry + 3, mw - 22 - bw, 12, sel ? kColWhite : kColText, -1, title);
            disp->drawTextRaw(mx + mw - 10 - bw, ry + 5, 8, sel ? kColPillBg : kColMuted, -1, badge);
        }
        disp->drawScrollbar(mx + mw - 6, my + 22, vis * 18,
                            static_cast<uint32_t>(st->ee.match_count), vis, static_cast<uint32_t>(st->ee.scroll));
        const int py = my + 132;
        disp->drawHLine(mx + 3, mx + mw - 4, py - 1, kColBorder);
        disp->fillRect(mx + 3, py, mw - 6, mh - 135, kColSurface);
        const EeFormulaEntry *cur = calcEeGet(static_cast<int>(st->ee.matches[st->popup_sel]));
        if (cur && cur->pretty) {
            flint::gfx::Canvas cv = make_canvas(disp);
            calcPrettyRenderEx(&cv, cur->pretty, mx + 6, py + 2, mw - 12, mh - 139,
                               0, 0, PRETTY_ALIGN_CENTER, true, flint::gfx::Color::Ink, nullptr);
        }
        return;
    }

    if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
        mx = 10; my = kContentY + 8; mw = kW - 20; mh = kContentH - 16;
        const char *title = e ? ((zh && e->name_zh) ? e->name_zh : e->name_en) : "EE Solver";
        drawPopupFrame(disp, mx, my, mw, mh, title, (e && e->kind == EE_KIND_EQ) ? calcEeUiStr(EE_STR_ONE_BLANK, zh) : "CAS");
        if (!e) return;
        disp->drawTextClipped(mx + 8, my + 24, mw - 16, 8, kColMuted, -1, e->pretty);
        constexpr int vis_rows = 4;
        if (st->ee.field_sel < st->ee.field_scroll) st->ee.field_scroll = st->ee.field_sel;
        if (st->ee.field_sel >= st->ee.field_scroll + vis_rows) {
            st->ee.field_scroll = static_cast<uint8_t>(st->ee.field_sel - vis_rows + 1);
        }
        for (int r = 0; r < vis_rows; ++r) {
            const int i = st->ee.field_scroll + r;
            if (i >= e->param_count) break;
            const int ry = my + 39 + r * 26;
            const bool sel = (i == st->ee.field_sel);
            disp->drawTextClipped(mx + 10, ry + 6, 40, 8, sel ? kColInk : kColText, -1, e->params[i].sym);
            disp->drawRect(mx + 52, ry + 1, mw - 108, 20, sel ? kColInk : kColBorder, sel ? kColSurface : kColWhite);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->ee.fields[i], sel ? "_" : "");
            disp->drawTextClipped(mx + 58, ry + 7, mw - 120, 8, kColInk, -1, st->scratch);
            if (e->params[i].unit && e->params[i].unit[0]) {
                disp->drawTextClipped(mx + mw - 50, ry + 7, 42, 8, kColMuted, -1, e->params[i].unit);
            }
        }
        const char *res = st->ee.solve_pending ? calcEeUiStr(EE_STR_SOLVING, zh)
                        : st->ee.result_banner[0] ? st->ee.result_banner
                        : ui_tr("Leave one blank, ENTER: Solve", "留空一项后按 ENTER 求解");
        disp->fillRect(mx + 6, my + mh - 26, mw - 12, 20, kColInk);
        disp->drawTextCentered(mx + 10, my + mh - 21, mw - 20, hasNonAscii(res) ? 12 : 8, kColWhite, -1, res);
        return;
    }

    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot) {
        const SysPlotSession *sp = st->sys_plot;
        mx = 10; my = kContentY + 10; mw = kW - 20; mh = kContentH - 20;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("G(s) Transfer Function", "G(s) 传递函数"),
                       sp->editing_tf ? ui_tr("DN:Presets", "下键:预设") : ui_tr("UP:Edit", "上键:编辑"));
        disp->drawTextRaw(mx + 10, my + 30, 8, kColInk, -1, "G=");
        disp->drawRect(mx + 28, my + 24, mw - 38, 22, sp->editing_tf ? kColInk : kColBorder,
                       sp->editing_tf ? kColSurface : kColWhite);
        snprintf(st->scratch, sizeof(st->scratch), "%s%s", sp->edit_buf, sp->editing_tf ? "_" : "");
        disp->drawTextClipped(mx + 34, my + 31, mw - 50, 8, kColInk, -1, st->scratch);
        disp->drawHLine(mx + 6, mx + mw - 7, my + 52, kColBorder);

        const int n_pr = calcSysPresetCount();
        constexpr int vis = 5;
        int sc = 0;
        if (sp->preset_sel >= vis) sc = sp->preset_sel - vis + 1;
        if (sc > n_pr - vis && n_pr > vis) sc = n_pr - vis;
        for (int r = 0; r < vis; ++r) {
            const int idx = sc + r;
            if (idx >= n_pr) break;
            const SysTfPreset *pr = calcSysPresetGet(idx);
            if (!pr) continue;
            const int ry = my + 58 + r * 22;
            const bool sel = (!sp->editing_tf && idx == sp->preset_sel);
            disp->fillRect(mx + 6, ry, mw - 16, 21, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            disp->drawTextClipped(mx + 10, ry + 5, 118, 12, sel ? kColWhite : kColText, -1,
                                  (zh && pr->label_zh) ? pr->label_zh : pr->label_en);
            disp->drawTextClipped(mx + 132, ry + 7, mw - 146, 8, sel ? kColPillBg : kColMuted, -1, pr->expr);
        }
        disp->drawScrollbar(mx + mw - 7, my + 58, vis * 22, static_cast<uint32_t>(n_pr), vis, static_cast<uint32_t>(sc));
        return;
    }

    if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot) {
        const SysPlotSession *sp = st->sys_plot;
        mx = 10; my = kContentY + 10; mw = kW - 20; mh = kContentH - 20;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("System Margins & Poles/Zeros", "系统裕度与零极点"));
        int y = my + 28;
        snprintf(st->scratch, sizeof(st->scratch), "G(s) = %s", sp->expr);
        disp->drawTextClipped(mx + 10, y, mw - 20, 8, kColInk, -1, st->scratch); y += 22;

        if (sp->info_has_pm) snprintf(st->scratch, sizeof(st->scratch), "PM: %.2f deg  w_gc=%.3g rad/s", sp->info_pm_deg, sp->info_w_gc);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("PM: inf (no 0 dB crossing)", "PM: 无穷 (无 0dB 穿越)"));
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColText, -1, st->scratch); y += 22;

        if (sp->info_has_gm) snprintf(st->scratch, sizeof(st->scratch), "GM: %+.2f dB  w_pc=%.3g rad/s", sp->info_gm_db, sp->info_w_pc);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("GM: inf (no -180 deg crossing)", "GM: 无穷 (无 -180° 穿越)"));
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColText, -1, st->scratch); y += 22;

        int pos = snprintf(st->scratch, sizeof(st->scratch), ui_tr("Poles(%d): ", "极点(%d): "), sp->info_n_poles);
        for (int i = 0; i < sp->info_n_poles && pos < static_cast<int>(sizeof(st->scratch)) - 18; ++i) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), ", ");
            if (fabs(sp->info_poles[i].im) > 1e-3) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f%+.2fj", sp->info_poles[i].re, sp->info_poles[i].im);
            else pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f", sp->info_poles[i].re);
        }
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColText, -1, st->scratch); y += 22;

        pos = snprintf(st->scratch, sizeof(st->scratch), ui_tr("Zeros(%d): ", "零点(%d): "), sp->info_n_zeros);
        for (int i = 0; i < sp->info_n_zeros && pos < static_cast<int>(sizeof(st->scratch)) - 18; ++i) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), ", ");
            if (fabs(sp->info_zeros[i].im) > 1e-3) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f%+.2fj", sp->info_zeros[i].re, sp->info_zeros[i].im);
            else pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f", sp->info_zeros[i].re);
        }
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColMuted, -1, st->scratch); y += 22;

        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Order: num=%d den=%d   F1-F3: View", "阶次: 分子=%d 分母=%d  F1-F3:视图"),
                 sp->tf.num.deg, sp->tf.den.deg);
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColInk, -1, st->scratch);
        return;
    }

    if (st->popup == POPUP_VARS) {
        mx = 16; my = kContentY + 12; mw = kW - 32; mh = kContentH - 24;
        const int vis = 7;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->vars_scroll; view.last_popup_rows = vis;
        drawPopupFrame(disp, mx, my, mw, mh,
                       st->engine.varsReadFailed() ? ui_tr("VARS (session only)", "变量 (仅本次有效)")
                                                   : ui_tr("Variables (VARS)", "用户变量 (VARS)"),
                       ui_tr("OK:Ins BS:Del", "确定:插 BS:删"));
        if (st->vars_pending || st->purge_pending) {
            disp->drawTextCentered(mx + 8, my + 74, mw - 16, 12, kColMuted, -1, ui_tr("Loading...", "读取中..."));
        } else if (st->vars_list.count <= 0) {
            disp->drawTextCentered(mx + 8, my + 66, mw - 16, 12, kColMuted, -1, ui_tr("No user variables", "暂无用户变量"));
            disp->drawTextCentered(mx + 8, my + 88, mw - 16, 8, kColMuted, -1, "Use a:=5 or f(x):=x^2");
        } else {
            for (int r = 0; r < vis; ++r) {
                const int idx = st->vars_scroll + r;
                if (idx >= st->vars_list.count) break;
                const int ry = my + 23 + r * 20;
                const bool sel = (idx == st->popup_sel);
                disp->fillRect(mx + 4, ry, mw - 12, 19, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
                snprintf(st->scratch, sizeof(st->scratch), "%s = %s",
                         st->vars_list.items[idx].name, st->vars_list.items[idx].preview);
                disp->drawTextClipped(mx + 10, ry + 5, mw - 24, 8, sel ? kColWhite : kColText, -1, st->scratch);
            }
            disp->drawScrollbar(mx + mw - 6, my + 23, vis * 20,
                                static_cast<uint32_t>(st->vars_list.count), vis, static_cast<uint32_t>(st->vars_scroll));
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        drawPopupFrame(disp, kPrettyBoxX, kPrettyBoxY, kPrettyBoxW, kPrettyBoxH,
                       ui_tr("2D Math View", "2D 数学视图"),
                       zh ? "SH:边缘" : "Arrows:Pan");
        if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
            const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
            st->pretty_last_res_h = kPrettyH;
            if (st->pretty_view_mode == 0) {
                CalcPrettyBounds eb{};
                int in_h = 28;
                bool small_in = false;
                if (calcPrettyMeasure(e.expr, false, &eb) && eb.ok && eb.height <= 32) {
                    in_h = (eb.height < 18) ? 20 : (eb.height + 6);
                } else {
                    small_in = true;
                    if (calcPrettyMeasure(e.expr, true, &eb) && eb.ok) in_h = eb.height + 6;
                }
                if (in_h > 40) in_h = 40;
                flint::gfx::Canvas cv = make_canvas(disp);
                calcPrettyRenderEx(&cv, e.expr, kPrettyX, kPrettyY, kPrettyW, in_h,
                                   0, 0, PRETTY_ALIGN_LEFT, small_in, flint::gfx::Color::Text, nullptr);
                disp->drawHLine(kPrettyX + 2, kPrettyX + kPrettyW - 3, kPrettyY + in_h + 2, kColBorder);
                st->pretty_last_res_h = kPrettyH - in_h - 4;
            }
            drawPrettyBand(disp, st, e);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_CALC) {
        mx = 30; my = kContentY + 10; mw = kW - 60; mh = kContentH - 20;
        const int vis = 7;
        int scroll = 0;
        if (st->popup_sel >= vis) scroll = st->popup_sel - vis + 1;
        if (scroll > PLOT_CALC_COUNT - vis) scroll = PLOT_CALC_COUNT - vis;
        if (scroll < 0) scroll = 0;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = scroll; view.last_popup_rows = vis;
        int fk = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
        if (fk < 0) fk = 0;
        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Plot Analysis (f%d)", "图像分析 (f%d)"), fk + 1);
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, "1-0 / OK");
        const char *const *items = zh ? kPlotCalcZh : kPlotCalc;
        for (int r = 0; r < vis; ++r) {
            const int i = scroll + r;
            if (i >= PLOT_CALC_COUNT) break;
            const int ry = my + 23 + r * 21;
            const bool sel = (i == st->popup_sel);
            disp->fillRect(mx + 4, ry, mw - 12, 20, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", (i < 9) ? (i + 1) : 0, items[i]);
            disp->drawTextClipped(mx + 10, ry + 4, mw - 24, 12, sel ? kColWhite : kColText, -1, st->scratch);
        }
        disp->drawScrollbar(mx + mw - 6, my + 23, vis * 21, PLOT_CALC_COUNT, vis, static_cast<uint32_t>(scroll));
        return;
    }

    if (st->popup == POPUP_LIST && st->grid.stats) {
        drawStatsView(disp, st->grid.report, st->grid.stats, st->grid.point, st->grid.data.slot + 1,
                      12, kContentY + 8, kW - 24, kContentH - 16);
        return;
    }

    if (gridPopup(st->popup) && !st->grid.editing) {
        const CalcGrid &g = st->grid.data;
        mx = 14; my = kContentY + 12; mw = kW - 28; mh = kContentH - 24;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        drawPopupFrame(disp, mx, my, mw, mh,
                       g.matrix ? ui_tr("Matrix  M1 - M9", "矩阵  M1 - M9")
                                : ui_tr("List  L1 - L9", "列表  L1 - L9"),
                       ui_tr("1-9: Edit", "1-9: 编辑"));
        if (st->grid.pending && g.cmd == GRID_INDEX) {
            disp->drawTextCentered(mx + 8, my + 78, mw - 16, 12, kColMuted, -1, ui_tr("Reading slots...", "读取槽位中..."));
            return;
        }
        const int cw = (mw - 32) / 3;
        const int ch = 36;
        for (int i = 0; i < 9; ++i) {
            const int cx = mx + 8 + (i % 3) * (cw + 8);
            const int cy = my + 28 + (i / 3) * (ch + 8);
            const bool sel = (i == g.slot);
            const int size = g.sizes[i];
            char info[16];
            if (!size || size == 255) strcpy(info, size ? ui_tr("Other", "其他") : ui_tr("Empty", "空"));
            else if (g.matrix) snprintf(info, sizeof(info), "%dx%d", size / 8, size % 8);
            else snprintf(info, sizeof(info), "%d", size);
            snprintf(st->scratch, sizeof(st->scratch), "%c%d  %s", g.matrix ? 'M' : 'L', i + 1, info);
            disp->drawRoundRect(cx, cy, cw, ch, sel ? kColInk : kColBorder, sel ? kColFocusBg : kColAltRow);
            disp->drawTextCentered(cx + 4, cy + 12, cw - 8, 12, sel ? kColWhite : kColInk, -1, st->scratch);
        }
    } else if (st->popup == POPUP_MATRIX) {
        const GridEditor &m = st->grid;
        mx = 10; my = kContentY + 10; mw = kW - 20; mh = kContentH - 20;
        snprintf(st->scratch, sizeof(st->scratch), "M%d%s  %dx%d [%s]",
                 m.data.slot + 1, m.dirty ? "*" : "", m.data.rows, m.data.cols, matOpLabel(m.op));
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, ui_tr("F5: Save", "F5: 保存"));
        int cw = (mw - 16) / m.data.cols;
        if (cw > 66) cw = 66;
        constexpr int ch = 22;
        const int gx0 = mx + (mw - cw * m.data.cols) / 2;
        const int gy0 = my + 26;
        for (int r = 0; r < m.data.rows; ++r) {
            for (int c = 0; c < m.data.cols; ++c) {
                const int cx = gx0 + c * cw, cy = gy0 + r * (ch + 2);
                const bool sel = (r == m.r && c == m.c);
                disp->drawRect(cx, cy, cw - 2, ch, sel ? kColInk : kColBorder,
                               sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
                const char *val = m.data.cells[5 * r + c][0] ? m.data.cells[5 * r + c] : "0";
                disp->drawTextClipped(cx + 4, cy + 7, cw - 8, 8, sel ? kColWhite : kColText, -1, val);
            }
        }
        disp->drawHLine(mx + 6, mx + mw - 7, my + mh - 24, kColBorder);
        snprintf(st->scratch, sizeof(st->scratch), "R%d C%d = %s_", m.r + 1, m.c + 1, m.data.cells[5 * m.r + m.c]);
        disp->drawTextClipped(mx + 10, my + mh - 16, mw - 20, 8, kColInk, -1, st->scratch);
    } else if (st->popup == POPUP_LIST) {
        GridEditor &l = st->grid;
        mx = 18; my = kContentY + 10; mw = kW - 36; mh = kContentH - 20;
        const int vis = 7;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = l.scroll; view.last_popup_rows = vis;
        snprintf(st->scratch, sizeof(st->scratch), "L%d%s (%d) [%s]",
                 l.data.slot + 1, l.dirty ? "*" : "", l.data.rows, listOpLabel(l.op));
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, ui_tr("SH+F5: Eval", "SH+F5:求值"));
        for (int r = 0; r < vis; ++r) {
            const int idx = l.scroll + r;
            if (idx >= l.data.rows) break;
            const int ry = my + 24 + r * 20;
            const bool sel = (idx == l.r);
            disp->fillRect(mx + 6, ry, mw - 16, 19, sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            const char *val = l.data.cells[idx][0] ? l.data.cells[idx] : "_";
            snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx + 1, val);
            disp->drawTextClipped(mx + 12, ry + 5, mw - 28, 8, sel ? kColWhite : kColText, -1, st->scratch);
        }
        disp->drawScrollbar(mx + mw - 7, my + 24, vis * 20,
                            static_cast<uint32_t>(l.data.rows), vis, static_cast<uint32_t>(l.scroll));
    } else if (st->popup == POPUP_CHARS) {
        mx = 16; my = kContentY + 12; mw = kW - 32; mh = kContentH - 24;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        snprintf(st->scratch, sizeof(st->scratch), zh ? "特殊符号 (%s)" : "Special Chars (%s)",
                 flint::pal::keymap::labels().chars_combo);
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, ui_tr("OK:Insert", "确定:插入"));
        constexpr int cols = 6;
        const int cw = (mw - 16) / cols;
        constexpr int ch = 30;
        const int gx0 = mx + (mw - cw * cols) / 2;
        for (int i = 0; i < CHARS_COUNT; ++i) {
            const int r = i / cols, c = i % cols;
            const int cx = gx0 + c * cw, cy = my + 28 + r * (ch + 3);
            const bool sel = (i == st->popup_sel);
            disp->drawRoundRect(cx, cy, cw - 3, ch, sel ? kColInk : kColBorder,
                                sel ? kColFocusBg : ((r & 1) ? kColAltRow : kColWhite));
            disp->drawTextCentered(cx + 1, cy + 10, cw - 5, 8, sel ? kColWhite : kColText, -1, kCharsItems[i].label);
        }
        return;
    } else if (st->popup == POPUP_PLOT_SETUP) {
        mx = 18; my = kContentY + 14; mw = kW - 36; mh = kContentH - 28;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Plot Window Setup", "绘图窗口设置"), ui_tr("Expr ok", "支持表达式"));
        static const char *const kLabels[4] = {"Xmin:", "Xmax:", "Ymin:", "Ymax:"};
        for (int i = 0; i < 4; ++i) {
            const int ry = my + 28 + i * 28;
            const bool sel = (i == st->form_sel);
            disp->drawTextRaw(mx + 12, ry + 7, 8, kColText, -1, kLabels[i]);
            disp->drawRect(mx + 60, ry, mw - 72, 22, sel ? kColInk : kColBorder, sel ? kColSurface : kColWhite);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->drawTextClipped(mx + 66, ry + 7, mw - 84, 8, kColInk, -1, st->scratch);
        }
        disp->drawTextCentered(mx + 8, my + mh - 20, mw - 16, 8, kColMuted, -1, "F1:Std  F2:Trig  F3:1:1  F5:OK");
        return;
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        const bool area = (st->popup == POPUP_INTEGRAL);
        mx = 18; my = kContentY + 26; mw = kW - 36; mh = area ? 132 : 114;
        if (area) snprintf(st->scratch, sizeof(st->scratch), zh ? "定积分 f%d(x)" : "Integral of f%d(x)", st->plot_root_slot1 + 1);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("Table Setup", "数表设置"));
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, st->deg_mode ? "DEG" : "RAD");
        const char *lbl[2] = {
            area ? ui_tr("From:", "下限:") : ui_tr("Xstart:", "起点:"),
            area ? ui_tr("To:", "上限:")   : ui_tr("Xstep:", "步长:"),
        };
        for (int i = 0; i < 2; ++i) {
            const int ry = my + 30 + i * 32;
            const bool sel = (i == st->form_sel);
            disp->drawTextRaw(mx + 12, ry + 5, 12, kColText, -1, lbl[i]);
            disp->drawRect(mx + 72, ry, mw - 84, 24, sel ? kColInk : kColBorder, sel ? kColSurface : kColWhite);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->drawTextClipped(mx + 78, ry + 8, mw - 96, 8, kColInk, -1, st->scratch);
        }
        if (area) {
            const char *txt = st->follow_root ? ui_tr("Integrating...", "积分计算中...")
                            : st->form_buf[2][0] ? st->form_buf[2]
                            : ui_tr("ENTER for estimate", "按 ENTER 计算");
            disp->fillRect(mx + 8, my + mh - 26, mw - 16, 20, kColInk);
            disp->drawTextCentered(mx + 12, my + mh - 20, mw - 24, hasNonAscii(txt) ? 12 : 8, kColWhite, -1, txt);
        } else {
            disp->drawTextCentered(mx + 8, my + mh - 20, mw - 16, hasNonAscii(ui_tr("OK", "确定")) ? 12 : 8, kColMuted, -1,
                                   ui_tr("UP/DN: Field   ENTER/F5: Apply", "上下:切换   ENTER/F5:应用"));
        }
        return;
    } else if (st->popup == POPUP_JUMP_X) {
        mx = 34; my = kContentY + 46; mw = kW - 68; mh = 96;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Jump Trace to x =", "跳转追踪至 x ="));
        disp->drawRect(mx + 14, my + 32, mw - 28, 26, kColInk, kColSurface);
        snprintf(st->scratch, sizeof(st->scratch), "%s_", st->form_buf[0]);
        disp->drawTextClipped(mx + 20, my + 40, mw - 40, 8, kColInk, -1, st->scratch);
        disp->drawTextCentered(mx + 8, my + 68, mw - 16, 8, kColMuted, -1, "pi, e, /  [ENTER] Go");
        return;
    } else if (st->popup == POPUP_TMPL) {
        mx = 14; my = kContentY + 14; mw = kW - 28; mh = kContentH - 28;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("2D Templates", "2D 数学模板"),
                       calcNatTemplateName(static_cast<NatTemplateId>(st->popup_sel % NAT_TMPL_COUNT), zh));
        const int cw = (mw - 20) / 4;
        const int ch = 42;
        flint::gfx::Canvas cv = make_canvas(disp);
        for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
            const int c = i % 4, r = i / 4;
            const int cx = mx + 6 + c * (cw + 2), cy = my + 26 + r * (ch + 4);
            const bool sel = (i == st->popup_sel);
            disp->drawRoundRect(cx, cy, cw, ch, sel ? kColInk : kColBorder, sel ? kColFocusBg : kColAltRow);
            calcNatDrawTemplateIcon(&cv, static_cast<NatTemplateId>(i), cx, cy, cw, ch,
                                    sel ? flint::gfx::Color::Background : flint::gfx::Color::Ink);
        }
        return;
    } else if (st->popup == POPUP_MODES) {
        mx = 18; my = kContentY + 10; mw = kW - 36; mh = kContentH - 20;
        const int vis = 7;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_rows = vis;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Modes", "模式设置"), ui_tr("OK:Toggle", "确定:切换"));
        char contrast_row[40];
        if constexpr (flint::pal::caps().has_contrast) snprintf(contrast_row, sizeof(contrast_row), "%d", config_get_contrast());
        else strcpy(contrast_row, ui_tr("N/A", "无"));
        char digits_row[40];
        const uint8_t d = config_get_calc_digits();
        if (d) snprintf(digits_row, sizeof(digits_row), "%u", static_cast<unsigned>(d));
        else strcpy(digits_row, ui_tr("CAS (12)", "CAS (默认12)"));
        const char *labels[MODE_ROWS] = {
            ui_tr("Angle", "角度制"), ui_tr("Format", "输出格式"), ui_tr("2D Math Display", "2D 数学显示"),
            ui_tr("2D Natural Input", "2D 自然输入"), ui_tr("Brightness", "屏幕亮度"),
            ui_tr("Notation", "小数记法"), ui_tr("Sig digits", "有效位数"),
        };
        const char *values[MODE_ROWS] = {
            st->deg_mode ? "DEG" : "RAD",
            st->approx_mode ? "DEC" : "EXACT",
            st->pretty_mode ? "ON" : "OFF",
            st->natural_mode ? "ON" : "OFF",
            contrast_row,
            config_get_calc_scientific() ? "SCI" : "Auto",
            digits_row,
        };
        for (int i = 0; i < MODE_ROWS && i < vis; ++i) {
            const int ry = my + 24 + i * 21;
            const bool sel = (i == st->popup_sel);
            disp->fillRect(mx + 6, ry, mw - 12, 20, sel ? kColFocusBg : ((i & 1) ? kColAltRow : kColWhite));
            disp->drawTextRaw(mx + 12, ry + 4, 12, sel ? kColWhite : kColText, -1, labels[i]);
            disp->drawTextRight(mx + mw - 14, ry + 4, 12, sel ? kColPillBg : kColInk, -1, values[i]);
        }
        return;
    } else if (st->popup == POPUP_HELP) {
        mx = 10; my = kContentY + 10; mw = kW - 20; mh = kContentH - 20;
        snprintf(st->scratch, sizeof(st->scratch), zh ? "按键帮助 (%d/2)" : "Keymap Help (%d/2)", (st->help_page & 1) + 1);
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, zh ? "左右:翻页" : "L/R:Page");
        const auto &lines = flint::pal::keymap::calc_help(st->help_page, zh);
        for (int i = 0; i < 6; ++i) {
            disp->drawTextClipped(mx + 10, my + 28 + i * 23, mw - 20, 12, kColText, -1, lines[static_cast<size_t>(i)]);
        }
        return;
    }

    // Modal confirmation / busy banner for Matrix/List operations.
    if (gridPopup(st->popup) && (st->grid.confirm || st->grid.pending)) {
        const GridEditor &ed = st->grid;
        char name[3];
        ed.data.name(name);
        if (ed.confirm == GRID_PROMPT_OMIT) {
            snprintf(st->scratch, sizeof(st->scratch), zh ? "%s[%d] 为空，跳过?" : "%s[%d] blank. Omit gaps?", name, ed.r + 1);
        } else if (ed.confirm) {
            snprintf(st->scratch, sizeof(st->scratch), ed.editing ? ui_tr("Discard %s edits?", "放弃 %s 修改?")
                                                                  : ui_tr("Clear %s?", "清空 %s?"), name);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), ui_tr("Working on %s...", "正在处理 %s..."), name);
        }
        disp->drawModalCard(name, st->scratch);
        if (ed.confirm == GRID_PROMPT_OMIT) st->grid.omit_shown = true;
    }
}

bool handlePopupTouch(PrimeCalcView &view, int tx, int ty) {
    CalcState *st = &view.st;
    const int mx = view.last_popup_x;
    const int my = view.last_popup_y;
    const int mw = view.last_popup_w;
    const int mh = view.last_popup_h;
    if (tx < mx || tx >= mx + mw || ty < my || ty >= my + mh) return false;

    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;

    if (st->popup == POPUP_VIEWS) {
        const int cw = (mw - 24) / 2;
        const int ch = 38;
        for (int i = 0; i < 6; ++i) {
            const int cx = mx + 8 + (i % 2) * (cw + 8);
            const int cy = my + 28 + (i / 2) * (ch + 8);
            if (tx >= cx && tx < cx + cw && ty >= cy && ty < cy + ch) {
                st->popup_sel = i;
                st->dispatch(CalcEvent::simple(CalcEventKind::Confirm));
                return true;
            }
        }
    } else if (st->popup == POPUP_CHARS) {
        constexpr int cols = 6;
        const int cw = (mw - 16) / cols;
        constexpr int ch = 30;
        const int gx0 = mx + (mw - cw * cols) / 2;
        const int c = (tx - gx0) / cw;
        const int r = (ty - (my + 28)) / (ch + 3);
        const int idx = r * cols + c;
        if (c >= 0 && c < cols && r >= 0 && idx >= 0 && idx < CHARS_COUNT) {
            st->popup_sel = idx;
            st->dispatch(CalcEvent::simple(CalcEventKind::Confirm));
            return true;
        }
    } else if (st->popup == POPUP_MENU || st->popup == POPUP_PLOT_CALC ||
               st->popup == POPUP_MODES || st->popup == POPUP_VARS ||
               st->popup == POPUP_CATALOG || st->popup == POPUP_EE) {
        const int step = (st->popup == POPUP_CATALOG) ? 19 : (st->popup == POPUP_EE ? 18 : 21);
        const int row = (ty - (my + 23)) / step;
        if (row >= 0 && row < view.last_popup_rows) {
            st->popup_sel = view.last_popup_scroll + row;
            st->dispatch(CalcEvent::simple(CalcEventKind::Confirm));
            return true;
        }
    }
    return false;
}

}  // namespace flint::prime::calc_ui
