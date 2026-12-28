/**
 * @file Frontends/prime/PrimeCalcApp.cpp
 * @brief HP Prime 320x240 RGB565 Paper & Ink Calc, Symb, and Table frontend.
 */
#include "PrimeCalcApp.h"
#include "PrimeCalcInternal.hpp"

#include "CalcEE.h"
#include "CalcStats.h"
#include "CalcSysPlot.h"
#include "SystemConfig.h"
#include "UI_Language.h"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/input.hpp"
#include "pal/keymap.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"
#include "pal/sysinfo.hpp"
#include "pal/touch.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" void SystemDrawCalcHome(uint32_t key, bool cancelling);

/* Global display dimensions linked by Giac CAS. */
extern const int LCD_WIDTH_PX = LCD_PIX_W;
extern const int LCD_HEIGHT_PX = LCD_PIX_H;

namespace {

using namespace flint::prime;
using namespace flint::prime::calc_ui;
using flint::input::AlphaMode;
using flint::input::CalcEvent;
using flint::input::CalcEventKind;

// Touch item encoding for Calc/Symb/Table non-popup screens.
constexpr int kItemHistBase  = 1000;  // + hist_rects index
constexpr int kItemSymbBase  = 2000;  // + slot 0..3
constexpr int kItemTableBase = 3000;  // + visible row 0..6
constexpr int kItemEditor    = 4000;

// Standardized Symb & Table layout constants (content y=22..211).
constexpr int kSymbX     = 8;
constexpr int kSymbY0    = kContentY + 8;
constexpr int kSymbW     = kW - 16;
constexpr int kSymbH     = 40;
constexpr int kSymbPitch = 44;

constexpr int kTableHdrH = 22;
constexpr int kTableY0   = kContentY + kTableHdrH;
constexpr int kTableRowH = 24;

CalcViewport makePrimeViewport() {
    CalcViewport vp{};
    vp.plot_w = kPlotW;
    vp.plot_h = kPlotH;
    vp.ed_vis_chars = 48;
    vp.symb_vis_chars = 38;
    vp.hist_visible = 4;
    vp.menu_rows = 6;
    vp.catalog_rows = 5;
    vp.ee_vis_rows = 4;
    vp.vars_vis_rows = 6;
    vp.list_vis_rows = 6;
    vp.plot_calc_vis_rows = 6;
    vp.table_vis_rows = 7;
    vp.nat_min_h = 28;
    vp.nat_max_h = 76;
    vp.linear_ed_h = 26;
    vp.softkey_y = kSoftY;
    vp.pretty_w = kPrettyW;
    vp.pretty_h = kPrettyH;
    return vp;
}

const char *modeLabel(CalcMode m) noexcept {
    switch (m) {
    case MODE_PLOT:    return "PLOT";
    case MODE_TABLE:   return "NUM";
    case MODE_SYMB:    return "SYMB";
    case MODE_SYSPLOT: return "SYS";
    default:           return "CAS";
    }
}

void drawTopBar(PrimeDisplay *disp, const PrimeCalcView &view) {
    const CalcState &st = view.st;
    disp->setClip(0, kTopY, kW - 1, kTopY + kTopH - 1);
    disp->fillRect(0, kTopY, kW, kTopH - 1, kColPaper);
    disp->drawHLine(0, kW - 1, kTopY + kTopH - 1, kColBorder);

    // Left cobalt mode pill
    disp->drawPill(6, kTopY + 3, 42, 16, kColAccent, -1, kColWhite, 12U, modeLabel(st.mode), true);

    int lx = 54;
    const char *ang = st.deg_mode ? "DEG" : "RAD";
    disp->drawTextRaw(lx, kTopY + 5, 12U, kColInk, -1, ang);
    lx += disp->measureTextPx(ang, 12U) + 8;

    const char *fmt = st.approx_mode ? "DEC" : "EXACT";
    disp->drawTextRaw(lx, kTopY + 5, 12U, st.approx_mode ? kColAccent : kColMuted, -1, fmt);
    lx += disp->measureTextPx(fmt, 12U) + 8;

    if (view.mod.has_shift()) {
        disp->drawPill(lx, kTopY + 3, 22, 16,
                       config_get_grayscale() ? kColInk : kColShift,
                       -1, kColWhite, 8U, "SH", true);
        lx += 26;
    }
    if (view.mod.has_alpha()) {
        disp->drawPill(lx, kTopY + 3, 22, 16, kColAccentSoft, kColAccentBorder,
                       kColAccent, 8U, view.mod.alpha() == AlphaMode::Upper ? "AZ" : "az", true);
    }

    // Right status cluster
    int rx = kW - 8;
    const uint32_t sec = flint::pal::power::rtc_get_sec();
    char cbuf[12];
    snprintf(cbuf, sizeof(cbuf), "%02lu:%02lu",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U));
    rx -= disp->measureTextPx(cbuf, 12U);
    disp->drawTextRaw(rx, kTopY + 5, 12U, kColInk, -1, cbuf);

    if constexpr (flint::pal::caps().has_battery) {
        const auto batt = flint::pal::power::battery_status();
        char bbuf[16];
        uint32_t pct = 0U;
        if (batt.external_power) {
            snprintf(bbuf, sizeof(bbuf), "USB");
            pct = 100U;
        } else {
            pct = batteryPercentFromMv(batt.mv);
            snprintf(bbuf, sizeof(bbuf), "%lu%%", static_cast<unsigned long>(pct));
        }
        rx -= 10;
        rx -= 18;
        disp->drawBatteryIcon(rx, kTopY + 6, pct, batt.external_power, batt.low_battery);
        rx -= 4;
        rx -= disp->measureTextPx(bbuf, 12U);
        disp->drawTextRaw(rx, kTopY + 5, 12U, batt.low_battery ? kColDanger : kColInk, -1, bbuf);
    }

    // Animated sliding cobalt bar when CAS is busy
    if (st.engine.isBusy()) {
        constexpr int bar_w = 56;
        const int span = kW + bar_w;
        const int bx = static_cast<int>((static_cast<uint32_t>(st.busy_anim) * 32U) % static_cast<uint32_t>(span)) - bar_w;
        disp->fillRect(bx, kTopY + kTopH - 2, bar_w, 2, kColAccent);
    }

    disp->resetClip();
}

