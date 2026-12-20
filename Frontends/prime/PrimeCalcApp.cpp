/**
 * @file Frontends/prime/PrimeCalcApp.cpp
 * @brief HP Prime 320x240 RGB565 Calc frontend in authentic HP 39GII style.
 */
#include "PrimeCalcApp.h"
#include "PrimeCalcInternal.hpp"

#include "CalcEE.h"
#include "CalcStats.h"
#include "CalcSysPlot.h"
#include "SystemConfig.h"
#include "UI_Language.h"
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

CalcViewport makePrimeViewport() {
    CalcViewport vp{};
    vp.plot_w = kPlotW;
    vp.plot_h = kPlotH;
    vp.ed_vis_chars = 50;
    vp.symb_vis_chars = 46;
    vp.hist_visible = 5;
    vp.menu_rows = 7;
    vp.catalog_rows = 7;
    vp.ee_vis_rows = 6;
    vp.vars_vis_rows = 7;
    vp.list_vis_rows = 7;
    vp.plot_calc_vis_rows = 7;
    vp.table_vis_rows = 9;
    vp.nat_min_h = 24;
    vp.nat_max_h = 80;
    vp.linear_ed_h = 22;
    vp.softkey_y = kSoftY;
    vp.pretty_w = kPrettyW;
    vp.pretty_h = kPrettyH;
    return vp;
}

const char *modeLabel(CalcMode m) noexcept {
    switch (m) {
    case MODE_PLOT:    return "Plot";
    case MODE_TABLE:   return "Num";
    case MODE_SYMB:    return "Symb";
    case MODE_SYSPLOT: return "Sys";
    default:           return "CAS";
    }
}

void drawTopBar(PrimeDisplay *disp, const PrimeCalcView &view) {
    const CalcState &st = view.st;
    disp->setClip(0, kTopY, kW - 1, kTopY + kTopH - 1);
    disp->fillRect(0, kTopY, kW, kTopH, kColInk);

    // Inverted minimal mode label matching 39GII Calc chrome.
    disp->fillRect(4, kTopY + 3, 34, 14, kColWhite);
    disp->drawTextCentered(4, kTopY + 6, 34, 8, kColInk, -1, modeLabel(st.mode));

    disp->drawTextRaw(44, kTopY + 6, 8, kColPillBg, -1, st.deg_mode ? "DEG" : "RAD");
    disp->drawTextRaw(70, kTopY + 6, 8, st.approx_mode ? kColWhite : kColPillBg, -1,
                      st.approx_mode ? "DEC" : "EXACT");

    int badge_x = 110;
    if (view.mod.has_shift()) {
        disp->fillRect(badge_x, kTopY + 3, 18, 14, kColShift);
        disp->drawTextCentered(badge_x, kTopY + 6, 18, 8, kColBlack, -1, "SH");
        badge_x += 22;
    }
    if (view.mod.has_alpha()) {
        disp->fillRect(badge_x, kTopY + 3, 18, 14, kColPillBg);
        disp->drawTextCentered(badge_x, kTopY + 6, 18, 8, kColBlack, -1,
                               view.mod.alpha() == AlphaMode::Upper ? "AZ" : "az");
        badge_x += 22;
    }
    if (st.engine.isBusy()) {
        const char *dots[3] = {".", "..", "..."};
        disp->drawTextRaw(badge_x, kTopY + 6, 8, kColWhite, -1, dots[st.busy_anim % 3U]);
    }

    const uint32_t sec = flint::pal::power::rtc_get_sec();
    char cbuf[12];
    snprintf(cbuf, sizeof(cbuf), "%02lu:%02lu",
             static_cast<unsigned long>((sec / 3600U) % 24U),
             static_cast<unsigned long>((sec / 60U) % 60U));
    disp->drawTextRight(kW - 6, kTopY + 6, 8, kColWhite, -1, cbuf);
    disp->resetClip();
}

