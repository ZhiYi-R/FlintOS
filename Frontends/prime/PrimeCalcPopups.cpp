/**
 * @file Frontends/prime/PrimeCalcPopups.cpp
 * @brief Paper & Ink popup suite (all CalcPopup views + List Stats) with unified geometry & touch handling.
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

static const char *const kMenuTitlesEn[MENU_ITEM_COUNT] = {
    "CAS Catalog",
    "EE Formulas",
    "Variables",
    "Matrix Editor",
    "List Editor",
    "Plot f1..f4",
    "2D Math View",
    "Modes",
    "Clear History",
    "Restart CAS"
};

static const char *const kMenuTitlesZh[MENU_ITEM_COUNT] = {
    "CAS 函数目录",
    "电子工程公式",
    "用户变量",
    "矩阵编辑器",
    "列表编辑器",
    "2D 函数绘图",
    "2D 自然排版查看",
    "模式设置",
    "清空历史记录",
    "重启 CAS 引擎"
};

static const char *const kPlotCalcEn[PLOT_CALC_COUNT] = {
    "Root (f = 0)",
    "Minimum",
    "Maximum",
    "Intersect",
    "Slope dy/dx (live)",
    "Jump x (0 = origin)",
    "Window Setup",
    "Value Table (NUM)",
    "Signed Integral",
    "Bode / RLocus / Nyquist"
};

static const char *const kPlotCalcZh[PLOT_CALC_COUNT] = {
    "求零点 (f = 0)",
    "局部极小值",
    "局部极大值",
    "曲线交点",
    "斜率 dy/dx (实时)",
    "跳转 x (0=原点)",
    "绘图窗口设置",
    "数值表 (NUM)",
    "数值定积分",
    "波特 / 根轨迹 / 奈氏图"
};

// 6x10 / 7x10 MSB-first math & Greek glyph bitmaps matching CalcPretty.cpp.
static const uint8_t kGlyphInf[10]    = { 0x00, 0x00, 0x00, 0x6C, 0x92, 0x92, 0x92, 0x6C, 0x00, 0x00 };
static const uint8_t kGlyphTheta[10]  = { 0x00, 0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x70, 0x00, 0x00 };
static const uint8_t kGlyphAlpha[10]  = { 0x00, 0x00, 0x64, 0x98, 0x88, 0x88, 0x98, 0x64, 0x00, 0x00 };
static const uint8_t kGlyphBeta[10]   = { 0x00, 0x70, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80 };
static const uint8_t kGlyphGamma[10]  = { 0x00, 0x00, 0x88, 0x88, 0x50, 0x50, 0x20, 0x20, 0x20, 0x00 };
static const uint8_t kGlyphDelta[10]  = { 0x00, 0x30, 0x40, 0x30, 0x48, 0x88, 0x88, 0x70, 0x00, 0x00 };
static const uint8_t kGlyphCapDelta[10]= { 0x00, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0xF8, 0x00, 0x00 };
static const uint8_t kGlyphLambda[10] = { 0x00, 0x40, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0x00, 0x00 };
static const uint8_t kGlyphMu[10]     = { 0x00, 0x00, 0x88, 0x88, 0x88, 0x88, 0xD8, 0xA4, 0x80, 0x80 };
static const uint8_t kGlyphSigma[10]  = { 0x00, 0x00, 0x7C, 0x88, 0x88, 0x88, 0x88, 0x70, 0x00, 0x00 };
static const uint8_t kGlyphOmega[10]  = { 0x00, 0x00, 0x88, 0x88, 0xA8, 0xA8, 0xA8, 0x50, 0x00, 0x00 };
static const uint8_t kGlyphLe[10]     = { 0x00, 0x10, 0x20, 0x40, 0x20, 0x10, 0x00, 0x78, 0x00, 0x00 };
static const uint8_t kGlyphGe[10]     = { 0x00, 0x40, 0x20, 0x10, 0x20, 0x40, 0x00, 0x78, 0x00, 0x00 };
static const uint8_t kGlyphNe[10]     = { 0x00, 0x08, 0x10, 0xF8, 0x20, 0xF8, 0x40, 0x80, 0x00, 0x00 };
static const uint8_t kGlyphPm[10]     = { 0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00, 0xF8, 0x00, 0x00 };
static const uint8_t kGlyphArrow[10]  = { 0x00, 0x00, 0x10, 0x08, 0xFC, 0x08, 0x10, 0x00, 0x00, 0x00 };
static const uint8_t kGlyphAngle[10]  = { 0x00, 0x00, 0x08, 0x10, 0x20, 0x40, 0x80, 0xFC, 0x00, 0x00 };

struct MathGlyphEntry {
    const char *label;
    const uint8_t *bits;
    uint8_t w;
};

static const MathGlyphEntry kCharGlyphs[] = {
    { "->", kGlyphArrow,    6 },
    { "!=", kGlyphNe,       6 },
    { "<=", kGlyphLe,       6 },
    { ">=", kGlyphGe,       6 },
    { "oo", kGlyphInf,      7 },
    { "|_", kGlyphAngle,    6 },
    { "+-", kGlyphPm,       6 },
    { "th", kGlyphTheta,    6 },
    { "al", kGlyphAlpha,    6 },
    { "be", kGlyphBeta,     6 },
    { "ga", kGlyphGamma,    6 },
    { "de", kGlyphDelta,    6 },
    { "De", kGlyphCapDelta, 6 },
    { "la", kGlyphLambda,   6 },
    { "mu", kGlyphMu,       6 },
    { "si", kGlyphSigma,    6 },
    { "om", kGlyphOmega,    6 },
};

const MathGlyphEntry *findCharGlyph(const char *label) noexcept {
    if (!label) return nullptr;
    for (const auto &g : kCharGlyphs) {
        if (strcmp(g.label, label) == 0) return &g;
    }
    return nullptr;
}

void getMenuItemInfo(int idx, bool zh, const char *&title, const char *&shortcut) noexcept {
    if (idx < 0 || idx >= MENU_ITEM_COUNT) {
        title = "";
        shortcut = nullptr;
        return;
    }
    title = zh ? kMenuTitlesZh[idx] : kMenuTitlesEn[idx];
    const auto &lbl = flint::pal::keymap::labels();
    switch (idx) {
    case 1: shortcut = lbl.ee_combo; break;
    case 2: shortcut = lbl.vars; break;
    case 3: shortcut = lbl.matrix_combo; break;
    case 4: shortcut = lbl.list_combo; break;
    case 5: shortcut = lbl.symb; break;
    case 7: shortcut = lbl.modes_combo; break;
    default: shortcut = nullptr; break;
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

// Shared layout geometry helpers so rendering and hit-testing always match.
struct GridGeom {
    int mx, my, mw, mh;
    int gx0, gy0, cw, ch, gap_x, gap_y;
};

GridGeom viewsGeom() noexcept {
    const int mx = 20, my = kContentY + 12, mw = kW - 40, mh = 166;
    const int cw = (mw - 28) / 2;
    return { mx, my, mw, mh, mx + 10, my + 31, cw, 38, 8, 8 };
}

GridGeom tplGridGeom(int count) noexcept {
    const int mx = 12, my = kContentY + 6, mw = kW - 24, mh = 178;
    const int cw = (mw - 24) / 2;
    const int rows = (count + 1) / 2;
    const int gap_y = 4;
    int ch = (rows > 0) ? ((mh - 36 - (rows - 1) * gap_y) / rows) : 26;
    if (ch > 26) ch = 26;
    return { mx, my, mw, mh, mx + 8, my + 30, cw, ch, 8, gap_y };
}

GridGeom slotGeom() noexcept {
    const int mx = 12, my = kContentY + 12, mw = kW - 24, mh = 166;
    const int cw = (mw - 32) / 3;
    return { mx, my, mw, mh, mx + 8, my + 31, cw, 38, 8, 8 };
}

GridGeom charsGeom() noexcept {
    const int mx = 12, my = kContentY + 6, mw = kW - 24, mh = 178;
    constexpr int cols = 6;
    const int gap_x = 4, gap_y = 4;
    const int cw = (mw - 16 - (cols - 1) * gap_x) / cols;
    const int gx0 = mx + (mw - (cols * cw + (cols - 1) * gap_x)) / 2;
    return { mx, my, mw, mh, gx0, my + 30, cw, 33, gap_x, gap_y };
}

GridGeom tmplGeom(int count) noexcept {
    const int mx = 12, my = kContentY + 6, mw = kW - 24, mh = 178;
    constexpr int cols = 4;
    const int rows = (count + cols - 1) / cols;
    const int gap_x = 6, gap_y = 4;
    const int cw = (mw - 16 - (cols - 1) * gap_x) / cols;
    int ch = (rows > 0) ? ((mh - 36 - (rows - 1) * gap_y) / rows) : 42;
    if (ch > 42) ch = 42;
    return { mx, my, mw, mh, mx + 8, my + 31, cw, ch, gap_x, gap_y };
}

GridGeom matrixGeom(int rows, int cols) noexcept {
    const int mx = 10, my = kContentY + 6, mw = kW - 20, mh = 178;
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    int cw = (mw - 16) / cols;
    if (cw > 66) cw = 66;
    const int ch = 22;
    const int gx0 = mx + (mw - cw * cols) / 2;
    const int gy0 = my + 30;
    return { mx, my, mw, mh, gx0, gy0, cw - 2, ch, 2, 2 };
}

void drawListRowBg(PrimeDisplay *disp, int x, int y, int w, int h,
                   bool sel, bool pressed, bool alt) {
    if (pressed) {
        disp->fillRect(x, y, w, h, kColPressed);
    } else if (sel) {
        disp->fillRect(x, y, w, h, kColAccentSoft);
        disp->fillRect(x, y, 3, h, kColAccent);
    } else {
        disp->fillRect(x, y, w, h, alt ? kColAltRow : kColWhite);
    }
    disp->drawHLine(x, x + w - 1, y + h - 1, kColBorder);
}

void drawInputBox(PrimeDisplay *disp, int x, int y, int w, int h,
                  const char *text, bool focused) {
    if (focused) {
        disp->drawRoundRectThick(x, y, w, h, 3, kColAccent, kColWhite);
    } else {
        disp->drawRoundRectR(x, y, w, h, 3, kColBorderStrong, kColWhite);
    }
    const char *src = text ? text : "";
    const int max_px = w - 14;
    const int ty = y + (h - 12) / 2;
    const char *show = src;
    const int tw = disp->measureTextPx(show, 12);
    if (tw > max_px) {
        // Tail-scroll so the active caret end stays visible.
        while (*show && disp->measureTextPx(show, 12) > max_px - (focused ? 4 : 0)) {
            ++show;
        }
    }
    disp->drawTextRaw(x + 6, ty, 12, kColInk, -1, show);
    if (focused) {
        const int cx = x + 6 + disp->measureTextPx(show, 12) + 1;
        if (cx < x + w - 4) {
            disp->drawVLine(cx, y + 4, y + h - 5, kColAccent);
            disp->drawVLine(cx + 1, y + 4, y + h - 5, kColAccent);
        }
    }
}

void drawStatsView(PrimeDisplay *disp, const CalcStats &s, StatsPage page, unsigned point, int slot,
                   int mx, int my, int mw, int mh, bool close_pressed) {
    const bool pair = (page == STAT_FIT || page == STAT_GRAPH);
    const bool flatX = (s.x.low == s.x.high);
    const bool flatY = (s.y.low == s.y.high);
    const bool box = (page == STAT_BOX_X || page == STAT_BOX_Y);
    const bool second = (page == STAT_Y || page == STAT_BOX_Y);
    const bool zh = isZh();

    char title[64];
    const char *t_graph = zh ? "散点 < >" : "Scatter < >";
    const char *t_fit   = "Y = aX + b";
    const char *t_box   = zh ? "箱线图" : "Box Plot";
    const char *t_stat  = zh ? "统计摘要" : "Stats";
    if (pair) snprintf(title, sizeof(title), "%s  X:L%d Y:L%d n=%d", page == STAT_GRAPH ? t_graph : t_fit, slot, s.ySlot, s.n);
    else snprintf(title, sizeof(title), "%s  %c:L%d  n=%d", box ? t_box : t_stat, second ? 'Y' : 'X', second ? s.ySlot : slot, s.n);
    drawPopupFrame(disp, mx, my, mw, mh, title, nullptr, true, false, close_pressed);

    if (box) {
        calc_stats::Box bx;
        if (!calc_stats::box(s, second, bx)) return;
        const auto &c = second ? s.y : s.x;
        const int x0 = mx + 20, x1 = mx + mw - 20;
        const int by = my + 56;
        auto px = [&](unsigned t) { return x0 + static_cast<int>((t * static_cast<unsigned>(x1 - x0) + 127U) / 255U); };
        const int l = px(bx.mark[0]), mid = px(bx.mark[1]), r = px(bx.mark[2]);
        if (c.low != c.high) {
            disp->drawHLine(x0, x1, by, kColInk);
            disp->drawVLine(x0, by - 5, by + 5, kColInk);
            disp->drawVLine(x1, by - 5, by + 5, kColInk);
        }
        if (r > l) disp->drawRoundRectR(l, by - 8, r - l + 1, 17, 2, kColInk, kColAccentSoft);
        disp->drawVLine(mid, by - 9, by + 9, kColAccent);
        disp->drawVLine(mid + 1, by - 9, by + 9, kColAccent);
        char a[32], b[32];
        fmtStatNum(a, c.low); fmtStatNum(b, c.high);
        disp->drawTextRaw(x0, by + 13, 8, kColMuted, -1, a);
        disp->drawTextRight(x1, by + 13, 8, kColMuted, -1, b);
        for (int i = 0; i < 3; ++i) {
            const int ry = my + 90 + i * 24;
            drawListRowBg(disp, mx + 6, ry, mw - 12, 23, false, false, (i & 1) != 0);
            disp->drawTextRaw(mx + 14, ry + 5, 12, kColText, -1,
                              i == 0 ? "Q1" : (i == 1 ? ui_tr("Median", "中位数") : "Q3"));
            fmtStatNum(a, bx.value[i]);
            if (i == 1 && bx.belowRange) strcpy(a, ui_tr("below", "低于范围"));
            disp->drawTextRight(mx + mw - 14, ry + 5, 12, kColInk, -1, a);
        }
        return;
    }

    if (page == STAT_GRAPH) {
        const int gx0 = mx + 12, gy0 = my + 30, gw = mw - 24, gh = mh - 54;
        disp->drawRoundRectR(gx0, gy0, gw, gh, 4, kColBorder, kColPaper);
        auto sx = [&](unsigned t) { return gx0 + 6 + static_cast<int>((t * static_cast<unsigned>(gw - 12) + 127U) / 255U); };
        auto sy = [&](unsigned t) { return gy0 + gh - 6 - static_cast<int>((t * static_cast<unsigned>(gh - 12) + 127U) / 255U); };
        if (!flatX) disp->drawLineThick(sx(s.line[0]), sy(s.line[1]), sx(s.line[2]), sy(s.line[3]), kColCurve[1]);
        for (int i = 0; i < s.n; ++i) {
            disp->drawRoundRectR(sx(s.point[i][0]) - 2, sy(s.point[i][1]) - 2, 5, 5, 1, -1, kColCurve[0]);
        }
        if (point < static_cast<unsigned>(s.n)) {
            const int px = sx(s.point[point][0]), py = sy(s.point[point][1]);
            disp->drawRoundRectR(px - 4, py - 4, 9, 9, 2, kColInk, -1);
            char xa[32], ya[32], rbuf[72];
            fmtStatNum(xa, s.pair[point][0]);
            fmtStatNum(ya, s.pair[point][1]);
            snprintf(rbuf, sizeof(rbuf), "#%u  X=%s  Y=%s", point + 1U, xa, ya);
            disp->drawTextCentered(mx + 6, my + mh - 18, mw - 12, 8, kColInk, -1, rbuf);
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
        const int ry = my + 30 + i * 24;
        drawListRowBg(disp, mx + 6, ry, mw - 12, 24, false, false, (i & 1) != 0);
        disp->drawTextRaw(mx + 14, ry + 6, 12, kColText, -1, pair ? (zh ? fit_zh[i] : fit_en[i]) : (zh ? one_zh[i] : one_en[i]));
        char buf[32];
        fmtStatNum(buf, vals[i]);
        disp->drawTextRight(mx + mw - 14, ry + 6, 12, kColInk, -1, buf);
    }
    const char *hint = pair && flatX ? ui_tr("Constant X: no unique fit", "X 为常数: 无法唯一拟合")
                     : pair && flatY ? ui_tr("Constant Y: r is undefined", "Y 为常数: r 无定义")
                                     : ui_tr("Tap bar: View / NextY / Back", "点击底部栏: 视图 / 换Y / 返回");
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

bool hasHeaderClose(const CalcState *st) noexcept {
    if (!st) return false;
    if (st->popup == POPUP_CONFIRM) return false;
    if (gridPopup(st->popup) && (st->grid.confirm != GRID_PROMPT_NONE || st->grid.pending)) return false;
    return true;
}

}  // namespace

void drawPopupFrame(PrimeDisplay *disp, int mx, int my, int mw, int mh,
                    const char *title, const char *right_hint,
                    bool has_close, bool danger, bool close_pressed) {
    disp->resetClip();
    disp->dimRect(0, kContentY, kW, kContentH, kColInk, 5);
    disp->drawRoundRectR(mx, my, mw, mh, 4, kColBorderStrong, kColWhite);
    disp->fillRect(mx + 3, my + 1, mw - 6, 2, danger ? kColDanger : kColAccent);
    disp->drawHLine(mx + 1, mx + mw - 2, my + kPopupHeaderH, kColBorder);

    int right_edge = mx + mw - 8;
    if (has_close) {
        const int bx = mx + mw - 24;
        const int by = my + 2;
        if (close_pressed) {
            disp->drawRoundRectR(bx, by, 22, 21, 3, -1, kColPressed);
        }
        disp->drawIcon16(bx + 3, by + 3, IconId::CloseX, close_pressed ? kColInk : kColMuted);
        right_edge = bx - 4;
    }

    if (right_hint && right_hint[0]) {
        const uint8_t rf = hasNonAscii(right_hint) ? 12 : 8;
        const int rw = disp->measureTextPx(right_hint, rf);
        const int hx = right_edge - rw;
        if (hx > mx + 50) {
            disp->drawTextRaw(hx, my + (rf == 12 ? 6 : 9), rf, kColMuted, -1, right_hint);
            right_edge = hx - 8;
        }
    }

    const int max_tw = right_edge - (mx + 10);
    if (title && max_tw > 12) {
        disp->drawTextClippedBold(mx + 10, my + 7, max_tw, 12, kColInk, title);
    }
}

void drawPopupOverlay(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    if (st->popup == POPUP_NONE) return;
    const bool zh = isZh();
    const bool close_p = (view.popup_pressed_id == kPopupCloseId);

    int mx = 16, my = kContentY + 6, mw = kW - 32, mh = kContentH - 12;
    view.last_popup_x = mx;
    view.last_popup_y = my;
    view.last_popup_w = mw;
    view.last_popup_h = mh;
    view.last_popup_scroll = 0;
    view.last_popup_rows = 0;
    view.last_popup_list_y0 = my + 27;
    view.last_popup_row_step = 24;

    if (st->popup == POPUP_CONFIRM) {
        const ConfirmDialogLayout dlg = ConfirmDialogLayout::make();
        view.last_popup_x = dlg.x; view.last_popup_y = dlg.y;
        view.last_popup_w = dlg.w; view.last_popup_h = dlg.h;
        const bool is_hist = (st->popup_sel == 8);
        const int pbtn = (view.popup_pressed_id == 1 || view.popup_pressed_id == 2)
                             ? view.popup_pressed_id : 0;
        disp->drawConfirmDialog(
            ui_tr("Confirm", "确认操作"),
            is_hist ? ui_tr("Clear all history?", "清空全部历史记录?")
                    : ui_tr("Erase all vars incl. M1-L9?", "清除全部变量(含 M1-L9)?"),
            ui_tr("This action cannot be undone.", "此操作无法撤销。"),
            ui_tr("Cancel", "取消"),
            is_hist ? ui_tr("Clear", "清空") : ui_tr("Erase", "清除"),
            true, pbtn);
        return;
    }

    if (st->popup == POPUP_VIEWS) {
        const GridGeom g = viewsGeom();
        view.last_popup_x = g.mx; view.last_popup_y = g.my;
        view.last_popup_w = g.mw; view.last_popup_h = g.mh;
        drawPopupFrame(disp, g.mx, g.my, g.mw, g.mh, ui_tr("Views", "切换视图"),
                       ui_tr("1-6", "1-6"), true, false, close_p);
        static const char *const views_en[6] = {"Calc", "SYMB", "Plot", "NUM", "Matrix", "List"};
        static const char *const views_zh[6] = {"计算", "函数", "绘图", "数表", "矩阵", "列表"};
        const char *const *views = zh ? views_zh : views_en;
        for (int i = 0; i < 6; ++i) {
            const int cx = g.gx0 + (i % 2) * (g.cw + g.gap_x);
            const int cy = g.gy0 + (i / 2) * (g.ch + g.gap_y);
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            const uint16_t bg = prs ? kColPressed : (sel ? kColAccentSoft : kColWhite);
            const uint16_t bc = sel ? kColAccent : kColBorder;
            disp->drawRoundRectR(cx, cy, g.cw, g.ch, 4, bc, bg);
            char idx_s[4];
            snprintf(idx_s, sizeof(idx_s), "%d", i + 1);
            disp->drawKeycap(cx + 8, cy + 12, idx_s);
            if (sel) {
                disp->drawTextBold(cx + 28, cy + 13, 12, kColAccentDark, views[i]);
            } else {
                disp->drawTextRaw(cx + 28, cy + 13, 12, kColInk, -1, views[i]);
            }
        }
        return;
    }

    if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const CalcTemplateItem *items = (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
        const int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const char *title = (st->popup == POPUP_CAS) ? ui_tr("CAS Templates", "CAS 常用模板")
                                                     : ui_tr("Math Functions", "常用数学函数");
        const GridGeom g = tplGridGeom(count);
        view.last_popup_x = g.mx; view.last_popup_y = g.my;
        view.last_popup_w = g.mw; view.last_popup_h = g.mh;
        drawPopupFrame(disp, g.mx, g.my, g.mw, g.mh, title, "1-0", true, false, close_p);
        for (int i = 0; i < count; ++i) {
            const int r = i / 2, c = i % 2;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            disp->drawRoundRectR(cx, cy, g.cw, g.ch, 4,
                                 sel ? kColAccent : kColBorder,
                                 prs ? kColPressed : (sel ? kColAccentSoft : kColWhite));
            char num[4];
            snprintf(num, sizeof(num), "%c", (i < 9) ? static_cast<char>('1' + i) : '0');
            disp->drawTextRaw(cx + 8, cy + (g.ch - 12) / 2, 12, sel ? kColAccent : kColMuted, -1, num);
            disp->drawTextClipped(cx + 22, cy + (g.ch - 12) / 2, g.cw - 28, 12,
                                  sel ? kColAccentDark : kColInk, -1, items[i].label);
        }
        return;
    }

    if (st->popup == POPUP_MENU) {
        mx = 24; my = kContentY + 6; mw = kW - 48; mh = kContentH - 12;
        constexpr int vis = 6;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        const int scroll = menuFirst(st->popup_sel);
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Menu", "主菜单"), "1-0", true, false, close_p);
        for (int r = 0; r < vis; ++r) {
            const int i = scroll + r;
            if (i >= MENU_ITEM_COUNT) break;
            const int ry = list_y0 + r * row_step;
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);

            char idx_s[4];
            snprintf(idx_s, sizeof(idx_s), "%d", (i < 9) ? (i + 1) : 0);
            disp->drawTextRaw(mx + 12, ry + 6, 12, sel ? kColAccent : kColMuted, -1, idx_s);

            const char *title = nullptr;
            const char *shortcut = nullptr;
            getMenuItemInfo(i, zh, title, shortcut);
            int right_edge = mx + mw - 16;
            if (shortcut && shortcut[0]) {
                const int kw = disp->measureKeycapPx(shortcut);
                disp->drawKeycap(right_edge - kw, ry + 5, shortcut);
                right_edge -= kw + 8;
            }
            const int max_lw = right_edge - (mx + 26);
            if (sel) disp->drawTextClippedBold(mx + 26, ry + 6, max_lw, 12, kColInk, title);
            else disp->drawTextClipped(mx + 26, ry + 6, max_lw, 12, kColText, -1, title);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step, MENU_ITEM_COUNT, vis,
                            static_cast<uint32_t>(scroll));
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        mx = 8; my = kContentY + 6; mw = kW - 16; mh = kContentH - 12;
        constexpr int vis = 5;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->cat_scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        char hdr[64], cnt[12];
        if (st->cat_query[0]) snprintf(hdr, sizeof(hdr), "CAS [%s] %s_", calcCatalogCatName(st->cat_id, zh), st->cat_query);
        else snprintf(hdr, sizeof(hdr), "CAS [%s]", calcCatalogCatName(st->cat_id, zh));
        snprintf(cnt, sizeof(cnt), "%d", st->cat_match_count);
        drawPopupFrame(disp, mx, my, mw, mh, hdr, cnt, true, false, close_p);
        if (st->cat_match_count <= 0) {
            disp->drawTextCentered(mx + 8, my + 82, mw - 16, 12, kColMuted, -1,
                                   ui_tr("No matching commands", "无匹配命令"));
            return;
        }
        for (int r = 0; r < vis; ++r) {
            const int idx = st->cat_scroll + r;
            if (idx >= st->cat_match_count) break;
            const CalcCatalogEntry *e = calcCatalogGet(static_cast<int>(st->cat_matches[idx]));
            if (!e) continue;
            const int ry = list_y0 + r * row_step;
            const bool sel = (idx == st->popup_sel);
            const bool prs = (view.popup_pressed_id == idx);
            drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);
            disp->drawTextClipped(mx + 10, ry + 6, 134, 12, sel ? kColAccentDark : kColInk, -1, e->tmpl);
            const char *eh = (zh && e->hint_zh) ? e->hint_zh : e->hint;
            disp->drawTextClipped(mx + 148, ry + 6, mw - 166, hasNonAscii(eh) ? 12 : 8,
                                  kColMuted, -1, eh);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step,
                            static_cast<uint32_t>(st->cat_match_count), vis,
                            static_cast<uint32_t>(st->cat_scroll));
        const int dy = my + 149;
        disp->fillRect(mx + 4, dy, mw - 8, mh - 153, kColPaper);
        disp->drawHLine(mx + 4, mx + mw - 5, dy, kColBorder);
        const CalcCatalogEntry *cur = calcCatalogGet(static_cast<int>(st->cat_matches[st->popup_sel]));
        if (cur) {
            const char *ch = (zh && cur->hint_zh) ? cur->hint_zh : cur->hint;
            disp->drawTextClipped(mx + 10, dy + 6, mw - 20, hasNonAscii(ch) ? 12 : 8, kColText, -1, ch);
        }
        return;
    }

    if (st->popup == POPUP_EE) {
        mx = 8; my = kContentY + 6; mw = kW - 16; mh = kContentH - 12;
        constexpr int vis = 4;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->ee.scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        char hdr[64], cnt[12];
        if (st->ee.query[0]) snprintf(hdr, sizeof(hdr), "EE [%s] %s_", calcEeCatName(st->ee.cat_id, zh), st->ee.query);
        else snprintf(hdr, sizeof(hdr), "EE [%s]", calcEeCatName(st->ee.cat_id, zh));
        snprintf(cnt, sizeof(cnt), "%d", st->ee.match_count);
        drawPopupFrame(disp, mx, my, mw, mh, hdr, cnt, true, false, close_p);
        if (st->ee.match_count <= 0) {
            disp->drawTextCentered(mx + 8, my + 82, mw - 16, 12, kColMuted, -1,
                                   calcEeUiStr(EE_STR_NO_MATCH, zh));
            return;
        }
        for (int r = 0; r < vis; ++r) {
            const int idx = st->ee.scroll + r;
            if (idx >= st->ee.match_count) break;
            const EeFormulaEntry *e = calcEeGet(static_cast<int>(st->ee.matches[idx]));
            if (!e) continue;
            const int ry = list_y0 + r * row_step;
            const bool sel = (idx == st->popup_sel);
            const bool prs = (view.popup_pressed_id == idx);
            drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);
            const char *title = (zh && e->name_zh) ? e->name_zh : e->name_en;
            const char *badge = (e->kind == EE_KIND_CONST) ? "CONST"
                              : (e->kind == EE_KIND_TMPL) ? "CAS"
                              : e->plot_f1 ? "EQ+P" : "EQ";
            const int bw = disp->measureTextPx(badge, 8) + 10;
            disp->drawPill(mx + mw - 14 - bw, ry + 5, bw, 14,
                           sel ? kColAccent : kColPillBg, -1,
                           sel ? kColWhite : kColMuted, 8, badge, false);
            disp->drawTextClipped(mx + 10, ry + 6, mw - 30 - bw, 12,
                                  sel ? kColInk : kColText, -1, title);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step,
                            static_cast<uint32_t>(st->ee.match_count), vis,
                            static_cast<uint32_t>(st->ee.scroll));
        const int py = my + 126;
        const int ph = 46;
        disp->drawRoundRectR(mx + 6, py, mw - 12, ph, 4, kColBorder, kColPaper);
        const EeFormulaEntry *cur = calcEeGet(static_cast<int>(st->ee.matches[st->popup_sel]));
        if (cur && cur->pretty) {
            flint::gfx::Canvas cv = make_canvas(disp);
            calcPrettyRenderEx(&cv, cur->pretty, mx + 10, py + 3, mw - 20, ph - 6,
                               0, 0, PRETTY_ALIGN_CENTER, true, flint::gfx::Color::Ink, nullptr);
        }
        return;
    }

    if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
        mx = 8; my = kContentY + 6; mw = kW - 16; mh = kContentH - 12;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        const char *title = e ? ((zh && e->name_zh) ? e->name_zh : e->name_en) : "EE Solver";
        drawPopupFrame(disp, mx, my, mw, mh, title,
                       (e && e->kind == EE_KIND_EQ) ? calcEeUiStr(EE_STR_ONE_BLANK, zh) : "CAS",
                       true, false, close_p);
        if (!e) return;
        disp->drawTextClipped(mx + 10, my + 27, mw - 20, 8, kColMuted, -1, e->pretty);
        constexpr int vis_rows = 4;
        if (st->ee.field_sel < st->ee.field_scroll) st->ee.field_scroll = st->ee.field_sel;
        if (st->ee.field_sel >= st->ee.field_scroll + vis_rows) {
            st->ee.field_scroll = static_cast<uint8_t>(st->ee.field_sel - vis_rows + 1);
        }
        view.last_popup_scroll = st->ee.field_scroll;
        view.last_popup_rows = vis_rows;
        view.last_popup_list_y0 = my + 40;
        view.last_popup_row_step = 26;
        for (int r = 0; r < vis_rows; ++r) {
            const int i = st->ee.field_scroll + r;
            if (i >= e->param_count) break;
            const int ry = my + 40 + r * 26;
            const bool sel = (i == st->ee.field_sel);
            disp->drawTextClipped(mx + 10, ry + 6, 42, 12, sel ? kColAccentDark : kColText, -1, e->params[i].sym);
            drawInputBox(disp, mx + 54, ry + 1, mw - 110, 22, st->ee.fields[i], sel);
            if (e->params[i].unit && e->params[i].unit[0]) {
                disp->drawTextClipped(mx + mw - 50, ry + 6, 42, 12, kColMuted, -1, e->params[i].unit);
            }
        }
        const char *res = st->ee.solve_pending ? calcEeUiStr(EE_STR_SOLVING, zh)
                        : st->ee.result_banner[0] ? st->ee.result_banner
                        : ui_tr("Leave one blank, Enter to solve", "留空一项后按 Enter 求解");
        const bool has_res = (st->ee.result_banner[0] != '\0');
        disp->drawRoundRectR(mx + 8, my + mh - 28, mw - 16, 22, 4,
                             has_res ? kColAccent : kColBorder,
                             has_res ? kColAccentSoft : kColPaper);
        disp->drawTextCentered(mx + 12, my + mh - 23, mw - 24, 12,
                               has_res ? kColAccentDark : kColInk, -1, res);
        return;
    }

    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot) {
        const SysPlotSession *sp = st->sys_plot;
        mx = 8; my = kContentY + 6; mw = kW - 16; mh = kContentH - 12;
        const int n_pr = calcSysPresetCount();
        constexpr int vis = 5;
        constexpr int row_step = 22;
        const int list_y0 = my + 60;
        int sc = 0;
        if (sp->preset_sel >= vis) sc = sp->preset_sel - vis + 1;
        if (sc > n_pr - vis && n_pr > vis) sc = n_pr - vis;
        if (sc < 0) sc = 0;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = sc; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("G(s) Transfer Function", "G(s) 传递函数"),
                       sp->editing_tf ? ui_tr("Dn: Presets", "下键: 预设") : ui_tr("Up: Edit", "上键: 编辑"),
                       true, false, close_p);
        disp->drawTextRaw(mx + 10, my + 34, 12, kColInk, -1, "G=");
        drawInputBox(disp, mx + 28, my + 28, mw - 38, 24, sp->edit_buf, sp->editing_tf);
        disp->drawHLine(mx + 8, mx + mw - 9, my + 56, kColBorder);

        for (int r = 0; r < vis; ++r) {
            const int idx = sc + r;
            if (idx >= n_pr) break;
            const SysTfPreset *pr = calcSysPresetGet(idx);
            if (!pr) continue;
            const int ry = list_y0 + r * row_step;
            const bool sel = (!sp->editing_tf && idx == sp->preset_sel);
            const bool prs = (view.popup_pressed_id == idx);
            drawListRowBg(disp, mx + 6, ry, mw - 18, row_step, sel, prs, (r & 1) != 0);
            disp->drawTextClipped(mx + 12, ry + 5, 118, 12, sel ? kColInk : kColText, -1,
                                  (zh && pr->label_zh) ? pr->label_zh : pr->label_en);
            disp->drawTextClipped(mx + 134, ry + 7, mw - 150, 8, kColMuted, -1, pr->expr);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step,
                            static_cast<uint32_t>(n_pr), vis, static_cast<uint32_t>(sc));
        return;
    }

    if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot) {
        const SysPlotSession *sp = st->sys_plot;
        mx = 10; my = kContentY + 6; mw = kW - 20; mh = kContentH - 12;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("System Margins & Poles/Zeros", "系统裕度与零极点"),
                       nullptr, true, false, close_p);
        int y = my + 32;
        snprintf(st->scratch, sizeof(st->scratch), "G(s) = %s", sp->expr);
        disp->drawTextClippedBold(mx + 10, y, mw - 20, 12, kColInk, st->scratch); y += 23;

        if (sp->info_has_pm) snprintf(st->scratch, sizeof(st->scratch), "PM: %.2f deg  w_gc=%.3g rad/s", sp->info_pm_deg, sp->info_w_gc);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("PM: inf (no 0 dB crossing)", "PM: 无穷 (无 0dB 穿越)"));
        disp->drawTextClipped(mx + 10, y, mw - 20, 12, kColText, -1, st->scratch); y += 23;

        if (sp->info_has_gm) snprintf(st->scratch, sizeof(st->scratch), "GM: %+.2f dB  w_pc=%.3g rad/s", sp->info_gm_db, sp->info_w_pc);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("GM: inf (no -180 deg crossing)", "GM: 无穷 (无 -180deg 穿越)"));
        disp->drawTextClipped(mx + 10, y, mw - 20, 12, kColText, -1, st->scratch); y += 23;

        int pos = snprintf(st->scratch, sizeof(st->scratch), ui_tr("Poles(%d): ", "极点(%d): "), sp->info_n_poles);
        for (int i = 0; i < sp->info_n_poles && pos < static_cast<int>(sizeof(st->scratch)) - 18; ++i) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), ", ");
            if (fabs(sp->info_poles[i].im) > 1e-3) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f%+.2fj", sp->info_poles[i].re, sp->info_poles[i].im);
            else pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f", sp->info_poles[i].re);
        }
        disp->drawTextClipped(mx + 10, y, mw - 20, 12, kColText, -1, st->scratch); y += 23;

        pos = snprintf(st->scratch, sizeof(st->scratch), ui_tr("Zeros(%d): ", "零点(%d): "), sp->info_n_zeros);
        for (int i = 0; i < sp->info_n_zeros && pos < static_cast<int>(sizeof(st->scratch)) - 18; ++i) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), ", ");
            if (fabs(sp->info_zeros[i].im) > 1e-3) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f%+.2fj", sp->info_zeros[i].re, sp->info_zeros[i].im);
            else pos += snprintf(st->scratch + pos, sizeof(st->scratch) - static_cast<size_t>(pos), "%.2f", sp->info_zeros[i].re);
        }
        disp->drawTextClipped(mx + 10, y, mw - 20, 12, kColMuted, -1, st->scratch); y += 23;

        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Order: num=%d den=%d | Tap bar: Bode/RLoc/Nyq", "阶次: 分子=%d 分母=%d | 底部栏切换频域视图"),
                 sp->tf.num.deg, sp->tf.den.deg);
        disp->drawTextClipped(mx + 10, y, mw - 20, hasNonAscii(st->scratch) ? 12 : 8, kColMuted, -1, st->scratch);
        return;
    }

    if (st->popup == POPUP_VARS) {
        mx = 14; my = kContentY + 6; mw = kW - 28; mh = kContentH - 12;
        constexpr int vis = 6;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = st->vars_scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        drawPopupFrame(disp, mx, my, mw, mh,
                       st->engine.varsReadFailed() ? ui_tr("VARS (session only)", "变量 (仅本次有效)")
                                                   : ui_tr("Variables", "用户变量"),
                       ui_tr("OK:Ins", "确定:插"), true, false, close_p);
        if (st->vars_pending || st->purge_pending) {
            disp->drawTextCentered(mx + 8, my + 82, mw - 16, 12, kColMuted, -1,
                                   ui_tr("Loading...", "读取中..."));
        } else if (st->vars_list.count <= 0) {
            disp->drawTextCentered(mx + 8, my + 74, mw - 16, 12, kColMuted, -1,
                                   ui_tr("No user variables", "暂无用户变量"));
            disp->drawTextCentered(mx + 8, my + 98, mw - 16, 8, kColMuted, -1,
                                   "Use a:=5 or f(x):=x^2");
        } else {
            for (int r = 0; r < vis; ++r) {
                const int idx = st->vars_scroll + r;
                if (idx >= st->vars_list.count) break;
                const int ry = list_y0 + r * row_step;
                const bool sel = (idx == st->popup_sel);
                const bool prs = (view.popup_pressed_id == idx);
                drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);
                snprintf(st->scratch, sizeof(st->scratch), "%s = %s",
                         st->vars_list.items[idx].name, st->vars_list.items[idx].preview);
                if (sel) disp->drawTextClippedBold(mx + 12, ry + 6, mw - 28, 12, kColInk, st->scratch);
                else disp->drawTextClipped(mx + 12, ry + 6, mw - 28, 12, kColText, -1, st->scratch);
            }
            disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step,
                                static_cast<uint32_t>(st->vars_list.count), vis,
                                static_cast<uint32_t>(st->vars_scroll));
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        view.last_popup_x = kPrettyBoxX; view.last_popup_y = kPrettyBoxY;
        view.last_popup_w = kPrettyBoxW; view.last_popup_h = kPrettyBoxH;
        drawPopupFrame(disp, kPrettyBoxX, kPrettyBoxY, kPrettyBoxW, kPrettyBoxH,
                       ui_tr("2D Math View", "2D 数学视图"),
                       zh ? "拖拽平移" : "Drag:Pan", true, false, close_p);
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
        mx = 24; my = kContentY + 6; mw = kW - 48; mh = kContentH - 12;
        constexpr int vis = 6;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        int scroll = 0;
        if (st->popup_sel >= vis) scroll = st->popup_sel - vis + 1;
        if (scroll > PLOT_CALC_COUNT - vis) scroll = PLOT_CALC_COUNT - vis;
        if (scroll < 0) scroll = 0;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        int fk = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
        if (fk < 0) fk = 0;
        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Plot Analysis (f%d)", "图像分析 (f%d)"), fk + 1);
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, "1-0", true, false, close_p);
        const char *const *items = zh ? kPlotCalcZh : kPlotCalcEn;
        for (int r = 0; r < vis; ++r) {
            const int i = scroll + r;
            if (i >= PLOT_CALC_COUNT) break;
            const int ry = list_y0 + r * row_step;
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);
            char idx_s[4];
            snprintf(idx_s, sizeof(idx_s), "%d", (i < 9) ? (i + 1) : 0);
            disp->drawTextRaw(mx + 12, ry + 6, 12, sel ? kColAccent : kColMuted, -1, idx_s);
            if (sel) disp->drawTextClippedBold(mx + 26, ry + 6, mw - 42, 12, kColInk, items[i]);
            else disp->drawTextClipped(mx + 26, ry + 6, mw - 42, 12, kColText, -1, items[i]);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step, PLOT_CALC_COUNT, vis,
                            static_cast<uint32_t>(scroll));
        return;
    }

    if (st->popup == POPUP_LIST && st->grid.stats) {
        mx = 10; my = kContentY + 6; mw = kW - 20; mh = kContentH - 12;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        drawStatsView(disp, st->grid.report, st->grid.stats, st->grid.point, st->grid.data.slot + 1,
                      mx, my, mw, mh, close_p);
        return;
    }

    if (gridPopup(st->popup) && !st->grid.editing) {
        const CalcGrid &g = st->grid.data;
        const GridGeom gm = slotGeom();
        view.last_popup_x = gm.mx; view.last_popup_y = gm.my;
        view.last_popup_w = gm.mw; view.last_popup_h = gm.mh;
        drawPopupFrame(disp, gm.mx, gm.my, gm.mw, gm.mh,
                       g.matrix ? ui_tr("Matrix M1 - M9", "矩阵 M1 - M9")
                                : ui_tr("List L1 - L9", "列表 L1 - L9"),
                       ui_tr("1-9", "1-9"), true, false, close_p);
        if (st->grid.pending && g.cmd == GRID_INDEX) {
            disp->drawTextCentered(gm.mx + 8, gm.my + 78, gm.mw - 16, 12, kColMuted, -1,
                                   ui_tr("Reading slots...", "读取槽位中..."));
            return;
        }
        for (int i = 0; i < 9; ++i) {
            const int cx = gm.gx0 + (i % 3) * (gm.cw + gm.gap_x);
            const int cy = gm.gy0 + (i / 3) * (gm.ch + gm.gap_y);
            const bool sel = (i == g.slot);
            const bool prs = (view.popup_pressed_id == i);
            const int size = g.sizes[i];
            char info[16];
            if (!size || size == 255) strcpy(info, size ? ui_tr("Other", "其他") : ui_tr("Empty", "空"));
            else if (g.matrix) snprintf(info, sizeof(info), "%dx%d", size / 8, size % 8);
            else snprintf(info, sizeof(info), "%d", size);
            snprintf(st->scratch, sizeof(st->scratch), "%c%d  %s", g.matrix ? 'M' : 'L', i + 1, info);
            disp->drawRoundRectR(cx, cy, gm.cw, gm.ch, 4,
                                 sel ? kColAccent : kColBorder,
                                 prs ? kColPressed : (sel ? kColAccentSoft : kColWhite));
            if (sel) disp->drawTextCenteredBold(cx + 4, cy + 13, gm.cw - 8, 12, kColAccentDark, st->scratch);
            else disp->drawTextCentered(cx + 4, cy + 13, gm.cw - 8, 12, kColInk, -1, st->scratch);
        }
    } else if (st->popup == POPUP_MATRIX) {
        const GridEditor &m = st->grid;
        const GridGeom gm = matrixGeom(m.data.rows, m.data.cols);
        view.last_popup_x = gm.mx; view.last_popup_y = gm.my;
        view.last_popup_w = gm.mw; view.last_popup_h = gm.mh;
        snprintf(st->scratch, sizeof(st->scratch), "M%d%s  %dx%d [%s]",
                 m.data.slot + 1, m.dirty ? "*" : "", m.data.rows, m.data.cols, matOpLabel(m.op));
        drawPopupFrame(disp, gm.mx, gm.my, gm.mw, gm.mh, st->scratch,
                       ui_tr("Enter: Next", "确定:下格"), true, false, close_p);
        for (int r = 0; r < m.data.rows; ++r) {
            for (int c = 0; c < m.data.cols; ++c) {
                const int cx = gm.gx0 + c * (gm.cw + gm.gap_x);
                const int cy = gm.gy0 + r * (gm.ch + gm.gap_y);
                const bool sel = (r == m.r && c == m.c);
                const bool prs = (view.popup_pressed_id == r * 8 + c);
                if (sel) {
                    disp->drawRoundRectThick(cx, cy, gm.cw, gm.ch, 3, kColAccent,
                                             prs ? kColPressed : kColAccentSoft);
                } else {
                    disp->drawRoundRectR(cx, cy, gm.cw, gm.ch, 3, kColBorder,
                                         prs ? kColPressed : ((r & 1) ? kColAltRow : kColWhite));
                }
                const char *val = m.data.cells[5 * r + c][0] ? m.data.cells[5 * r + c] : "0";
                disp->drawTextClipped(cx + 4, cy + 5, gm.cw - 8, 12,
                                      sel ? kColAccentDark : kColText, -1, val);
            }
        }
        disp->fillRect(gm.mx + 4, gm.my + gm.mh - 24, gm.mw - 8, 20, kColPaper);
        disp->drawHLine(gm.mx + 4, gm.mx + gm.mw - 5, gm.my + gm.mh - 24, kColBorder);
        snprintf(st->scratch, sizeof(st->scratch), "R%d C%d = %s_", m.r + 1, m.c + 1,
                 m.data.cells[5 * m.r + m.c]);
        disp->drawTextClipped(gm.mx + 10, gm.my + gm.mh - 19, gm.mw - 20, 12, kColInk, -1, st->scratch);
    } else if (st->popup == POPUP_LIST) {
        GridEditor &l = st->grid;
        mx = 16; my = kContentY + 6; mw = kW - 32; mh = kContentH - 12;
        constexpr int vis = 6;
        constexpr int row_step = 24;
        const int list_y0 = my + 27;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_scroll = l.scroll; view.last_popup_rows = vis;
        view.last_popup_list_y0 = list_y0; view.last_popup_row_step = row_step;

        snprintf(st->scratch, sizeof(st->scratch), "L%d%s (%d) [%s]",
                 l.data.slot + 1, l.dirty ? "*" : "", l.data.rows, listOpLabel(l.op));
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch,
                       ui_tr("Enter: Next", "确定:下项"), true, false, close_p);
        for (int r = 0; r < vis; ++r) {
            const int idx = l.scroll + r;
            if (idx >= l.data.rows) break;
            const int ry = list_y0 + r * row_step;
            const bool sel = (idx == l.r);
            const bool prs = (view.popup_pressed_id == idx);
            drawListRowBg(disp, mx + 4, ry, mw - 14, row_step, sel, prs, (r & 1) != 0);
            const char *val = l.data.cells[idx][0] ? l.data.cells[idx] : "_";
            snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx + 1, val);
            if (sel) disp->drawTextClippedBold(mx + 12, ry + 6, mw - 28, 12, kColInk, st->scratch);
            else disp->drawTextClipped(mx + 12, ry + 6, mw - 28, 12, kColText, -1, st->scratch);
        }
        disp->drawScrollbar(mx + mw - 7, list_y0, vis * row_step,
                            static_cast<uint32_t>(l.data.rows), vis,
                            static_cast<uint32_t>(l.scroll));
    } else if (st->popup == POPUP_CHARS) {
        const GridGeom g = charsGeom();
        view.last_popup_x = g.mx; view.last_popup_y = g.my;
        view.last_popup_w = g.mw; view.last_popup_h = g.mh;
        const auto choices = calcCharItems(st->char_palette);
        const char *subtitle = flint::pal::keymap::labels().chars_combo;
        if (st->char_palette == CalcCharPalette::Relations) {
            snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("Relations", "比较运算"));
            subtitle = "SH+6";
        } else {
            snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("Symbols", "特殊符号"));
            if (st->char_palette == CalcCharPalette::Symbols) subtitle = "SH+9";
        }
        drawPopupFrame(disp, g.mx, g.my, g.mw, g.mh, st->scratch,
                       subtitle, true, false, close_p);
        // The generated font includes °, ′ and ″ for the symbol palette and editor.
        constexpr int cols = 6;
        for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
            const int r = i / cols, c = i % cols;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            disp->drawRoundRectR(cx, cy, g.cw, g.ch, 4,
                                 sel ? kColAccent : kColBorder,
                                 prs ? kColPressed : (sel ? kColAccentSoft : kColWhite));
            const uint16_t fg = sel ? kColAccentDark : kColInk;
            const MathGlyphEntry *mg = findCharGlyph(choices[i].label);
            if (mg) {
                const int gx = cx + (g.cw - mg->w) / 2;
                const int gy = cy + (g.ch - 10) / 2;
                disp->drawMathGlyph(gx, gy, mg->bits, mg->w, 10, fg);
            } else {
                disp->drawTextCentered(cx + 1, cy + (g.ch - 12) / 2, g.cw - 2, 12, fg, -1,
                                       choices[i].label);
            }
        }
        return;
    } else if (st->popup == POPUP_PLOT_SETUP) {
        mx = 16; my = kContentY + 6; mw = kW - 32; mh = kContentH - 12;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_list_y0 = my + 30; view.last_popup_row_step = 30;
        view.last_popup_rows = 4;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Plot Window Setup", "绘图窗口设置"),
                       ui_tr("Expr", "支持表达式"), true, false, close_p);
        static const char *const kLabels[4] = {"Xmin:", "Xmax:", "Ymin:", "Ymax:"};
        for (int i = 0; i < 4; ++i) {
            const int ry = my + 30 + i * 30;
            const bool sel = (i == st->form_sel);
            disp->drawTextRaw(mx + 12, ry + 6, 12, sel ? kColAccentDark : kColText, -1, kLabels[i]);
            drawInputBox(disp, mx + 60, ry, mw - 72, 24, st->form_buf[i], sel);
        }
        const char *hint = ui_tr("Enter: Apply | Tap bar for presets", "按 Enter 应用 | 底部栏选预设");
        disp->drawTextCentered(mx + 8, my + mh - 18, mw - 16, hasNonAscii(hint) ? 12 : 8,
                               kColMuted, -1, hint);
        return;
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        const bool area = (st->popup == POPUP_INTEGRAL);
        mx = 16; my = kContentY + 22; mw = kW - 32; mh = area ? 142 : 124;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_list_y0 = my + 34; view.last_popup_row_step = 34;
        view.last_popup_rows = 2;
        if (area) snprintf(st->scratch, sizeof(st->scratch), zh ? "定积分 f%d(x)" : "Integral of f%d(x)", st->plot_root_slot1 + 1);
        else snprintf(st->scratch, sizeof(st->scratch), "%s", ui_tr("Table Setup", "数表设置"));
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, st->deg_mode ? "DEG" : "RAD",
                       true, false, close_p);
        const char *lbl[2] = {
            area ? ui_tr("From:", "下限:") : ui_tr("Xstart:", "起点:"),
            area ? ui_tr("To:", "上限:")   : ui_tr("Xstep:", "步长:"),
        };
        for (int i = 0; i < 2; ++i) {
            const int ry = my + 34 + i * 34;
            const bool sel = (i == st->form_sel);
            disp->drawTextRaw(mx + 12, ry + 6, 12, sel ? kColAccentDark : kColText, -1, lbl[i]);
            drawInputBox(disp, mx + 72, ry, mw - 84, 24, st->form_buf[i], sel);
        }
        if (area) {
            const bool has_res = (st->form_buf[2][0] != '\0');
            const char *txt = st->follow_root ? ui_tr("Integrating...", "积分计算中...")
                            : has_res ? st->form_buf[2]
                            : ui_tr("Enter to estimate", "按 Enter 计算");
            disp->drawRoundRectR(mx + 10, my + mh - 28, mw - 20, 22, 4,
                                 has_res ? kColAccent : kColBorder,
                                 has_res ? kColAccentSoft : kColPaper);
            disp->drawTextCentered(mx + 14, my + mh - 23, mw - 28, 12,
                                   has_res ? kColAccentDark : kColInk, -1, txt);
        } else {
            const char *hint = ui_tr("Up/Dn: Field | Enter: Apply", "上下切换 | 按 Enter 应用");
            disp->drawTextCentered(mx + 8, my + mh - 20, mw - 16, hasNonAscii(hint) ? 12 : 8,
                                   kColMuted, -1, hint);
        }
        return;
    } else if (st->popup == POPUP_JUMP_X) {
        mx = 28; my = kContentY + 38; mw = kW - 56; mh = 108;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Jump Trace to x =", "跳转追踪至 x ="),
                       nullptr, true, false, close_p);
        drawInputBox(disp, mx + 14, my + 38, mw - 28, 28, st->form_buf[0], true);
        const char *hint = ui_tr("pi, e, / supported | Enter: Go", "支持 pi, e, / | Enter 跳转");
        const uint8_t hfs = hasNonAscii(hint) ? 12U : 8U;
        disp->drawTextCentered(mx + 8, my + ((hfs == 12U) ? 78 : 80), mw - 16, hfs, kColMuted, -1, hint);
        return;
    } else if (st->popup == POPUP_TMPL) {
        const GridGeom g = tmplGeom(NAT_TMPL_COUNT);
        view.last_popup_x = g.mx; view.last_popup_y = g.my;
        view.last_popup_w = g.mw; view.last_popup_h = g.mh;
        drawPopupFrame(disp, g.mx, g.my, g.mw, g.mh, ui_tr("2D Templates", "2D 数学模板"),
                       calcNatTemplateName(static_cast<NatTemplateId>(st->popup_sel % NAT_TMPL_COUNT), zh),
                       true, false, close_p);
        flint::gfx::Canvas cv = make_canvas(disp);
        for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
            const int c = i % 4, r = i / 4;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            disp->drawRoundRectR(cx, cy, g.cw, g.ch, 4,
                                 sel ? kColAccent : kColBorder,
                                 prs ? kColPressed : (sel ? kColAccentSoft : kColWhite));
            calcNatDrawTemplateIcon(&cv, static_cast<NatTemplateId>(i), cx, cy, g.cw, g.ch,
                                    sel ? flint::gfx::Color::Accent : flint::gfx::Color::Ink);
        }
        return;
    } else if (st->popup == POPUP_MODES) {
        mx = 16; my = kContentY + 6; mw = kW - 32; mh = kContentH - 12;
        constexpr int vis = 7;
        constexpr int row_step = 21;
        const int list_y0 = my + 26;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        view.last_popup_rows = vis; view.last_popup_list_y0 = list_y0;
        view.last_popup_row_step = row_step;

        drawPopupFrame(disp, mx, my, mw, mh, ui_tr("Modes", "模式设置"),
                       ui_tr("Tap to toggle", "点击切换"), true, false, close_p);
        char contrast_row[40];
        if constexpr (flint::pal::caps().has_contrast) snprintf(contrast_row, sizeof(contrast_row), "%d%%", config_get_contrast());
        else strcpy(contrast_row, ui_tr("N/A", "无"));
        char digits_row[40];
        const uint8_t d = config_get_calc_digits();
        if (d) snprintf(digits_row, sizeof(digits_row), "%u", static_cast<unsigned>(d));
        else strcpy(digits_row, ui_tr("CAS (12)", "CAS (12)"));
        const char *labels[MODE_ROWS] = {
            ui_tr("Angle", "角度制"), ui_tr("Format", "输出格式"), ui_tr("2D Math Display", "2D 数学显示"),
            ui_tr("2D Natural Input", "2D 自然输入"), ui_tr("Brightness", "屏幕亮度"),
            ui_tr("Notation", "小数记法"), ui_tr("Sig digits", "有效位数"),
        };
        const char *values[MODE_ROWS] = {
            st->deg_mode ? "DEG" : "RAD",
            st->approx_mode ? "DEC" : "EXACT",
            nullptr,
            nullptr,
            contrast_row,
            config_get_calc_scientific() ? "SCI" : "Auto",
            digits_row,
        };
        for (int i = 0; i < MODE_ROWS && i < vis; ++i) {
            const int ry = list_y0 + i * row_step;
            const bool sel = (i == st->popup_sel);
            const bool prs = (view.popup_pressed_id == i);
            drawListRowBg(disp, mx + 4, ry, mw - 8, row_step, sel, prs, (i & 1) != 0);
            if (sel) disp->drawTextBold(mx + 12, ry + 4, 12, kColInk, labels[i]);
            else disp->drawTextRaw(mx + 12, ry + 4, 12, kColText, -1, labels[i]);
            if (i == 2) {
                disp->drawToggle(mx + mw - 42, ry + 2, st->pretty_mode, sel);
            } else if (i == 3) {
                disp->drawToggle(mx + mw - 42, ry + 2, st->natural_mode, sel);
            } else if (values[i]) {
                const uint8_t pfs = hasNonAscii(values[i]) ? 12U : 8U;
                const int ph = (pfs == 12U) ? 17 : 15;
                const int vw = disp->measureTextPx(values[i], pfs) + 12;
                disp->drawPill(mx + mw - 12 - vw, ry + (row_step - ph) / 2, vw, ph,
                               sel ? kColAccent : kColPillBg, -1,
                               sel ? kColWhite : kColInk, pfs, values[i], sel);
            }
        }
        return;
    } else if (st->popup == POPUP_HELP) {
        mx = 8; my = kContentY + 6; mw = kW - 16; mh = kContentH - 12;
        view.last_popup_x = mx; view.last_popup_y = my; view.last_popup_w = mw; view.last_popup_h = mh;
        snprintf(st->scratch, sizeof(st->scratch), zh ? "按键帮助 (%d/2)" : "Keymap Help (%d/2)", (st->help_page & 1) + 1);
        drawPopupFrame(disp, mx, my, mw, mh, st->scratch, zh ? "点击翻页" : "Tap:Page",
                       true, false, close_p);
        const auto &lines = flint::pal::keymap::calc_help(st->help_page, zh);
        for (int i = 0; i < 6; ++i) {
            disp->drawTextClipped(mx + 10, my + 32 + i * 23, mw - 20, 12, kColText, -1,
                                  lines[static_cast<size_t>(i)]);
        }
        return;
    }

    // Modal confirmation / busy banner for Matrix/List operations.
    if (gridPopup(st->popup) && (st->grid.confirm || st->grid.pending)) {
        const GridEditor &ed = st->grid;
        char name[3];
        ed.data.name(name);
        if (ed.confirm) {
            const ConfirmDialogLayout dlg = ConfirmDialogLayout::make();
            view.last_popup_x = dlg.x; view.last_popup_y = dlg.y;
            view.last_popup_w = dlg.w; view.last_popup_h = dlg.h;
            const int pbtn = (view.popup_pressed_id == 1 || view.popup_pressed_id == 2)
                                 ? view.popup_pressed_id : 0;
            if (ed.confirm == GRID_PROMPT_OMIT) {
                snprintf(st->scratch, sizeof(st->scratch),
                         zh ? "%s[%d] 为空，跳过空项?" : "%s[%d] blank. Omit gaps?", name, ed.r + 1);
                disp->drawConfirmDialog(name, st->scratch,
                                        ui_tr("Remaining cells shift up.", "后续元素将前移。"),
                                        ui_tr("Edit", "编辑"), ui_tr("Omit", "跳过"),
                                        false, pbtn);
                st->grid.omit_shown = true;
            } else {
                snprintf(st->scratch, sizeof(st->scratch),
                         ed.editing ? ui_tr("Discard %s edits?", "放弃 %s 修改?")
                                    : ui_tr("Clear %s?", "清空 %s?"), name);
                disp->drawConfirmDialog(name, st->scratch,
                                        ui_tr("This action cannot be undone.", "此操作无法撤销。"),
                                        ui_tr("Cancel", "取消"),
                                        ed.editing ? ui_tr("Discard", "放弃") : ui_tr("Clear", "清空"),
                                        true, pbtn);
            }
        } else {
            snprintf(st->scratch, sizeof(st->scratch), ui_tr("Working on %s...", "正在处理 %s..."), name);
            disp->drawModalCard(name, st->scratch, nullptr, false, true);
        }
    }
}

int hitTestPopupItem(const PrimeCalcView &view, int tx, int ty) noexcept {
    const CalcState *st = &view.st;
    if (st->popup == POPUP_NONE) return -1;

    // Busy grid banner ignores touch completely.
    if (gridPopup(st->popup) && st->grid.pending && st->grid.confirm == GRID_PROMPT_NONE) {
        return -1;
    }

    // Confirm dialogs (POPUP_CONFIRM & grid confirm) use standardized button layout.
    if (st->popup == POPUP_CONFIRM || (gridPopup(st->popup) && st->grid.confirm != GRID_PROMPT_NONE)) {
        const auto hit = ConfirmDialogLayout::make().hitTest(tx, ty);
        if (hit == ConfirmDialogLayout::Cancel) return 1;
        if (hit == ConfirmDialogLayout::Confirm) return 2;
        if (hit == ConfirmDialogLayout::Outside) return kPopupCloseId;
        return -1;
    }

    const int mx = view.last_popup_x;
    const int my = view.last_popup_y;
    const int mw = view.last_popup_w;
    const int mh = view.last_popup_h;

    if (tx < mx || tx >= mx + mw || ty < my || ty >= my + mh) {
        return kPopupCloseId;
    }
    if (hasHeaderClose(st) && tx >= mx + mw - 28 && ty < my + kPopupHeaderH + 4) {
        return kPopupCloseId;
    }

    if (st->popup == POPUP_VIEWS) {
        const GridGeom g = viewsGeom();
        for (int i = 0; i < 6; ++i) {
            const int cx = g.gx0 + (i % 2) * (g.cw + g.gap_x);
            const int cy = g.gy0 + (i / 2) * (g.ch + g.gap_y);
            if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) return i;
        }
        return -1;
    }
    if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const GridGeom g = tplGridGeom(count);
        for (int i = 0; i < count; ++i) {
            const int r = i / 2, c = i % 2;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) return i;
        }
        return -1;
    }
    if (gridPopup(st->popup) && !st->grid.editing && !st->grid.stats) {
        if (st->grid.pending && st->grid.data.cmd == GRID_INDEX) return -1;
        const GridGeom g = slotGeom();
        for (int i = 0; i < 9; ++i) {
            const int cx = g.gx0 + (i % 3) * (g.cw + g.gap_x);
            const int cy = g.gy0 + (i / 3) * (g.ch + g.gap_y);
            if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) return i;
        }
        return -1;
    }
    if (st->popup == POPUP_MATRIX && st->grid.editing) {
        const GridGeom g = matrixGeom(st->grid.data.rows, st->grid.data.cols);
        for (int r = 0; r < st->grid.data.rows; ++r) {
            for (int c = 0; c < st->grid.data.cols; ++c) {
                const int cx = g.gx0 + c * (g.cw + g.gap_x);
                const int cy = g.gy0 + r * (g.ch + g.gap_y);
                if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) {
                    return r * 8 + c;
                }
            }
        }
        return -1;
    }
    if (st->popup == POPUP_CHARS) {
        const GridGeom g = charsGeom();
        const auto choices = calcCharItems(st->char_palette);
        constexpr int cols = 6;
        for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
            const int r = i / cols, c = i % cols;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) return i;
        }
        return -1;
    }
    if (st->popup == POPUP_TMPL) {
        const GridGeom g = tmplGeom(NAT_TMPL_COUNT);
        for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
            const int c = i % 4, r = i / 4;
            const int cx = g.gx0 + c * (g.cw + g.gap_x);
            const int cy = g.gy0 + r * (g.ch + g.gap_y);
            if (tx >= cx && tx < cx + g.cw && ty >= cy && ty < cy + g.ch) return i;
        }
        return -1;
    }
    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot) {
        if (ty >= my + 26 && ty < my + 54) return 1000;  // G= edit box
        if (ty >= view.last_popup_list_y0 && view.last_popup_row_step > 0) {
            const int row = (ty - view.last_popup_list_y0) / view.last_popup_row_step;
            const int idx = view.last_popup_scroll + row;
            if (row >= 0 && row < view.last_popup_rows && idx < calcSysPresetCount()) {
                return idx;
            }
        }
        return -1;
    }
    if (st->popup == POPUP_HELP) {
        return (tx < mx + mw / 2) ? 0 : 1;
    }
    if (st->popup == POPUP_PLOT_SETUP || st->popup == POPUP_NUM_SETUP ||
        st->popup == POPUP_INTEGRAL || st->popup == POPUP_EE_SOLVE) {
        if (ty >= view.last_popup_list_y0 && view.last_popup_row_step > 0) {
            const int row = (ty - view.last_popup_list_y0) / view.last_popup_row_step;
            if (row >= 0 && row < view.last_popup_rows) {
                int max_count = view.last_popup_rows;
                if (st->popup == POPUP_EE_SOLVE) {
                    const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
                    max_count = e ? e->param_count : 0;
                }
                const int idx = view.last_popup_scroll + row;
                if (idx < max_count) return idx;
            }
        }
        return -1;
    }
    if (st->popup == POPUP_MENU || st->popup == POPUP_PLOT_CALC || st->popup == POPUP_MODES ||
        st->popup == POPUP_VARS || st->popup == POPUP_CATALOG || st->popup == POPUP_EE ||
        (st->popup == POPUP_LIST && st->grid.editing && !st->grid.stats)) {
        if (view.last_popup_row_step <= 0 || ty < view.last_popup_list_y0) return -1;
        const int row = (ty - view.last_popup_list_y0) / view.last_popup_row_step;
        if (row < 0 || row >= view.last_popup_rows) return -1;
        const int idx = view.last_popup_scroll + row;
        int total = 0;
        if (st->popup == POPUP_MENU) total = MENU_ITEM_COUNT;
        else if (st->popup == POPUP_PLOT_CALC) total = PLOT_CALC_COUNT;
        else if (st->popup == POPUP_MODES) total = MODE_ROWS;
        else if (st->popup == POPUP_VARS) total = st->vars_pending || st->purge_pending ? 0 : st->vars_list.count;
        else if (st->popup == POPUP_CATALOG) total = st->cat_match_count;
        else if (st->popup == POPUP_EE) total = st->ee.match_count;
        else if (st->popup == POPUP_LIST) total = st->grid.data.rows;
        return (idx >= 0 && idx < total) ? idx : -1;
    }
    return -1;
}

PopupTouchKind handlePopupTouch(PrimeCalcView &view, int tx, int ty, int down_item,
                                flint::input::CalcEvent &out_ev) {
    CalcState *st = &view.st;
    if (st->popup == POPUP_NONE) return PopupTouchKind::Ignored;

    const int hit = hitTestPopupItem(view, tx, ty);
    if (hit == -1 || hit != down_item) return PopupTouchKind::Ignored;

    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;

    // Confirm dialogs.
    if (st->popup == POPUP_CONFIRM || (gridPopup(st->popup) && st->grid.confirm != GRID_PROMPT_NONE)) {
        if (hit == 1 || hit == kPopupCloseId) {
            out_ev = CalcEvent::soft(5U, false);
            return PopupTouchKind::DispatchEvent;
        }
        if (hit == 2) {
            if (gridPopup(st->popup) && st->grid.confirm == GRID_PROMPT_OMIT) {
                out_ev = CalcEvent::soft(4U, false);
            } else {
                out_ev = CalcEvent::simple(CalcEventKind::Confirm);
            }
            return PopupTouchKind::DispatchEvent;
        }
        return PopupTouchKind::Ignored;
    }

    // Outside popup or header close X button dismisses popup via SoftAction(5).
    if (hit == kPopupCloseId) {
        out_ev = CalcEvent::soft(5U, false);
        return PopupTouchKind::DispatchEvent;
    }

    if (st->popup == POPUP_VIEWS || st->popup == POPUP_CAS || st->popup == POPUP_FUNC ||
        st->popup == POPUP_TMPL || st->popup == POPUP_CHARS) {
        st->popup_sel = hit;
        out_ev = CalcEvent::simple(CalcEventKind::Confirm);
        return PopupTouchKind::DispatchEvent;
    }
    if (gridPopup(st->popup) && !st->grid.editing && !st->grid.stats) {
        st->grid.data.slot = static_cast<uint8_t>(hit);
        out_ev = CalcEvent::simple(CalcEventKind::Confirm);
        return PopupTouchKind::DispatchEvent;
    }
    if (st->popup == POPUP_MATRIX && st->grid.editing) {
        const int r = hit / 8;
        const int c = hit % 8;
        if (r >= 0 && r < st->grid.data.rows && c >= 0 && c < st->grid.data.cols) {
            st->grid.r = r;
            st->grid.c = c;
            return PopupTouchKind::RedrawOnly;
        }
        return PopupTouchKind::Ignored;
    }
    if (st->popup == POPUP_LIST && st->grid.editing && !st->grid.stats) {
        st->grid.r = hit;
        return PopupTouchKind::RedrawOnly;
    }
    if (st->popup == POPUP_MODES) {
        if (st->popup_sel != hit) {
            st->popup_sel = hit;
            return PopupTouchKind::RedrawOnly;
        }
        out_ev = CalcEvent::simple(CalcEventKind::Confirm);
        return PopupTouchKind::DispatchEvent;
    }
    if (st->popup == POPUP_MENU || st->popup == POPUP_PLOT_CALC ||
        st->popup == POPUP_VARS || st->popup == POPUP_CATALOG || st->popup == POPUP_EE) {
        st->popup_sel = hit;
        out_ev = CalcEvent::simple(CalcEventKind::Confirm);
        return PopupTouchKind::DispatchEvent;
    }
    if (st->popup == POPUP_PLOT_SETUP || st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        st->form_sel = hit;
        return PopupTouchKind::RedrawOnly;
    }
    if (st->popup == POPUP_EE_SOLVE) {
        st->ee.field_sel = static_cast<uint8_t>(hit);
        return PopupTouchKind::RedrawOnly;
    }
    if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot) {
        if (hit == 1000) {
            st->sys_plot->editing_tf = true;
            return PopupTouchKind::RedrawOnly;
        }
        if (st->sys_plot->editing_tf || st->sys_plot->preset_sel != hit) {
            st->sys_plot->editing_tf = false;
            st->sys_plot->preset_sel = hit;
            return PopupTouchKind::RedrawOnly;
        }
        out_ev = CalcEvent::simple(CalcEventKind::Confirm);
        return PopupTouchKind::DispatchEvent;
    }
    if (st->popup == POPUP_HELP) {
        out_ev = CalcEvent::simple(hit == 0 ? CalcEventKind::NavLeft : CalcEventKind::NavRight);
        return PopupTouchKind::DispatchEvent;
    }

    return PopupTouchKind::Ignored;
}

}  // namespace flint::prime::calc_ui