void drawCalcSoftkeys(PrimeDisplay *disp, const PrimeCalcView &view) {
    const CalcState *st = &view.st;
    const bool zh = isZh();
    const bool shifted = view.mod.has_shift();
    const char *labels[6] = {"", "", "", "", "", ""};
    int active_idx = -1;
    int danger_idx = -1;
    bool dim_others = false;

    if (st->popup == POPUP_VIEWS) {
        labels[4] = zh ? "打开" : "Open";
        labels[5] = zh ? "返回" : "Back";
        active_idx = 4;
    } else if (st->popup == POPUP_CONFIRM) {
        labels[4] = (st->popup_sel == 9) ? (zh ? "清除" : "Erase") : (zh ? "清空" : "Clear");
        labels[5] = zh ? "取消" : "Cancel";
        active_idx = 4;
        danger_idx = 4;
    } else if (gridPopup(st->popup)) {
        const GridEditor &ed = st->grid;
        const bool mat = ed.data.matrix;
        if (ed.confirm) {
            labels[4] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "跳过" : "Omit")
                      : ed.editing ? (zh ? "放弃" : "Drop") : (zh ? "清空" : "Clear");
            labels[5] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "编辑" : "Edit") : (zh ? "取消" : "Cancel");
            active_idx = 4;
            danger_idx = (ed.confirm == GRID_PROMPT_OMIT) ? -1 : 4;
        } else if (ed.stats && !ed.pending) {
            const bool paired = (ed.report.ySlot != 0);
            labels[0] = paired ? (ed.stats == STAT_BOX_X ? (zh ? "箱X" : "BoxX") : "X") : (zh ? "统计" : "Stats");
            labels[1] = paired ? (ed.stats == STAT_BOX_Y ? (zh ? "箱Y" : "BoxY") : "Y") : (zh ? "箱线" : "Box");
            if (paired) {
                labels[2] = zh ? "拟合" : "Fit";
                labels[3] = zh ? "散点" : "Plot";
                active_idx = (ed.stats == STAT_BOX_X) ? 0 : (ed.stats == STAT_BOX_Y) ? 1 : (ed.stats - 1);
            } else {
                active_idx = (ed.stats == STAT_BOX_X) ? 1 : 0;
            }
            labels[4] = zh ? "换Y" : "NextY";
            labels[5] = zh ? "返回" : "Back";
        } else if (!ed.pending) {
            labels[0] = !ed.editing ? (zh ? "编辑" : "Edit")
                      : mat ? (shifted ? (zh ? "减行" : "Row-") : (zh ? "增行" : "Row+"))
                            : (shifted ? (zh ? "插入" : "Ins") : (zh ? "追加" : "Add"));
            labels[1] = !ed.editing ? (zh ? "清空" : "Clear")
                      : mat ? (shifted ? (zh ? "减列" : "Col-") : (zh ? "增列" : "Col+"))
                            : (zh ? "删除" : "Del");
            if (!ed.editing || !mat) {
                if (ed.editing || ed.data.sizes[ed.data.slot] != 0) danger_idx = 1;
            }
            labels[2] = mat ? matOpLabel(ed.op) : listOpLabel(ed.op);
            const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
            labels[3] = save_first ? (zh ? "存插" : "S+Ins") : (zh ? "插入" : "Ins");
            labels[4] = ed.editing && !shifted ? (zh ? "保存" : "Save")
                      : save_first ? (zh ? "存算" : "S+Ev") : (zh ? "求值" : "Eval");
            labels[5] = zh ? "返回" : "Back";
            active_idx = ed.editing ? 4 : 0;
        }
    } else if (st->popup == POPUP_CHARS) {
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_PLOT_SETUP) {
        labels[0] = zh ? "标准" : "Std";
        labels[1] = zh ? "三角" : "Trig";
        labels[2] = "1:1";
        labels[3] = zh ? "清空" : "Clr";
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_INTEGRAL) {
        if (st->follow_root) {
            labels[5] = zh ? "取消" : "Cancel";
            active_idx = 5;
        } else {
            labels[0] = zh ? "清空" : "Clr";
            labels[1] = zh ? "追踪" : "Trace";
            labels[2] = "0..1";
            labels[3] = zh ? "互换" : "Swap";
            labels[4] = zh ? "计算" : "Run";
            labels[5] = zh ? "关闭" : "Close";
            active_idx = 4;
        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_JUMP_X) {
        labels[0] = zh ? "清空" : "Clr";
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_MODES) {
        labels[4] = zh ? "切换" : "Tog";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_HELP) {
        labels[0] = (st->help_page == 0) ? (zh ? "下页" : "Next>") : (zh ? "上页" : "<Prev");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_PLOT_CALC) {
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_PRETTY) {
        const int idx = st->pretty_hist_idx;
        const CalcHistEntry *e = (idx >= 0 && idx < st->hist_count) ? &st->hist[idx] : nullptr;
        const bool input = (st->pretty_view_mode == 2 || !e || e->displayError());
        labels[0] = input ? (zh ? "取式" : "CopyE") : (zh ? "取果" : "CopyR");
        labels[1] = (st->pretty_view_mode % 3 == 0) ? (zh ? "全部" : "Both")
                  : (st->pretty_view_mode % 3 == 1) ? (zh ? "结果" : "Res") : (zh ? "输入" : "In");
        labels[2] = (e && st->pretty_view_mode != 2 && e->canFlip()) ? "F<>D" : "";
        labels[3] = (st->pretty_hist_idx > 0) ? (zh ? "上条" : "<Prev") : "";
        labels[4] = (st->pretty_hist_idx + 1 < st->hist_count) ? (zh ? "下条" : "Next>") : "";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_VARS) {
        labels[0] = zh ? "插入" : "Ins";
        labels[3] = zh ? "删除" : "Del";
        danger_idx = (st->vars_list.count > 0) ? 3 : -1;
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 0;
    } else if (st->popup == POPUP_TMPL) {
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_CATALOG) {
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = zh ? "清空" : "Clr";
        labels[3] = zh ? "翻页" : "Page";
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_SYSPLOT_TF) {
        labels[0] = zh ? "清空" : "Clr";
        labels[1] = (st->sys_plot && st->sys_plot->editing_tf) ? (zh ? "预设" : "Prst") : (zh ? "编辑" : "Edit");
        labels[4] = zh ? "绘图" : "Plot";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_SYSPLOT_INFO) {
        labels[0] = zh ? "波特" : "Bode";
        labels[1] = zh ? "根轨" : "RLoc";
        labels[2] = zh ? "奈氏" : "Nyq";
        labels[3] = "G(s)";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_EE) {
        const EeFormulaEntry *cur = (st->ee.match_count > 0 && st->popup_sel < st->ee.match_count)
                                        ? calcEeGet(static_cast<int>(st->ee.matches[st->popup_sel])) : nullptr;
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = (st->ee.query_len > 0) ? (zh ? "清空" : "Clr") : (zh ? "翻页" : "Page");
        labels[3] = zh ? "插入" : "Ins";
        labels[4] = (cur && cur->kind == EE_KIND_CONST) ? (zh ? "插入" : "Ins") : (zh ? "打开" : "Open");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *cur = calcEeGet(st->ee.active_idx);
        labels[0] = zh ? "清空" : "Clr";
        labels[1] = zh ? "到式" : "ToCalc";
        labels[2] = (cur && cur->plot_f1) ? (zh ? "绘图" : "Plot") : (zh ? "默认" : "Def");
        labels[3] = st->ee.solve_ok ? "2D" : (zh ? "插入" : "Ins");
        labels[4] = st->ee.solve_pending ? "..." : (zh ? "求解" : "Solve");
        labels[5] = zh ? "返回" : "Back";
        active_idx = 4;
    } else if (st->popup != POPUP_NONE) {
        labels[0] = "CAS";
        labels[1] = zh ? "目录" : "Cat";
        labels[4] = st->plot_editing_fx ? (zh ? "插入" : "Ins") : (zh ? "菜单" : "Menu");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
        dim_others = true;
    } else if (st->mode == MODE_SYMB) {
        if (st->plot_editing_fx) {
            labels[0] = zh ? "清空" : "Clr";
            labels[1] = zh ? "函数" : "Func";
            labels[2] = "y";
            labels[3] = "=";
            labels[4] = zh ? "确定" : "OK";
            labels[5] = zh ? "返回" : "Back";
            active_idx = 4;
        } else {
            labels[0] = zh ? "编辑" : "Edit";
            labels[1] = zh ? "启用" : "Chk";
            labels[2] = zh ? "清空" : "Clr";
            labels[3] = zh ? "窗口" : "Win";
            labels[4] = zh ? "绘图" : "Plot";
            labels[5] = zh ? "计算" : "Calc";
            active_idx = 4;
        }
    } else if (st->mode == MODE_TABLE) {
        labels[0] = zh ? "上页" : "PgUp";
        labels[1] = zh ? "下页" : "PgDn";
        labels[2] = "x=0";
        labels[3] = zh ? "步长" : "dx<>";
        labels[4] = (calcActivePlotCount(st) > 2)
                        ? (st->table_detail ? (zh ? "下个" : "Next") : (zh ? "换列" : "Cols"))
                        : (zh ? "绘图" : "Plot");
        labels[5] = st->table_detail ? (zh ? "数表" : "Grid") : (zh ? "返回" : "Back");
        active_idx = 4;
    } else if (st->mode == MODE_SYSPLOT) {
        labels[0] = zh ? "波特" : "Bode";
        labels[1] = zh ? "根轨" : "RLoc";
        labels[2] = zh ? "奈氏" : "Nyq";
        labels[3] = "G(s)";
        labels[4] = zh ? "参数" : "Info";
        labels[5] = zh ? "返回" : "Back";
        active_idx = st->sys_plot ? static_cast<int>(st->sys_plot->kind) : 0;
    } else if (st->mode == MODE_PLOT) {
        labels[0] = st->plot_trace_mode ? (zh ? "追踪" : "Trace") : (zh ? "平移" : "Pan");
        labels[1] = zh ? "放大" : "Z+";
        labels[2] = zh ? "缩小" : "Z-";
        labels[3] = st->plot_autofit_pending ? (zh ? "取消" : "Cancel")
                  : st->plot_y_fitted ? "1:1" : (zh ? "适配" : "Auto");
        labels[4] = zh ? "函数" : "Symb";
        labels[5] = zh ? "返回" : "Back";
        active_idx = st->plot_trace_mode ? 0 : -1;
    } else if (st->hist_focus >= 0) {
        labels[0] = zh ? "取式" : "CopyE";
        labels[1] = zh ? "取果" : "CopyR";
        labels[2] = st->hist[st->hist_focus].canFlip() ? "F<>D" : "";
        labels[3] = "2D";
        labels[4] = zh ? "删除" : "Del";
        danger_idx = 4;
        labels[5] = zh ? "编辑" : "Edit";
    } else {
        labels[0] = "CAS";
        labels[1] = zh ? "函数" : "Func";
        labels[2] = "F<>D";
        labels[3] = st->deg_mode ? "DEG" : "RAD";
        labels[4] = zh ? "菜单" : "Menu";
        labels[5] = zh ? "绘图" : "Plot";
    }

    disp->drawSoftkeyBar(labels, active_idx, dim_others, view.touch.pressed_softkey, danger_idx);
}