void drawCalcSoftkeys(PrimeDisplay *disp, const PrimeCalcView &view) {
    const CalcState *st = &view.st;
    const bool zh = isZh();
    const bool shifted = view.mod.has_shift();
    const char *labels[6] = {"", "", "", "", "", ""};
    int active_idx = -1;
    bool dim_others = false;

    if (st->popup == POPUP_VIEWS) {
        labels[4] = zh ? "打开" : "Open";
        labels[5] = zh ? "返回" : "Back";
        active_idx = 4;
    } else if (st->popup == POPUP_CONFIRM) {
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "取消" : "Cancel";
        active_idx = 5;
    } else if (gridPopup(st->popup)) {
        const GridEditor &ed = st->grid;
        const bool mat = ed.data.matrix;
        if (ed.confirm) {
            labels[4] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "跳过" : "Omit")
                      : ed.editing ? (zh ? "放弃" : "Discard") : (zh ? "清空" : "Clear");
            labels[5] = ed.confirm == GRID_PROMPT_OMIT ? (zh ? "编辑" : "Edit") : (zh ? "取消" : "Cancel");
            active_idx = 5;
        } else if (ed.stats && !ed.pending) {
            const bool paired = (ed.report.ySlot != 0);
            labels[0] = paired ? (ed.stats == STAT_BOX_X ? (zh ? "箱线X" : "BoxX") : "X") : (zh ? "统计" : "Stats");
            labels[1] = paired ? (ed.stats == STAT_BOX_Y ? (zh ? "箱线Y" : "BoxY") : "Y") : (zh ? "箱线" : "Box");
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
                            : (shifted ? (zh ? "插入" : "Insert") : (zh ? "追加" : "Add"));
            labels[1] = !ed.editing ? (zh ? "清空" : "Clear")
                      : mat ? (shifted ? (zh ? "减列" : "Col-") : (zh ? "增列" : "Col+"))
                            : (shifted ? (zh ? "删除" : "Del") : (zh ? "删除" : "Del"));
            labels[2] = mat ? matOpLabel(ed.op) : listOpLabel(ed.op);
            const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
            labels[3] = save_first ? (zh ? "存插" : "S+Ins") : (zh ? "插入" : "Ins");
            labels[4] = ed.editing && !shifted ? (zh ? "保存" : "Save")
                      : save_first ? (zh ? "存算" : "S+Eval") : (zh ? "求值" : "Eval");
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
        active_idx = 5;
    } else if (st->popup == POPUP_HELP) {
        labels[0] = (st->help_page == 0) ? (zh ? "下页" : "Next>") : (zh ? "上页" : "<Prev");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_PLOT_CALC) {
        labels[4] = zh ? "确定" : "OK";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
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
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_TMPL) {
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
    } else if (st->popup == POPUP_CATALOG) {
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = zh ? "清空" : "Clr";
        labels[3] = zh ? "翻页" : "Page";
        labels[4] = zh ? "插入" : "Ins";
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 5;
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
        labels[1] = zh ? "到计算" : "ToCalc";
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
        active_idx = 0;
    } else if (st->hist_focus >= 0) {
        labels[0] = zh ? "取式" : "CopyE";
        labels[1] = zh ? "取果" : "CopyR";
        labels[2] = st->hist[st->hist_focus].canFlip() ? "F<>D" : "";
        labels[3] = "2D";
        labels[4] = zh ? "删除" : "Del";
        labels[5] = zh ? "编辑" : "Edit";
    } else {
        labels[0] = "CAS";
        labels[1] = zh ? "函数" : "Func";
        labels[2] = "F<>D";
        labels[3] = st->deg_mode ? "DEG" : "RAD";
        labels[4] = zh ? "菜单" : "Menu";
        labels[5] = zh ? "绘图" : "Plot";
    }

    disp->drawSoftkeyBar(labels, active_idx, dim_others);
}

int measureHistHeight(CalcState *st, const CalcHistEntry &e) {
    const char *res_str = e.visibleResult(st->live_matrix);
    CalcPrettyBounds pb{};
    if (st->pretty_mode && !e.displayError() &&
        calcPrettyMeasure(res_str, true, &pb) && pb.ok) {
        int h = 18 + pb.height + 6;
        if (h < 34) h = 34;
        if (h > 68) h = 68;
        return h;
    }
    return 34;
}

void drawCalcMode(PrimeDisplay *disp, CalcState *st) {
    disp->fillRect(0, kContentY, kW, kContentH, kColWhite);

    const int ed_h = calcEditorBoxH(st);
    const int ed_y = kSoftY - ed_h - 3;
    const int hist_y1 = ed_y - 3;

    // History entries drawn bottom-up on clean 39GII paper with 1px rules.
    disp->setClip(0, kContentY, kW - 1, hist_y1);
    int cur_y = hist_y1;
    const int start_idx = st->hist_count - 1 - st->hist_scroll;
    for (int i = start_idx; i >= 0 && cur_y > kContentY; --i) {
        const CalcHistEntry &e = st->hist[i];
        const bool focused = (st->hist_focus == i);
        const char *res_str = e.visibleResult(st->live_matrix);
        const int h = measureHistHeight(st, e);
        const int top_y = cur_y - h;

        if (focused) {
            disp->fillRect(0, top_y, kW, h, kColSurface);
            disp->fillRect(0, top_y, 3, h, kColInk);
        }
        disp->drawHLine(0, kW - 1, cur_y, kColBorder);

        disp->drawTextClipped(8, top_y + 4, kW - 16, 8, kColMuted, -1, e.expr);

        const int res_y = top_y + 15;
        disp->drawCharAscii(8, res_y + 4, e.visibleApprox() ? '~' : '=', 8, kColMuted, -1);

        CalcPrettyBounds pb{};
        if (st->pretty_mode && !e.displayError() &&
            calcPrettyMeasure(res_str, true, &pb) && pb.ok && pb.height <= h - 18) {
            flint::gfx::Canvas cv = make_canvas(disp);
            calcPrettyRenderEx(&cv, res_str, 20, res_y, kW - 28, h - 17,
                               0, 0, PRETTY_ALIGN_RIGHT, true,
                               flint::gfx::Color::Ink, nullptr);
            disp->setClip(0, kContentY, kW - 1, hist_y1);
        } else {
            disp->drawTextRight(kW - 8, res_y + 2, 12,
                                e.displayError() ? kColDanger : kColInk, -1, res_str);
        }
        cur_y = top_y;
    }
    disp->resetClip();

    // Active input editor box matching 39GII crisp ink frame.
    const bool ed_focus = (st->hist_focus < 0 && st->popup == POPUP_NONE);
    disp->drawRect(4, ed_y, kW - 8, ed_h, ed_focus ? kColInk : kColBorder, kColWhite);
    if (calcUseNaturalEditor(st)) {
        flint::gfx::Canvas cv = make_canvas(disp);
        st->nat.render(&cv, 6, ed_y + 1, kW - 12, ed_h - 2,
                       ed_focus, st->cursor_visible && !st->engine.isBusy());
    } else {
        const CalcEditor &ed = st->editor;
        const int off = (ed.scroll < 0) ? 0 : ed.scroll;
        disp->drawTextClipped(10, ed_y + (ed_h - 8) / 2, kW - 20, 8, kColInk, -1, ed.buf + off);
        if (ed_focus && st->cursor_visible) {
            const int cx = 10 + (ed.cursor - off) * 6;
            if (cx >= 8 && cx < kW - 8) disp->drawVLine(cx, ed_y + 4, ed_y + ed_h - 5, kColInk);
        }
    }
}