bool resultUsesPretty(const char *s) noexcept {
    return s != nullptr && (calcPrettyHasRichMath(s) || strchr(s, '*') != nullptr);
}

struct PrimeHistLayout {
    bool in_2d = false;
    bool in_small = false;
    int in_w_px = 0;
    int in_h_px = 0;
    int in_base = 0;
    int in_h = 12;
    bool res_2d = false;
    bool res_small = false;
    int res_w_px = 0;
    int res_h_px = 0;
    int res_base = 0;
    int res_h = 16;
    int card_h = 34;
};

int histPan(CalcState *st, int end) noexcept {
    if (end > st->hist_end) st->hist_end = static_cast<uint16_t>(end);
    return (st->hist_hscroll < end) ? static_cast<int>(st->hist_hscroll) : end;
}

void measurePrettyMetric(const char *s, bool &ok_2d, bool &small, CalcPrettyBounds &b) {
    ok_2d = false;
    small = false;
    b = {};
    if (!s || !s[0]) return;
    if (calcPrettyMeasure(s, false, &b) && b.ok && b.height <= 44) {
        ok_2d = true;
        small = false;
        return;
    }
    b = {};
    if (calcPrettyMeasure(s, true, &b) && b.ok) {
        ok_2d = true;
        small = true;
    }
}

PrimeHistLayout measurePrimeHistCard(CalcState *st, const CalcHistEntry &e, int max_card_h) {
    constexpr int kTopPad = 3;
    constexpr int kMidGap = 3;
    constexpr int kBotPad = 4;
    constexpr int kOverhead = kTopPad + kMidGap + kBotPad;
    if (max_card_h < 36) max_card_h = 36;

    PrimeHistLayout lay{};
    CalcPrettyBounds ib{};
    if (st->pretty_mode && e.expr[0] != '\0') {
        measurePrettyMetric(e.expr, lay.in_2d, lay.in_small, ib);
    }
    if (lay.in_2d) {
        lay.in_w_px = ib.width;
        lay.in_h_px = ib.height;
        lay.in_base = ib.baseline;
        lay.in_h = (ib.height <= 12) ? 12 : (ib.height + 2);
    } else {
        lay.in_2d = false;
        lay.in_h = 12;
    }

    const char *res_str = e.visibleResult(st->live_matrix);
    CalcPrettyBounds rb{};
    if (st->pretty_mode && !e.displayError() && resultUsesPretty(res_str)) {
        measurePrettyMetric(res_str, lay.res_2d, lay.res_small, rb);
    }
    if (lay.res_2d) {
        lay.res_w_px = rb.width;
        lay.res_h_px = rb.height;
        lay.res_base = rb.baseline;
        lay.res_h = (rb.height <= 14) ? 14 : (rb.height + 2);
    } else {
        lay.res_2d = false;
        lay.res_h = e.displayError() ? 14 : 16;
    }

    if (e.canFlip()) {
        const char *alt_str = (e.view != CalcHistoryText::View::Other)
            ? ((e.matrix == MatrixPreview::Ready) ? st->live_matrix : e.alternate())
            : e.result;
        int alt_h = 16;
        if (st->pretty_mode && !e.displayError() && resultUsesPretty(alt_str)) {
            bool alt_2d = false;
            bool alt_small = false;
            CalcPrettyBounds ab{};
            measurePrettyMetric(alt_str, alt_2d, alt_small, ab);
            if (alt_2d) {
                alt_h = (ab.height <= 14) ? 14 : (ab.height + 2);
            }
        }
        if (alt_h > lay.res_h) lay.res_h = alt_h;
    }

    const int need = kOverhead + lay.in_h + lay.res_h;
    if (need > max_card_h) {
        const int usable = max_card_h - kOverhead;
        int max_in = (usable * 45) / 100;
        if (max_in < 16) max_in = 16;
        if (usable - lay.res_h > max_in) max_in = usable - lay.res_h;
        if (lay.in_h > max_in) lay.in_h = max_in;
        int rem = usable - lay.in_h;
        if (rem < 14) rem = 14;
        lay.res_h = rem;
    }

    lay.card_h = kOverhead + lay.in_h + lay.res_h;
    if (lay.card_h < 34) lay.card_h = 34;
    if (lay.card_h > max_card_h) lay.card_h = max_card_h;
    return lay;
}

int editorCursorAdvance(const CalcEditor &ed, int off) {
    int px = 0;
    for (int i = off; i < ed.cursor; ++i) {
        const unsigned char c = static_cast<unsigned char>(ed.buf[i]);
        if ((c & 0xC0U) == 0x80U) continue;
        px += c < 0x80U ? 6 : 12;
    }
    return px;
}

void drawCalcEditorBox(PrimeDisplay *disp, CalcState *st, int ed_y, int ed_h) {
    // Active input editor box with 2px cobalt ring when focused.
    const bool ed_focus = (st->hist_focus < 0 && st->popup == POPUP_NONE);
    if (calcUseNaturalEditor(st)) {
        disp->drawRoundRectR(4, ed_y, kW - 8, ed_h, 4, -1, kColWhite);
        disp->setClip(6, ed_y + 2, kW - 7, ed_y + ed_h - 3);
        flint::gfx::Canvas cv = make_canvas(disp);
        st->nat.render(&cv, 5, ed_y + 1, kW - 10, ed_h - 2,
                       ed_focus, st->cursor_visible && !st->engine.isBusy());
        disp->resetClip();
        if (ed_focus) {
            disp->drawRoundRectThick(4, ed_y, kW - 8, ed_h, 4, kColAccent, -1);
        } else {
            disp->drawRoundRectR(4, ed_y, kW - 8, ed_h, 4, kColBorderStrong, -1);
        }
    } else {
        if (ed_focus) {
            disp->drawRoundRectThick(4, ed_y, kW - 8, ed_h, 4, kColAccent, kColWhite);
        } else {
            disp->drawRoundRectR(4, ed_y, kW - 8, ed_h, 4, kColBorderStrong, kColWhite);
        }
        const CalcEditor &ed = st->editor;
        const int off = (ed.scroll < 0) ? 0 : ed.scroll;
        disp->drawTextClipped(12, ed_y + (ed_h - 12) / 2 + 1, kW - 24, 12U, kColInk, -1, ed.buf + off);
        if (ed_focus && st->cursor_visible) {
            const int cx = 12 + editorCursorAdvance(ed, off);
            if (cx >= 10 && cx < kW - 12) {
                disp->fillRect(cx, ed_y + 6, 2, ed_h - 12, kColAccent);
            }
        }
    }
}