void drawSymbMode(PrimeDisplay *disp, CalcState *st) {
    disp->fillRect(0, kContentY, kW, kContentH, kColWhite);
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        const int ry = kContentY + 12 + s * 42;
        const bool sel = (st->symb_sel == s);
        const bool editing = (st->plot_editing_fx && st->plot_edit_slot == s);
        const bool en = st->plot_enabled[s];

        if (sel && !editing) {
            disp->drawRoundRect(8, ry, kW - 16, 36, kColInk, kColFocusBg);
        } else if (editing) {
            disp->drawRoundRect(8, ry, kW - 16, 36, kColInk, kColSurface);
        } else {
            disp->drawRoundRect(8, ry, kW - 16, 36, kColBorder, (s & 1) ? kColAltRow : kColWhite);
        }

        // 10x10 scientific curve color swatch.
        disp->drawRect(16, ry + 13, 10, 10, kColCurve[s], en ? kColCurve[s] : kColWhite);

        char tag[16];
        snprintf(tag, sizeof(tag), "f%d(x)=", s + 1);
        const uint16_t fg = (sel && !editing) ? kColWhite : kColInk;
        const uint16_t muted = (sel && !editing) ? kColPillBg : kColMuted;
        disp->drawTextRaw(32, ry + 12, 12, fg, -1, tag);

        const char *txt = editing ? st->plot_edit.buf : st->plot_expr[s];
        disp->drawTextClipped(76, ry + 12, kW - 92, 12,
                              (txt && txt[0]) ? fg : muted, -1,
                              (txt && txt[0]) ? txt : (editing ? "_" : ui_tr("(empty)", "(空)")));
        if (editing && st->cursor_visible) {
            const int cx = 76 + st->plot_edit.cursor * 6;
            if (cx >= 76 && cx < kW - 14) disp->drawVLine(cx, ry + 10, ry + 26, kColInk);
        }
    }
}

void drawTableMode(PrimeDisplay *disp, CalcState *st) {
    disp->fillRect(0, kContentY, kW, kContentH, kColWhite);
    const double step = calcTableStep(st);

    if (st->table_detail) {
        const int fn = calcPlotSlotEnabled(st, st->table_fn) ? st->table_fn : calcFirstActivePlotSlot(st);
        const double x = calcTableCoordinate(st->table_x0, step, st->table_row);
        char xb[32], yb[32];
        calcFormatCompactNum(x, xb, sizeof(xb));
        double y = 0.0;
        if (fn >= 0 && calcPlotEvalAtX(st, fn, x, &y)) calcFormatCompactNum(y, yb, sizeof(yb));
        else strcpy(yb, "undef");
        disp->drawRect(12, kContentY + 18, kW - 24, 152, kColInk, kColWhite);
        disp->fillRect(13, kContentY + 19, kW - 26, 20, kColInk);
        char hdr[32];
        snprintf(hdr, sizeof(hdr), "f%d(x) Detail", fn >= 0 ? fn + 1 : 1);
        disp->drawTextRaw(20, kContentY + 24, 12, kColWhite, -1, hdr);
        disp->drawTextRaw(24, kContentY + 58, 12, kColMuted, -1, "x =");
        disp->drawTextRaw(62, kContentY + 58, 12, kColInk, -1, xb);
        disp->drawTextRaw(24, kContentY + 94, 12, fn >= 0 ? kColCurve[fn] : kColMuted, -1, "y =");
        disp->drawTextRaw(62, kContentY + 94, 12, kColInk, -1, yb);
        return;
    }

    // Multi-column header strip matching 39GII NUM table.
    int cols[2] = {-1, -1};
    int n_cols = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS && n_cols < 2; ++s) {
        if (calcPlotSlotEnabled(st, s)) cols[n_cols++] = s;
    }
    if (n_cols == 0) cols[n_cols++] = 0;

    disp->fillRect(0, kContentY, kW, 19, kColSurface);
    disp->drawHLine(0, kW - 1, kContentY + 19, kColBorder);
    disp->drawTextRaw(10, kContentY + 6, 8, kColInk, -1, "x");
    const int col_x[2] = {112, 216};
    for (int c = 0; c < n_cols; ++c) {
        char hdr[16];
        snprintf(hdr, sizeof(hdr), "f%d(x)", cols[c] + 1);
        disp->drawTextRaw(col_x[c], kContentY + 6, 8, kColCurve[cols[c]], -1, hdr);
    }

    const int vis = st->vp.table_vis_rows;
    constexpr int rh = 19;
    for (int i = 0; i < vis; ++i) {
        const int ry = kContentY + 20 + i * rh;
        const bool focused = (i == 0);
        if (focused) disp->fillRect(0, ry, kW, rh, kColFocusBg);
        else if (i & 1) disp->fillRect(0, ry, kW, rh, kColAltRow);

        const uint16_t fg = focused ? kColWhite : kColInk;
        const double x = calcTableCoordinate(st->table_x0, step, st->table_row + i);
        char xb[24];
        calcFormatCompactNum(x, xb, sizeof(xb));
        disp->drawTextClipped(10, ry + 6, 94, 8, fg, -1, xb);
        for (int c = 0; c < n_cols; ++c) {
            char yb[24];
            double y = 0.0;
            if (calcPlotEvalAtX(st, cols[c], x, &y)) calcFormatCompactNum(y, yb, sizeof(yb));
            else strcpy(yb, "undef");
            disp->drawTextClipped(col_x[c], ry + 6, 96, 8, fg, -1, yb);
        }
    }
}