void drawCalcMode(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    disp->fillRect(0, kContentY, kW, kContentH, kColPaper);
    view.hist_rect_count = 0;

    const int ed_h = calcEditorBoxH(st);
    const int ed_y = kSoftY - ed_h - 5;
    const int hist_y0 = kContentY + 2;
    const int hist_y1 = ed_y - 4;
    const int avail_h = hist_y1 - hist_y0;

    if (st->hist_count == 0) {
        // Calm Swiss empty-state card
        constexpr int cw = 280;
        constexpr int ch = 112;
        const int cx = (kW - cw) / 2;
        const int cy = hist_y0 + (avail_h - ch) / 2;
        disp->drawRoundRectR(cx, cy, cw, ch, 4, kColBorder, kColWhite);
        disp->drawTextCenteredBold(cx + 12, cy + 18, cw - 24, 16U, kColInk, "FlintOS CAS");
        disp->drawTextCentered(cx + 12, cy + 42, cw - 24, 12U, kColMuted, -1,
                               ui_tr("Type an expression or tap a key", "输入表达式或点击下方软键"));
        disp->drawHLine(cx + 24, cx + cw - 25, cy + 64, kColGrid);

        // 3 compact keycap hints
        const auto &lbl = flint::pal::keymap::labels();
        const char *k1 = "Templ";
        const char *d1 = ui_tr("2D", "模板");
        const char *k2 = lbl.math;
        const char *d2 = ui_tr("Cat", "目录");
        const char *k3 = "Menu";
        const char *d3 = ui_tr("More", "更多");
        const int g1 = disp->measureKeycapPx(k1) + 4 + disp->measureTextPx(d1, 12U);
        const int g2 = disp->measureKeycapPx(k2) + 4 + disp->measureTextPx(d2, 12U);
        const int g3 = disp->measureKeycapPx(k3) + 4 + disp->measureTextPx(d3, 12U);
        const int total_w = g1 + g2 + g3 + 20;
        int hx = cx + (cw - total_w) / 2;
        const int hy = cy + 78;
        hx += disp->drawKeycap(hx, hy, k1) + 4;
        disp->drawTextRaw(hx, hy + 1, 12U, kColMuted, -1, d1);
        hx += disp->measureTextPx(d1, 12U) + 10;
        hx += disp->drawKeycap(hx, hy, k2) + 4;
        disp->drawTextRaw(hx, hy + 1, 12U, kColMuted, -1, d2);
        hx += disp->measureTextPx(d2, 12U) + 10;
        hx += disp->drawKeycap(hx, hy, k3) + 4;
        disp->drawTextRaw(hx, hy + 1, 12U, kColMuted, -1, d3);
    } else {
        // Pack visible history entries using CalcState's top-anchored hist_scroll semantics.
        int vis_idx[8];
        PrimeHistLayout vis_lay[8];
        int vis_cnt = 0;
        int total_h = 0;

        if (st->hist_focus < 0 || st->hist_focus >= st->hist_count) {
            for (int idx = st->hist_count - 1; idx >= 0 && vis_cnt < 8; --idx) {
                const PrimeHistLayout lay = measurePrimeHistCard(st, st->hist[idx], avail_h);
                if (vis_cnt > 0 && total_h + lay.card_h > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                total_h += lay.card_h;
                ++vis_cnt;
            }
            for (int i = 0; i < vis_cnt / 2; ++i) {
                const int ti = vis_idx[i];
                vis_idx[i] = vis_idx[vis_cnt - 1 - i];
                vis_idx[vis_cnt - 1 - i] = ti;
                const PrimeHistLayout tl = vis_lay[i];
                vis_lay[i] = vis_lay[vis_cnt - 1 - i];
                vis_lay[vis_cnt - 1 - i] = tl;
            }
        } else {
            const int f = st->hist_focus;
            vis_idx[0] = f;
            vis_lay[0] = measurePrimeHistCard(st, st->hist[f], avail_h);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < 8; ++idx) {
                const PrimeHistLayout lay = measurePrimeHistCard(st, st->hist[idx], avail_h);
                if (total_h + lay.card_h > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                total_h += lay.card_h;
                ++vis_cnt;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < 8; --idx) {
                const PrimeHistLayout lay = measurePrimeHistCard(st, st->hist[idx], avail_h);
                if (total_h + lay.card_h > avail_h) break;
                for (int i = vis_cnt; i > 0; --i) {
                    vis_idx[i] = vis_idx[i - 1];
                    vis_lay[i] = vis_lay[i - 1];
                }
                vis_idx[0] = idx;
                vis_lay[0] = lay;
                total_h += lay.card_h;
                ++vis_cnt;
            }
        }

        if (vis_cnt > 0) {
            st->hist_scroll = vis_idx[0];
        }
        const bool show_sb = (vis_cnt < st->hist_count);
        const int card_right = show_sb ? (kW - 8) : kW;
        int cur_y = hist_y1 - total_h;
        if (cur_y < hist_y0) cur_y = hist_y0;

        st->hist_end = 0;
        disp->setClip(0, hist_y0, kW - 1, hist_y1);
        for (int i = 0; i < vis_cnt; ++i) {
            const int idx = vis_idx[i];
            const PrimeHistLayout &lay = vis_lay[i];
            const int h = lay.card_h;
            const int top_y = cur_y;
            const int bot_y = cur_y + h;
            const CalcHistEntry &e = st->hist[idx];
            const bool focused = (st->hist_focus == idx);
            const bool pressed = (view.touch.pressed_item == kItemHistBase + i);
            const char *res_str = e.visibleResult(st->live_matrix);

            view.hist_rects[view.hist_rect_count++] = {idx, top_y, bot_y};

            const uint16_t bg = pressed ? kColPressed : (focused ? kColAccentSoft : kColWhite);
            disp->fillRect(0, top_y, card_right, h, bg);
            if (i == 0 && top_y > hist_y0) {
                disp->drawHLine(0, card_right - 1, top_y, kColBorder);
            }
            if (focused) {
                disp->fillRect(0, top_y, 3, h, kColAccent);
            }
            disp->drawHLine(0, card_right - 1, bot_y - 1, kColBorder);

            // Input expression: 2D natural math when pretty_mode is active, else 1D text
            const int in_x = 10;
            const int in_y = top_y + 3;
            const int in_w = card_right - 20;
            if (lay.in_2d) {
                int max_px = 0;
                int pan_px = 0;
                if (lay.in_w_px > in_w) {
                    max_px = lay.in_w_px - in_w + 4;
                    if (focused) {
                        pan_px = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan_px > max_px) pan_px = max_px;
                    }
                }
                flint::gfx::Canvas cv = make_canvas(disp);
                calcPrettyRenderEx(&cv, e.expr, in_x, in_y, in_w, lay.in_h,
                                   pan_px, 0, PRETTY_ALIGN_LEFT, lay.in_small,
                                   flint::gfx::Color::Text, nullptr);
                disp->setClip(0, hist_y0, kW - 1, hist_y1);
                if (focused && pan_px > 0) {
                    disp->drawCharAscii(4, in_y + lay.in_h / 2 - 4, '<', 8U, kColMuted, bg);
                }
                if (lay.in_w_px > in_w && pan_px < max_px) {
                    disp->drawCharAscii(card_right - 8, in_y + lay.in_h / 2 - 4, '>', 8U, kColMuted, bg);
                }
                if (lay.in_h_px > lay.in_h) {
                    disp->drawCharAscii(card_right - 8, in_y + lay.in_h - 8, 'v', 8U, kColMuted, bg);
                }
            } else {
                const int vis_chars = in_w / 6;
                const int end_ch = static_cast<int>(strlen(e.expr)) + 2 - vis_chars;
                const int pan_ch = (focused && end_ch > 0) ? histPan(st, end_ch) : 0;
                disp->drawTextClipped(in_x, in_y, in_w, 12U,
                                      st->pretty_mode ? kColText : kColMuted, -1, e.expr + pan_ch);
                if (focused && pan_ch > 0) {
                    disp->drawCharAscii(4, in_y + 2, '<', 8U, kColMuted, bg);
                }
                if (end_ch > 0 && pan_ch < end_ch) {
                    disp->drawCharAscii(card_right - 8, in_y + 2, '>', 8U, kColMuted, bg);
                }
            }

            // Output result: baseline-aligned 2D math or crisp plain scalar / error text
            const int res_y = in_y + lay.in_h + 3;
            const int res_x = 22;
            const int res_w = card_right - 32;
            const uint16_t eq_col = e.displayError() ? kColDanger : kColAccent;
            const char eq_ch = e.visibleApprox() ? '~' : '=';

            if (lay.res_2d) {
                const int draw_top = (lay.res_h_px <= lay.res_h)
                                         ? (res_y + (lay.res_h - lay.res_h_px) / 2)
                                         : (res_y + 2);
                int eq_y = draw_top + lay.res_base - 10;
                if (eq_y < res_y) eq_y = res_y;
                if (lay.res_h >= 12 && eq_y + 12 > res_y + lay.res_h) {
                    eq_y = res_y + lay.res_h - 12;
                }
                disp->drawCharAscii(10, eq_y, eq_ch, 12U, eq_col, -1);

                int max_px = 0;
                int pan_px = 0;
                if (lay.res_w_px > res_w) {
                    max_px = lay.res_w_px - res_w + 4;
                    if (focused) {
                        pan_px = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan_px > max_px) pan_px = max_px;
                    }
                }
                flint::gfx::Canvas cv = make_canvas(disp);
                calcPrettyRenderEx(&cv, res_str, res_x, res_y, res_w, lay.res_h,
                                   pan_px, 0,
                                   (lay.res_w_px <= res_w) ? PRETTY_ALIGN_RIGHT : PRETTY_ALIGN_LEFT,
                                   lay.res_small, flint::gfx::Color::Ink, nullptr);
                disp->setClip(0, hist_y0, kW - 1, hist_y1);
                if (focused && pan_px > 0) {
                    disp->drawCharAscii(16, res_y + lay.res_h / 2 - 4, '<', 8U, kColMuted, bg);
                }
                if (lay.res_w_px > res_w && pan_px < max_px) {
                    disp->drawCharAscii(card_right - 8, res_y + lay.res_h / 2 - 4, '>', 8U, kColMuted, bg);
                }
                if (lay.res_h_px > lay.res_h) {
                    disp->drawCharAscii(card_right - 8, res_y + lay.res_h - 8, 'v', 8U, kColMuted, bg);
                }
            } else {
                const char *disp_res = res_str;
                if (!e.displayError() && st->pretty_mode &&
                    (strchr(res_str, '[') || strchr(res_str, '('))) {
                    calcFormatPlainDisplay(res_str, st->scratch, sizeof(st->scratch));
                    disp_res = st->scratch;
                }
                const int w16 = disp->measureTextPx(disp_res, 16U);
                const uint8_t fs = (!e.displayError() && w16 <= res_w) ? 16U : 12U;
                const int ry = res_y + (lay.res_h - static_cast<int>(fs)) / 2;
                const int eq_y = (fs == 16U) ? (res_y + (lay.res_h - 12) / 2 - 1)
                                             : (res_y + (lay.res_h - 12) / 2);
                disp->drawCharAscii(10, eq_y, eq_ch, 12U, eq_col, -1);

                const uint16_t rf = e.displayError() ? kColDanger : kColInk;
                const int disp_tw = (fs == 16U) ? w16 : disp->measureTextPx(disp_res, 12U);
                if (disp_tw <= res_w) {
                    disp->drawTextRight(card_right - 10, ry, fs, rf, -1, disp_res);
                } else {
                    const int cw = (fs == 16U) ? 8 : 6;
                    const int end_ch = static_cast<int>(strlen(disp_res)) + 2 - res_w / cw;
                    const int pan_ch = (focused && end_ch > 0) ? histPan(st, end_ch) : 0;
                    int cx0 = 0, cy0 = 0, cx1 = kW - 1, cy1 = kH - 1;
                    disp->getClip(cx0, cy0, cx1, cy1);
                    disp->setClip((cx0 > res_x) ? cx0 : res_x, cy0, cx1, cy1);
                    disp->drawTextClipped(res_x, ry, res_w, fs, rf, -1, disp_res + pan_ch);
                    disp->setClip(cx0, cy0, cx1, cy1);
                    if (focused && pan_ch > 0) {
                        disp->drawCharAscii(16, res_y + lay.res_h / 2 - 4, '<', 8U, kColMuted, bg);
                    }
                    if (end_ch > 0 && pan_ch < end_ch) {
                        disp->drawCharAscii(card_right - 8, res_y + lay.res_h / 2 - 4, '>', 8U, kColMuted, bg);
                    }
                }
            }
            cur_y = bot_y;
        }
        if (st->hist_hscroll > st->hist_end) st->hist_hscroll = st->hist_end;
        disp->resetClip();

        if (show_sb) {
            disp->drawScrollbar(kW - 5, hist_y0 + 2, avail_h - 4,
                                static_cast<uint32_t>(st->hist_count),
                                static_cast<uint32_t>(vis_cnt),
                                static_cast<uint32_t>(st->hist_scroll));
        }
    }

    drawCalcEditorBox(disp, st, ed_y, ed_h);
}

void drawSymbMode(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    disp->fillRect(0, kContentY, kW, kContentH, kColPaper);
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        const int ry = kSymbY0 + s * kSymbPitch;
        const bool sel = (st->symb_sel == s);
        const bool editing = (st->plot_editing_fx && st->plot_edit_slot == s);
        const bool pressed = (view.touch.pressed_item == kItemSymbBase + s);
        const bool en = st->plot_enabled[s];

        if (editing) {
            disp->drawRoundRectThick(kSymbX, ry, kSymbW, kSymbH, 4, kColAccent, kColWhite);
        } else {
            const uint16_t bg = pressed ? kColPressed : (sel ? kColAccentSoft : kColWhite);
            const uint16_t border = sel ? kColAccentBorder : kColBorder;
            disp->drawRoundRectR(kSymbX, ry, kSymbW, kSymbH, 4, border, bg);
            if (sel) {
                disp->fillRect(kSymbX, ry + 4, 3, kSymbH - 8, kColAccent);
            }
        }

        // 16x16 rounded curve checkbox
        disp->drawRoundRectR(kSymbX + 8, ry + 12, 16, 16, 3,
                             kColCurve[s], en ? kColCurve[s] : kColWhite);
        if (en) {
            disp->drawIcon16(kSymbX + 8, ry + 12, IconId::Check, kColWhite);
        }

        char tag[16];
        snprintf(tag, sizeof(tag), "f%d(x)=", s + 1);
        disp->drawTextBold(kSymbX + 32, ry + 15, 12U, kColCurve[s], tag);

        const char *txt = editing ? st->plot_edit.buf : st->plot_expr[s];
        const int expr_x = kSymbX + 76;
        const int expr_w = kSymbW - 86;
        if (editing) {
            const int off = (st->plot_edit.scroll < 0) ? 0 : st->plot_edit.scroll;
            disp->drawTextClipped(expr_x, ry + 15, expr_w, 12U, kColInk, -1, txt + off);
            if (st->cursor_visible) {
                const int cx = expr_x + editorCursorAdvance(st->plot_edit, off);
                if (cx >= expr_x && cx < kSymbX + kSymbW - 10) {
                    disp->fillRect(cx, ry + 11, 2, 18, kColAccent);
                }
            }
        } else {
            const bool empty = (!txt || !txt[0]);
            disp->drawTextClipped(expr_x, ry + 15, expr_w, 12U,
                                  empty ? kColMuted : kColInk, -1,
                                  empty ? ui_tr("(empty)", "(空)") : txt);
        }
    }
}

void drawTableMode(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    disp->fillRect(0, kContentY, kW, kContentH, kColPaper);
    const double step = calcTableStep(st);

    if (st->table_detail) {
        const int fn = calcPlotSlotEnabled(st, st->table_fn) ? st->table_fn : calcFirstActivePlotSlot(st);
        const double x = calcTableCoordinate(st->table_x0, step, st->table_row);
        char xb[32], yb[32];
        calcFormatCompactNum(x, xb, sizeof(xb));
        double y = 0.0;
        if (fn >= 0 && calcPlotEvalAtX(st, fn, x, &y)) calcFormatCompactNum(y, yb, sizeof(yb));
        else strcpy(yb, "undef");

        constexpr int cx = 16;
        constexpr int cy = kContentY + 18;
        constexpr int cw = kW - 32;
        constexpr int ch = 152;
        disp->drawRoundRectR(cx, cy, cw, ch, 4, kColBorderStrong, kColWhite);
        disp->fillRect(cx + 2, cy + 1, cw - 4, 3, (fn >= 0) ? kColCurve[fn] : kColAccent);
        char hdr[32];
        snprintf(hdr, sizeof(hdr), "f%d(x) Detail", fn >= 0 ? fn + 1 : 1);
        disp->drawTextBold(cx + 14, cy + 12, 16U, kColInk, hdr);
        disp->drawHLine(cx + 12, cx + cw - 13, cy + 34, kColBorder);
        disp->drawTextRaw(cx + 18, cy + 54, 12U, kColMuted, -1, "x =");
        disp->drawTextClipped(cx + 50, cy + 51, cw - 68, 16U, kColInk, -1, xb);
        disp->drawHLine(cx + 18, cx + cw - 19, cy + 84, kColGrid);
        disp->drawTextBold(cx + 18, cy + 102, 12U, (fn >= 0) ? kColCurve[fn] : kColMuted, "y =");
        disp->drawTextClipped(cx + 50, cy + 99, cw - 68, 16U, kColInk, -1, yb);
        return;
    }

    int cols[2] = {-1, -1};
    int n_cols = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS && n_cols < 2; ++s) {
        if (calcPlotSlotEnabled(st, s)) cols[n_cols++] = s;
    }
    if (n_cols == 0) cols[n_cols++] = 0;

    // Header bar
    disp->fillRect(0, kContentY, kW, kTableHdrH - 1, kColSurface);
    disp->drawHLine(0, kW - 1, kContentY + kTableHdrH - 1, kColBorder);
    disp->drawTextBold(10, kContentY + 6, 12U, kColInk, "x");
    const int col_x[2] = {112, 220};
    disp->drawVLine(104, kContentY, kSoftY - 1, kColGrid);
    disp->drawVLine(212, kContentY, kSoftY - 1, kColGrid);
    for (int c = 0; c < n_cols; ++c) {
        char hdr[16];
        snprintf(hdr, sizeof(hdr), "f%d(x)", cols[c] + 1);
        disp->drawTextBold(col_x[c], kContentY + 6, 12U, kColCurve[cols[c]], hdr);
    }

    const int vis = st->vp.table_vis_rows;
    for (int i = 0; i < vis; ++i) {
        const int ry = kTableY0 + i * kTableRowH;
        const bool focused = (i == 0);
        const bool pressed = (view.touch.pressed_item == kItemTableBase + i);
        const uint16_t bg = pressed ? kColPressed
                          : focused ? kColAccentSoft
                          : (i & 1) ? kColAltRow : kColWhite;
        disp->fillRect(0, ry, kW, kTableRowH - 1, bg);
        if (focused) {
            disp->fillRect(0, ry, 3, kTableRowH - 1, kColAccent);
        }
        disp->drawHLine(0, kW - 1, ry + kTableRowH - 1, kColBorder);
        disp->drawVLine(104, ry, ry + kTableRowH - 1, kColGrid);
        disp->drawVLine(212, ry, ry + kTableRowH - 1, kColGrid);

        const double x = calcTableCoordinate(st->table_x0, step, st->table_row + i);
        char xb[24];
        calcFormatCompactNum(x, xb, sizeof(xb));
        disp->drawTextClipped(10, ry + 7, 88, 12U, focused ? kColAccent : kColInk, -1, xb);
        for (int c = 0; c < n_cols; ++c) {
            char yb[24];
            double y = 0.0;
            if (calcPlotEvalAtX(st, cols[c], x, &y)) calcFormatCompactNum(y, yb, sizeof(yb));
            else strcpy(yb, "undef");
            disp->drawTextClipped(col_x[c], ry + 7, 94, 12U, kColInk, -1, yb);
        }
    }
}