void render(PrimeDisplay *disp, PrimeCalcView &view) {
    CalcState *st = &view.st;
    st->dirty_mask = 0U;
    drawTopBar(disp, view);
    switch (st->mode) {
    case MODE_SYMB:    drawSymbMode(disp, st); break;
    case MODE_PLOT:    drawPlotMode(disp, st); break;
    case MODE_SYSPLOT: drawSysPlotMode(disp, st); break;
    case MODE_TABLE:   drawTableMode(disp, st); break;
    default:           drawCalcMode(disp, st); break;
    }
    if (st->popup != POPUP_NONE) {
        drawPopupOverlay(disp, view);
    }
    drawCalcSoftkeys(disp, view);

    if (st->toast_until_ms != 0U &&
        static_cast<int32_t>(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0) {
        const int tw = disp->measureTextPx(st->toast_msg, 8) + 20;
        const int cw = (tw < 100) ? 100 : ((tw > 290) ? 290 : tw);
        const int cx = (kW - cw) / 2;
        disp->drawRect(cx, kContentY + 6, cw, 20, kColInk, kColInk);
        disp->drawTextCentered(cx + 6, kContentY + 12, cw - 12, 8, kColWhite, -1, st->toast_msg);
    }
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

void handleTouch(PrimeCalcView &view, const flint::pal::TouchEvent &te) {
    CalcState *st = &view.st;
    SystemNotifyUserActivity();
    if (te.kind == flint::pal::TouchKind::Down) {
        const int sk = PrimeDisplay::hitTestSoftkey(te.x, te.y);
        if (sk >= 0) {
            applyStep(view, st->dispatch(CalcEvent::soft(static_cast<uint8_t>(sk), view.mod.has_shift())));
            view.touched_plot = false;
            return;
        }
        if (st->popup != POPUP_NONE) {
            if (handlePopupTouch(view, te.x, te.y)) {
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
            const int row = (te.y - (kContentY + 12)) / 42;
            if (row >= 0 && row < CALC_PLOT_SLOTS) {
                if (st->symb_sel == row && !st->plot_editing_fx) {
                    applyStep(view, st->dispatch(CalcEvent::soft(0U, false)));
                } else {
                    st->symb_sel = row;
                    st->dirty_mask = CALC_DIRTY_FULL;
                }
            }
            return;
        }
        if (st->mode == MODE_CALC) {
            const int ed_y = kSoftY - calcEditorBoxH(st) - 3;
            if (te.y >= ed_y) {
                st->hist_focus = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
        }
    } else if (te.kind == flint::pal::TouchKind::Move && view.touched_plot &&
               st->popup == POPUP_NONE && st->mode == MODE_PLOT) {
        CalcEvent ev{};
        ev.kind = CalcEventKind::TraceSetCol;
        ev.dx = te.x;
        applyStep(view, st->dispatch(ev));
    } else if (te.kind == flint::pal::TouchKind::Up) {
        view.touched_plot = false;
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