void render(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    const uint8_t dirty = st->dirty_mask;
    st->dirty_mask = 0U;
    const bool toast_active =
        (st->toast_until_ms != 0U &&
         static_cast<int32_t>(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0);

    if (view.has_rendered && dirty != 0U && st->popup == POPUP_NONE &&
        !toast_active && !view.had_toast) {
        if ((dirty & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) == 0U) {
            if (dirty & CALC_DIRTY_TOP) drawTopBar(disp, view);
            if (dirty & CALC_DIRTY_SOFT) drawCalcSoftkeys(disp, view);
            disp->flush();
            return;
        }
        if (st->mode == MODE_CALC &&
            (dirty & ~(CALC_DIRTY_TOP | CALC_DIRTY_ED | CALC_DIRTY_SOFT)) == 0U) {
            const int ed_h = calcEditorBoxH(st);
            if (ed_h == view.last_ed_h && ed_h > 0) {
                if (dirty & CALC_DIRTY_TOP) drawTopBar(disp, view);
                if (dirty & CALC_DIRTY_ED) drawCalcEditorBox(disp, st, kSoftY - ed_h - 5, ed_h);
                if (dirty & CALC_DIRTY_SOFT) drawCalcSoftkeys(disp, view);
                disp->flush();
                return;
            }
        }
    }

    drawTopBar(disp, view);
    switch (st->mode) {
    case MODE_SYMB:    drawSymbMode(disp, view); break;
    case MODE_PLOT:    drawPlotMode(disp, st); break;
    case MODE_SYSPLOT: drawSysPlotMode(disp, st); break;
    case MODE_TABLE:   drawTableMode(disp, view); break;
    default:           drawCalcMode(disp, view); break;
    }
    if (st->popup != POPUP_NONE) {
        drawPopupOverlay(disp, view);
    }
    drawCalcSoftkeys(disp, view);

    if (toast_active) {
        disp->drawToast(st->toast_msg);
    }
    view.has_rendered = true;
    view.last_ed_h = (st->mode == MODE_CALC) ? calcEditorBoxH(st) : 0;
    view.had_toast = toast_active;
    disp->flush();
}

int keyToQuickIndex(uint32_t key) noexcept {
    switch (key) {
    case KEY_1: return 0; case KEY_2: return 1; case KEY_3: return 2;
    case KEY_4: return 3; case KEY_5: return 4; case KEY_6: return 5;
    case KEY_7: return 6; case KEY_8: return 7; case KEY_9: return 8;
    case KEY_0: return 9; default:    return -1;
    }
}

CalcEvent translateKey(PrimeCalcView &view, uint32_t key, bool is_repeat) {
    const CalcInputContext ctx = view.st.input_context();
    const bool shifted = view.mod.has_shift();

    if (ctx == CalcInputContext::HomeWait) {
        switch (key) {
        case KEY_APPS:
        case KEY_CAS:   return CalcEvent::simple(CalcEventKind::ReturnToCalc, false, is_repeat);
        case KEY_ON:
        case KEY_ESC:   return CalcEvent::simple(CalcEventKind::CancelOrBack, false, is_repeat);
        case KEY_HOME:  return CalcEvent::simple(CalcEventKind::GoHome, false, is_repeat);
        case KEY_UP:    return CalcEvent::simple(CalcEventKind::NavUp, false, is_repeat);
        case KEY_DOWN:  return CalcEvent::simple(CalcEventKind::NavDown, false, is_repeat);
        case KEY_LEFT:  return CalcEvent::simple(CalcEventKind::NavLeft, false, is_repeat);
        case KEY_RIGHT: return CalcEvent::simple(CalcEventKind::NavRight, false, is_repeat);
        default:        return CalcEvent::simple(CalcEventKind::None, false, is_repeat);
        }
    }
    if (!is_repeat && key == KEY_ON) {
        return CalcEvent::simple(shifted ? CalcEventKind::RequestShutdown : CalcEventKind::CancelOrBack, shifted, false);
    }
    if (!is_repeat && key == KEY_ESC) {
        return CalcEvent::simple(shifted ? CalcEventKind::ClearInput : CalcEventKind::CancelOrBack, shifted, false);
    }
    if (!is_repeat && key == KEY_HOME) return CalcEvent::simple(shifted ? CalcEventKind::OpenModes : CalcEventKind::GoHome, shifted, false);
    if (!is_repeat && key == KEY_APPS) return CalcEvent::simple(shifted ? CalcEventKind::ShowAboutToast : CalcEventKind::ReturnToCalc, shifted, false);
    if (!is_repeat && key == KEY_CAS)  return CalcEvent::simple(shifted ? CalcEventKind::OpenModes : CalcEventKind::OpenCas, shifted, false);
    if (!is_repeat && key == KEY_HELP) return CalcEvent::simple(shifted ? CalcEventKind::OpenEe : CalcEventKind::OpenHelp, shifted, false);
    if (!is_repeat && key == KEY_VIEWS) {
        return shifted ? CalcEvent::action(flint::input::CalcMathAction::Copy, true, false)
                       : CalcEvent::simple(CalcEventKind::OpenViews, false, false);
    }
    if (!is_repeat && key == KEY_MENU) {
        return shifted ? CalcEvent::action(flint::input::CalcMathAction::Paste, true, false)
                       : CalcEvent::simple(CalcEventKind::OpenMenu, false, false);
    }
    if (!is_repeat && key == KEY_SYMB) return CalcEvent::simple(CalcEventKind::OpenSymb, shifted, false);
    if (!is_repeat && key == KEY_PLOT) return CalcEvent::simple(CalcEventKind::OpenPlot, shifted, false);
    if (!is_repeat && key == KEY_NUM)  return CalcEvent::simple(CalcEventKind::OpenTable, shifted, false);

    // Check Alpha character mapping before F1..F6 / popup keys so printed orange legends type text.
    if (!shifted && view.mod.alpha() != AlphaMode::None) {
        const char ch = flint::pal::keymap::alpha_char(key, view.mod.alpha() == AlphaMode::Upper);
        if (ch != 0) return CalcEvent::text(ch, false, is_repeat);
    }

    switch (key) {
    case KEY_F1: return CalcEvent::soft(0U, shifted, is_repeat);
    case KEY_F2: return CalcEvent::soft(1U, shifted, is_repeat);
    case KEY_F3: return CalcEvent::soft(2U, shifted, is_repeat);
    case KEY_F4: return CalcEvent::soft(3U, shifted, is_repeat);
    case KEY_F5: return CalcEvent::soft(4U, shifted, is_repeat);
    case KEY_F6: return CalcEvent::soft(5U, shifted, is_repeat);
    case KEY_UP:        return CalcEvent::simple(CalcEventKind::NavUp, shifted, is_repeat);
    case KEY_DOWN:      return CalcEvent::simple(CalcEventKind::NavDown, shifted, is_repeat);
    case KEY_LEFT:      return CalcEvent::simple(CalcEventKind::NavLeft, shifted, is_repeat);
    case KEY_RIGHT:     return CalcEvent::simple(CalcEventKind::NavRight, shifted, is_repeat);
    case KEY_ENTER:     return CalcEvent::simple(shifted ? CalcEventKind::ConfirmAlt : CalcEventKind::Confirm, shifted, is_repeat);
    case KEY_BACKSPACE: return CalcEvent::simple(CalcEventKind::Backspace, shifted, is_repeat);
    default: break;
    }

    if (ctx == CalcInputContext::FilterSearch && !shifted) {
        if (key == KEY_SPACE) return CalcEvent::text(' ', shifted, is_repeat);
        const char ch = flint::pal::keymap::alpha_char(key, false);
        if (ch >= 'a' && ch <= 'z') return CalcEvent::text(ch, shifted, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, shifted, is_repeat);
    }

    if (key == KEY_TEMPLATE) {
        return CalcEvent::simple(shifted ? CalcEventKind::OpenEe : CalcEventKind::OpenTemplates, shifted, is_repeat);
    }
    if (key == KEY_COMMA && shifted) {
        return CalcEvent::simple(CalcEventKind::OpenPretty, true, is_repeat);
    }
    if (!shifted && view.mod.alpha() == AlphaMode::None) {
        if (key == KEY_MATH) return CalcEvent::simple(CalcEventKind::OpenCatalog, false, is_repeat);
        if (key == KEY_VARS) return CalcEvent::simple(CalcEventKind::OpenVars, false, is_repeat);
    }

    if (ctx == CalcInputContext::NavOrQuick) {
        if (key == KEY_PLUS) return CalcEvent::simple(CalcEventKind::ZoomIn, shifted, is_repeat);
        if (key == KEY_SUBTRACTION) return CalcEvent::simple(CalcEventKind::ZoomOut, shifted, is_repeat);
        const int qi = keyToQuickIndex(key);
        if (qi >= 0) return CalcEvent::quick(static_cast<uint8_t>(qi), shifted, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, shifted, is_repeat);
    }

    return CalcEvent::action(flint::pal::keymap::calc_action(key, shifted), shifted, is_repeat);
}

void applyStep(PrimeCalcView &view, const CalcStepResult &res) {
    if (res.clear_shift) view.mod.consume_shift();
    if (res.clear_alpha) view.mod.clear_alpha();
    if (res.effects & CALC_FX_NOTIFY_ACTIVITY) SystemNotifyUserActivity();
    if (res.effects & CALC_FX_DRAW_HOME_OVERLAY) {
        uint32_t ok = KEY_HOME;
        if (res.home_overlay_key == CALC_HOME_KEY_RIGHT) ok = KEY_RIGHT;
        else if (res.home_overlay_key == CALC_HOME_KEY_LEFT) ok = KEY_LEFT;
        else if (res.home_overlay_key == CALC_HOME_KEY_UP) ok = KEY_UP;
        else if (res.home_overlay_key == CALC_HOME_KEY_DOWN) ok = KEY_DOWN;
        SystemDrawCalcHome(ok, view.st.home_cancel);
    }
    if (res.check_auto_off && SystemCheckAutoPowerOff()) {
        view.st.exit_code = CALC_EXIT_SHUTDOWN;
        view.st.running = false;
    }
}

int hitTestHistRect(const PrimeCalcView &view, int ty) noexcept {
    for (int i = 0; i < view.hist_rect_count; ++i) {
        if (ty >= view.hist_rects[i].y0 && ty < view.hist_rects[i].y1) {
            return i;
        }
    }
    return -1;
}

int hitTestSymbRow(int x, int y) noexcept {
    if (x < kSymbX || x >= kSymbX + kSymbW) return -1;
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        const int ry = kSymbY0 + s * kSymbPitch;
        if (y >= ry && y < ry + kSymbH) return s;
    }
    return -1;
}

int hitTestTableRow(const CalcState *st, int y) noexcept {
    if (st->table_detail || y < kTableY0 || y >= kSoftY) return -1;
    const int row = (y - kTableY0) / kTableRowH;
    if (row < 0 || row >= st->vp.table_vis_rows) return -1;
    return row;
}

void handleTouch(PrimeCalcView &view, const flint::pal::TouchEvent &te) {
    CalcState *st = &view.st;
    SystemNotifyUserActivity();

    if (te.kind == flint::pal::TouchKind::Down) {
        view.touch.reset();
        view.touch.active = true;
        view.touch.start_x = view.touch.last_x = te.x;
        view.touch.start_y = view.touch.last_y = te.y;
        view.touched_plot = false;
        view.touched_pretty = false;
        view.popup_pressed_id = -1;

        const int sk = PrimeDisplay::hitTestSoftkey(te.x, te.y);
        if (sk >= 0) {
            view.touch.pressed_softkey = sk;
            st->dirty_mask |= CALC_DIRTY_SOFT;
            return;
        }

        if (st->popup == POPUP_PRETTY &&
            te.x >= kPrettyX && te.x < kPrettyX + kPrettyW &&
            te.y >= kPrettyY && te.y < kPrettyY + kPrettyH) {
            view.touched_pretty = true;
            view.last_pretty_tx = te.x;
            view.last_pretty_ty = te.y;
            return;
        }

        if (st->popup != POPUP_NONE) {
            view.popup_pressed_id = hitTestPopupItem(view, te.x, te.y);
            if (view.popup_pressed_id != -1) {
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }

        if (st->mode == MODE_PLOT && te.y >= kPlotY0 && te.y <= kPlotY1) {
            view.touched_plot = true;
            CalcEvent ev{};
            ev.kind = CalcEventKind::TraceSetCol;
            ev.dx = te.x;
            applyStep(view, st->dispatch(ev));
            return;
        }

        if (st->mode == MODE_SYMB) {
            const int row = hitTestSymbRow(te.x, te.y);
            if (row >= 0) {
                view.touch.pressed_item = kItemSymbBase + row;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }

        if (st->mode == MODE_TABLE && !st->table_detail) {
            const int row = hitTestTableRow(st, te.y);
            if (row >= 0) {
                view.touch.pressed_item = kItemTableBase + row;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }

        if (st->mode == MODE_CALC) {
            const int ed_y = kSoftY - calcEditorBoxH(st) - 5;
            if (te.y >= ed_y) {
                view.touch.pressed_item = kItemEditor;
            } else {
                const int hi = hitTestHistRect(view, te.y);
                if (hi >= 0) {
                    view.touch.pressed_item = kItemHistBase + hi;
                    st->dirty_mask = CALC_DIRTY_FULL;
                }
            }
        }
        return;
    }

    if (te.kind == flint::pal::TouchKind::Move) {
        if (view.touched_plot && st->popup == POPUP_NONE && st->mode == MODE_PLOT) {
            CalcEvent ev{};
            ev.kind = CalcEventKind::TraceSetCol;
            ev.dx = te.x;
            applyStep(view, st->dispatch(ev));
            return;
        }
        if (view.touched_pretty && st->popup == POPUP_PRETTY) {
            const int dx = te.x - view.last_pretty_tx;
            const int dy = te.y - view.last_pretty_ty;
            view.last_pretty_tx = te.x;
            view.last_pretty_ty = te.y;
            const int lim_x = (st->pretty_bounds.width > st->vp.pretty_w)
                                  ? (st->pretty_bounds.width - st->vp.pretty_w + 8) : 0;
            const int lim_y = (st->pretty_bounds.height > st->pretty_last_res_h)
                                  ? (st->pretty_bounds.height - st->pretty_last_res_h + 8) : 0;
            int nx = st->pretty_pan_x - dx;
            int ny = st->pretty_pan_y - dy;
            if (nx < 0) nx = 0;
            if (nx > lim_x) nx = lim_x;
            if (ny < 0) ny = 0;
            if (ny > lim_y) ny = lim_y;
            if (nx != st->pretty_pan_x || ny != st->pretty_pan_y) {
                st->pretty_pan_x = nx;
                st->pretty_pan_y = ny;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }
        if (!view.touch.active) return;

        const int dx = abs(te.x - view.touch.start_x);
        const int dy = abs(te.y - view.touch.start_y);
        const int step_dy = te.y - view.touch.last_y;
        view.touch.last_x = te.x;
        view.touch.last_y = te.y;

        if (!view.touch.dragging && (dx > 8 || dy > 8)) {
            view.touch.dragging = true;
            if (view.touch.pressed_softkey >= 0 || view.touch.pressed_item >= 0 ||
                view.popup_pressed_id != -1) {
                view.touch.pressed_softkey = -1;
                view.touch.pressed_item = -1;
                view.popup_pressed_id = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
        }
        if (view.touch.dragging) {
            view.touch.drag_accum_y += step_dy;
            constexpr int kScrollStep = 24;
            if (st->popup == POPUP_LIST && st->grid.editing && !st->grid.confirm) {
                while (view.touch.drag_accum_y <= -kScrollStep) {
                    view.touch.drag_accum_y += kScrollStep;
                    applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavDown)));
                }
                while (view.touch.drag_accum_y >= kScrollStep) {
                    view.touch.drag_accum_y -= kScrollStep;
                    applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavUp)));
                }
            } else if (st->popup == POPUP_NONE && st->mode == MODE_TABLE && !st->table_detail) {
                while (view.touch.drag_accum_y <= -kScrollStep) {
                    view.touch.drag_accum_y += kScrollStep;
                    applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavDown)));
                }
                while (view.touch.drag_accum_y >= kScrollStep) {
                    view.touch.drag_accum_y -= kScrollStep;
                    applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavUp)));
                }
            } else if (st->popup == POPUP_NONE && st->mode == MODE_CALC && st->hist_count > 0) {
                while (view.touch.drag_accum_y <= -kScrollStep) {
                    view.touch.drag_accum_y += kScrollStep;
                    if (st->hist_focus >= 0) {
                        applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavDown)));
                    }
                }
                while (view.touch.drag_accum_y >= kScrollStep) {
                    view.touch.drag_accum_y -= kScrollStep;
                    if (st->hist_focus < 0) {
                        st->hist_focus = st->hist_count - 1;
                        st->hist_hscroll = 0;
                        calcHistEnsureVisible(st);
                        st->dirty_mask = CALC_DIRTY_FULL;
                    } else {
                        applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavUp)));
                    }
                }
            }
        }
        return;
    }

    if (te.kind == flint::pal::TouchKind::Up) {
        const int was_sk = view.touch.pressed_softkey;
        const int was_item = view.touch.pressed_item;
        const int was_popup_item = view.popup_pressed_id;
        const bool was_drag = view.touch.dragging;
        const bool was_plot = view.touched_plot;
        const bool was_pretty = view.touched_pretty;
        view.touch.reset();
        view.popup_pressed_id = -1;
        view.touched_plot = false;
        view.touched_pretty = false;
        if (was_plot || was_pretty) return;

        st->dirty_mask = CALC_DIRTY_FULL;
        if (was_drag) return;

        if (was_sk >= 0 && PrimeDisplay::hitTestSoftkey(te.x, te.y) == was_sk) {
            applyStep(view, st->dispatch(CalcEvent::soft(static_cast<uint8_t>(was_sk), view.mod.has_shift())));
            return;
        }

        if (st->popup != POPUP_NONE) {
            CalcEvent ev{};
            const auto res = handlePopupTouch(view, te.x, te.y, was_popup_item, ev);
            if (res == PopupTouchKind::DispatchEvent) {
                applyStep(view, st->dispatch(ev));
            }
            if (res != PopupTouchKind::Ignored) {
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }

        if (st->mode == MODE_SYMB) {
            const int row = hitTestSymbRow(te.x, te.y);
            if (row >= 0 && was_item == kItemSymbBase + row) {
                if (te.x < 40 && !st->plot_editing_fx) {
                    st->symb_sel = row;
                    applyStep(view, st->dispatch(CalcEvent::soft(1U, false)));
                } else if (st->symb_sel == row && !st->plot_editing_fx) {
                    applyStep(view, st->dispatch(CalcEvent::soft(0U, false)));
                } else {
                    st->symb_sel = row;
                    st->dirty_mask = CALC_DIRTY_FULL;
                }
            }
            return;
        }

        if (st->mode == MODE_TABLE && !st->table_detail) {
            const int row = hitTestTableRow(st, te.y);
            if (row >= 0 && was_item == kItemTableBase + row) {
                if (row == 0) {
                    applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::OpenTable)));
                } else {
                    for (int k = 0; k < row; ++k) {
                        applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::NavDown)));
                    }
                }
            }
            return;
        }

        if (st->mode == MODE_CALC) {
            const int ed_y = kSoftY - calcEditorBoxH(st) - 5;
            if (was_item == kItemEditor && te.y >= ed_y) {
                st->hist_focus = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            } else if (was_item >= kItemHistBase && was_item < kItemHistBase + view.hist_rect_count) {
                const int hi = hitTestHistRect(view, te.y);
                if (hi == was_item - kItemHistBase) {
                    const int target_idx = view.hist_rects[hi].idx;
                    if (st->hist_focus == target_idx) {
                        applyStep(view, st->dispatch(CalcEvent::simple(CalcEventKind::OpenPretty)));
                    } else {
                        st->hist_focus = target_idx;
                        st->hist_hscroll = 0;
                        calcHistEnsureVisible(st);
                        st->dirty_mask = CALC_DIRTY_FULL;
                    }
                }
            }
        }
    }
}

}  // namespace

int RunPrimeCalc(flint::prime::PrimeDisplay *disp) {
    if (!disp || !disp->hasBuffer()) return CALC_EXIT_HOME;
    void *raw = malloc(sizeof(PrimeCalcView));
    if (!raw) {
        disp->drawModalCard(ui_tr("Out of Memory", "内存不足"),
                            ui_tr("Returning to desktop", "正在返回桌面"));
        flint::pal::os::sleep_ms(1000);
        return CALC_EXIT_HOME;
    }

    auto *view = new (raw) PrimeCalcView();
    CalcState *st = &view->st;
    st->init(makePrimeViewport());
    if (!st->start_engine()) {
        disp->drawModalCard(ui_tr("CAS Error", "CAS 启动失败"),
                            ui_tr("Returning to desktop", "正在返回桌面"));
        flint::pal::os::sleep_ms(1000);
        view->~PrimeCalcView();
        free(view);
        return CALC_EXIT_HOME;
    }

    flint::pal::input::drain();
    flint::pal::touch::drain();
    render(disp, *view);

    flint::input::KeyRepeater<uint32_t, 0xFFFFU> repeater(CALC_KEY_REPEAT_DELAY_MS,
                                                          CALC_KEY_REPEAT_RATE_MS);

    while (st->running) {
        flint::pal::sysinfo::poll_events();
        if (flint::pal::power::should_quit()) {
            st->exit_code = CALC_EXIT_SHUTDOWN;
            st->running = false;
            break;
        }
        flint::pal::os::check_ui_suspend_point();
        if (!st->engine.isRunning()) break;

        flint::pal::KeyEvent kev{};
        while (st->running && flint::pal::input::pop_event(kev)) {
            const uint32_t key = static_cast<uint32_t>(kev.key);
            if (!kev.pressed) {
                repeater.release(key);
                continue;
            }
            if (key == KEY_SHIFT) {
                view->mod.toggle_primary_shift();
                st->dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_SOFT;
                continue;
            }
            if (key == KEY_ALPHA) {
                if (view->mod.has_shift()) view->mod.toggle_lower_alpha();
                else view->mod.cycle_alpha();
                st->dirty_mask |= CALC_DIRTY_TOP;
                continue;
            }
            applyStep(*view, st->dispatch(translateKey(*view, key, false)));
            if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN ||
                key == KEY_BACKSPACE || key == KEY_PLUS || key == KEY_SUBTRACTION) {
                repeater.press(key, flint::pal::os::ticks_ms());
            } else {
                repeater.cancel();
            }
        }

        flint::pal::TouchEvent tev{};
        while (st->running && flint::pal::touch::pop_event(tev)) {
            handleTouch(*view, tev);
        }

        if (repeater.active() &&
            repeater.poll(flint::pal::os::ticks_ms(), flint::pal::input::is_key_down(repeater.held()))) {
            applyStep(*view, st->dispatch(translateKey(*view, repeater.held(), true)));
        }

        st->poll_engine();
        if (st->home_wait && !st->eval_pending) break;
        applyStep(*view, st->tick(flint::pal::os::ticks_ms(), flint::pal::power::rtc_get_sec()));

        if (st->dirty_mask != 0U) {
            render(disp, *view);
        }
        flint::pal::os::sleep_ms(12);
    }

    st->save_and_cleanup();
    const int ret = st->exit_code;
    view->~PrimeCalcView();
    free(view);
    return ret;
}
