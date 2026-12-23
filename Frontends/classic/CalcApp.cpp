#include "CalcApp.h"
#include "CalcState.hpp"
#include "CalcStatsView.h"
#include "CanvasAdapter.hpp"
#include "SystemConfig.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Config.h"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"
#include "pal/compiler.hpp"
#include "pal/pal.hpp"
#include "system/SystemState.hpp"
#include "system/UiClock.hpp"

extern "C" {
void SystemNotifyUserActivity(void);
bool SystemCheckAutoPowerOff(void);
}

/* Global display dimensions linked by Giac CAS (derived from active PAL DisplaySpec). */
extern const int LCD_WIDTH_PX = LCD_PIX_W;
extern const int LCD_HEIGHT_PX = LCD_PIX_H;

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CALC_DRAW_FAST FLINT_HOT_ARM

namespace {

static constexpr bool kCompact = flint::pal::display::kCompact;
static constexpr bool kIsMono1 = (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp);
static constexpr uint8_t kLightDivCol = kIsMono1 ? UI_COL_BORDER : UI_COL_PILL_BG;
static constexpr auto kContrast = flint::pal::display::kSpec.contrast;

static constexpr int MENU_ROWS          = kCompact ? 2 : 6;
static constexpr int CATALOG_ROWS       = kCompact ? 2 : 5;
static constexpr int EE_VIS_ROWS        = kCompact ? 2 : 4;
static constexpr int VARS_VIS_ROWS      = kCompact ? 2 : 5;
static constexpr int LIST_VIS_ROWS      = kCompact ? 2 : 5;
static constexpr int PLOT_CALC_VIS_ROWS = kCompact ? 2 : 6;
static constexpr int TABLE_VIS_ROWS     = kCompact ? 3 : 6;
static constexpr int PRETTY_X           = kCompact ? 4 : 10;
static constexpr int PRETTY_Y           = kCompact ? (UI_CONTENT_Y + 12) : 32;
static constexpr int PRETTY_W           = LCD_PIX_W - (kCompact ? 8 : 20);
static constexpr int PRETTY_H           = kCompact ? (UI_CONTENT_H - 14) : 73;

static const int CALC_HIST_VISIBLE      = kCompact ? 1 : 3;
static const int CALC_HIST_Y0           = UI_CONTENT_Y;
static const int CALC_ED_BOX_H          = kCompact ? 12 : 16;
static const int CALC_ED_Y0             = kCompact ? (UI_SOFTKEY_Y - CALC_ED_BOX_H - 1) : 93;
static const int CALC_ED_Y1             = UI_SOFTKEY_Y - 1;
static const int CALC_HIST_Y1           = CALC_ED_Y0 - 1;
static const int CALC_HIST_ITEM_H       = kCompact ? 20 : 25;
static const int CALC_HIST_ITEM_STRIDE  = kCompact ? 21 : 26;
static const int CALC_ED_BOX_X          = kCompact ? 2 : 3;
static const int CALC_ED_BOX_Y          = kCompact ? CALC_ED_Y0 : 94;
static const int CALC_ED_BOX_W          = LCD_PIX_W - (kCompact ? 4 : 6);
static const int CALC_ED_TEXT_X         = CALC_ED_BOX_X + (kCompact ? 3 : 4);
static const int CALC_ED_TEXT_Y         = CALC_ED_BOX_Y + 2;
static const int CALC_ED_VIS_CHARS      = kCompact ? ((CALC_ED_BOX_W - 10) / 6) : 40;

static const int PLOT_X0 = 0;
static const int PLOT_X1 = LCD_PIX_W - 1;
static const int PLOT_W  = LCD_PIX_W;
static const int PLOT_Y0 = UI_CONTENT_Y;
static const int PLOT_Y1 = UI_CONTENT_Y + UI_CONTENT_H - 1;
static const int PLOT_H  = UI_CONTENT_H;

static constexpr uint8_t kPlotCurveCol[CALC_PLOT_SLOTS] = {
    kIsMono1 ? UI_COL_INK : 0,
    kIsMono1 ? UI_COL_INK : 68,
    kIsMono1 ? UI_COL_INK : 119,
    kIsMono1 ? UI_COL_INK : 153,
};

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

static inline const char *matOpLabel(int op) {
    op = op % MAT_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kMatOpNames[op];
}

static inline const char *listOpLabel(int op) {
    op = op % LIST_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kListOpNames[op];
}

static void formatMenuItem(int idx, bool zh, char *buf, size_t cap) {
    if (idx < 0 || idx >= MENU_ITEM_COUNT) { if (cap > 0) buf[0] = '\0'; return; }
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

struct EditorInk {
    char cells[CALC_ED_VIS_CHARS];
    EditorMarks marks;
    int8_t caret;
    uint8_t offset;
    uint8_t count, hints;
    uint8_t width = 0;
};

struct ClassicCalcView {
    CalcState st;
    flint::input::StickyModifier mod;
    EditorInk ink;
    stats_view::Trace stats_trace{};
    int16_t marker_x = -1;
    int16_t marker_y = -1;
    uint8_t marker_bg[37]{};
    int8_t marker_slot = -1;
    flint::pal::display::IndicatorState last_ind{};
    bool last_ind_valid = false;
};

static ClassicCalcView *g_view = nullptr;

static inline int viewShift() {
    return (g_view != nullptr && g_view->mod.has_shift()) ? 1 : 0;
}

static inline int viewAlpha() {
    if (g_view == nullptr) return 0;
    const auto a = g_view->mod.alpha();
    return (a == flint::input::AlphaMode::Upper) ? 1 : (a == flint::input::AlphaMode::Lower) ? 2 : 0;
}

static void drainKeyFifo() {
    flint::pal::input::drain();
}

static bool isRepeatableKey(uint32_t key) {
    return (key == KEY_LEFT || key == KEY_RIGHT ||
            key == KEY_UP || key == KEY_DOWN ||
            key == KEY_BACKSPACE || key == KEY_PLUS ||
            key == KEY_SUBTRACTION);
}

static void refreshIndicators(ClassicCalcView *view, bool force) {
    if (view == nullptr) return;
    if constexpr (!flint::pal::caps().has_indicators) {
        (void)force;
        view->last_ind = {};
        view->last_ind_valid = true;
        return;
    } else {
        using namespace flint::pal::display;
        IndicatorState state{};
        if (view->mod.has_shift()) state.shift = ShiftState::Primary;
        if (view->mod.alpha() == flint::input::AlphaMode::Upper) state.alpha = AlphaState::Upper;
        else if (view->mod.alpha() == flint::input::AlphaMode::Lower) state.alpha = AlphaState::Lower;
        state.busy = view->st.engine.isBusy();

        if (force || !view->last_ind_valid || state != view->last_ind) {
            view->last_ind = state;
            view->last_ind_valid = true;
            set_indicators(state);
        }
    }
}

static const char *localizeUiMsg(const char *msg) {
    if (msg == NULL || !ui_is_zh()) return msg;
    struct MsgTr {
        const char *en;
        const char *zh;
    };
    static const MsgTr kMap[] = {
        /* Editor / Clipboard / General */
        { "Editor full",                        "编辑区已满" },
        { "Field full",                         "输入栏已满" },
        { "Copied editor",                      "已复制输入式" },
        { "Copied last result",                 "已复制最新结果" },
        { "Nothing to copy",                    "无可复制内容" },
        { "Clipboard empty",                    "剪贴板为空" },
        { "Too long to copy - use ans",         "过长无法复制，请用 ans" },
        { "Result too long - use ans",          "结果过长，请用 ans" },
        { "Result too large",                   "结果过大" },
        { "History cleared",                    "历史记录已清空" },
        { "History read failed - session only", "历史读取失败，仅本次保存" },
        { "No room to close brackets",          "无空间补全括号" },
        { "Matrix: +Col",                       "矩阵: 增加一列" },
        { "Matrix: +Row",                       "矩阵: 增加一行" },
        { "Fill empty box",                     "请填写空槽位" },
        { "F5: Save    F6: Back",               "F5: 保存   F6: 返回" },
        { "Finish editing or press F6",         "请先完成编辑或按 F6" },
        { "Cancelling...",                      "正在取消..." },
        { "ENTER: Save    F6: Cancel",          "ENTER: 保存   F6: 取消" },
        { "SH+F1: 2D Templates",                "SH+F1: 2D 模板" },
        { "Pair: no matching bracket",          "括号匹配: 无对应括号" },

        /* CAS / Eval / Engine / VARS / F<>D */
        { "Out of memory",                      "内存不足" },
        { "CAS initializing...",                "CAS 正在初始化..." },
        { "Busy - press [ON] to cancel",        "计算中，按 [ON] 取消" },
        { "CAS engine busy",                    "CAS 引擎正忙" },
        { "Wait for CAS",                       "请等待 CAS 就绪" },
        { "CAS starting...",                    "CAS 启动中..." },
        { "CAS busy",                           "CAS 正忙" },
        { "Resetting CAS...",                   "正在重置 CAS..." },
        { "CAS not ready",                      "CAS 未就绪" },
        { "CAS unavailable",                    "CAS 不可用" },
        { "CAS restarted",                      "CAS 已重启" },
        { "No result to view",                  "暂无可查看结果" },
        { "Name too long for VARS",             "变量名过长" },
        { "VARS read failed - session only",    "变量读取失败，仅本次有效" },
        { "Cancelled",                          "已取消" },
        { "Interrupted",                        "计算已中止" },
        { "Solve error",                        "求解失败" },
        { "Syntax error",                       "语法错误" },
        { "Eval error",                         "求值错误" },
        { "Not available",                      "此命令未启用" },
        { "<large>",                            "<大对象>" },
        { "DEC out of range - retry EXACT",     "小数超范围，请改用 EXACT" },
        { "F3: preview; Ans kept",              "F3 可预览；保留原 ans" },
        { "F<>D: wait for result",              "F<>D: 请等待计算完成" },
        { "F<>D: calculate a result first",     "F<>D: 请先计算结果" },
        { "F<>D: latest result only",           "F<>D: 仅支持最新结果" },
        { "F<>D: need a new result",            "F<>D: 请重新计算" },
        { "F<>D: no exact form saved",          "F<>D: 未保存精确形式" },
        { "F<>D: no alternate form",            "F<>D: 无可切换形式" },
        { "F<>D: up to 8x8 or 24 real items",   "F<>D: 限于8x8矩阵或24项实数" },
        { "F<>D: simple real cells only",       "F<>D: 仅支持实数元素" },
        { "F<>D: preview too long",             "F<>D: 预览文本过长" },
        { "F<>D: unstable or out of range",     "F<>D: 数值不稳定或越界" },
        { "F<>D: already numeric",              "F<>D: 已为小数形式" },

        /* Plot / Table / Analysis / Integral / SysPlot / EE */
        { "Pan: range/precision limit",         "平移: 已达范围或精度上限" },
        { "Zoom: range/precision limit",        "缩放: 已达范围或精度上限" },
        { "Auto Y needs a real y=f(x)",         "自动纵轴需显式 y=f(x)" },
        { "Domain error or pole",               "定义域错误或含极点" },
        { "Try int() in Calc",                  "请改用计算器 int() 积分" },
        { "Unresolved: check bounds",           "未能收敛，请检查上下限" },
        { "No root found",                      "当前窗口未找到零点" },
        { "No intersection found",              "当前窗口未找到交点" },
        { "No stable slope here",               "此处导数不稳定" },
        { "No stable extremum",                 "当前窗口未找到极值" },
        { "No active curve",                    "无已启用曲线" },
        { "Wait for calculation",               "请等待计算完成" },
        { "Active curve invalid",               "当前曲线无效" },
        { "Enable 2+ curves in SYMB",           "请在函数中启用至少2条曲线" },
        { "Need 1 explicit y=f(x)",             "至少需1条显式 y=f(x)" },
        { "Use explicit y=f(x)",                "仅支持显式 y=f(x)" },
        { "Measuring...",                       "正在测量..." },
        { "Finding intersect...",               "正在求交点..." },
        { "Finding root...",                    "正在求零点..." },
        { "Enter or enable a curve",            "请先输入或启用曲线" },
        { "Trace x needs larger dx: SH+NUM",    "步长过小，按 SH+NUM 调大" },
        { "X needs a wider window",             "X 窗口过窄，请放宽范围" },
        { "Invalid G(s)",                       "无效的 G(s)" },
        { "Slots full - clear one first",       "曲线槽已满，请先清空一条" },
        { "Use Calc int(expr,x,a,b)",           "请用计算器 int(式,x,a,b)" },
        { "Invalid window range",               "窗口范围无效" },
        { "X too narrow: widen range",          "X 范围过窄，请调宽" },
        { "Y too narrow: widen range",          "Y 范围过窄，请调宽" },
        { "Invalid bounds",                     "积分上下限无效" },
        { "Curve unavailable",                  "曲线不可用" },
        { "Invalid table setup",                "数表参数无效" },
        { "Invalid x value",                    "x 值无效" },
        { "Curve empty/off (SYMB)",             "曲线为空或未启用" },
        { "Table limit",                        "已达数表范围上限" },
        { "Plot cancelled",                     "绘图已取消" },
        { "No real points in range",            "当前范围内无实数点" },
        { "Cannot plot equation",               "无法绘制此方程" },
        { "Cannot plot expression",             "无法绘制此表达式" },
        { "Invalid input",                      "输入无效" },
        { "Cannot plot",                        "无法绘图" },
        { "f1:Mag(dB) f2:Phase(deg)",           "f1:幅频(dB) f2:相频(deg)" },
        { "EE curve plotted",                   "已绘制 EE 曲线" },

        /* Matrix / List / Stats */
        { "List empty - enter a value",         "列表为空，请先输入数值" },
        { "Empty slot",                         "当前槽位为空" },
        { "VARS read failed - reopen Calc",     "变量读取失败，请重开计算器" },
        { "M/L too large - simplify or clear",  "矩阵/列表过大，请简化或清空" },
        { "Save failed - check storage",        "保存失败，请检查存储" },
        { "Cannot edit - use VARS",             "无法编辑，请在变量中查看" },
        { "Cell result too large",              "单元格结果过大" },
        { "Check cell values",                  "请检查单元格数值" },
        { "Need another list of same length",   "需另一个等长列表" },
        { "Minimum 1",                          "最小尺寸为 1" },
        { "Max 5 - SHIFT to shrink",            "最大为 5，配 SHIFT 可缩减" },
        { "Max 24 items",                       "最多 24 项" }
    };
    for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); ++i) {
        if (strcmp(msg, kMap[i].en) == 0) return kMap[i].zh;
    }
    return msg;
}

static inline void drawUiRaw(UI_Display *disp, int x, int y8, int y12,
                             uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_raw(x, zh ? y12 : y8, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiClipped(UI_Display *disp, int x, int y8, int y12, int max_w,
                                 uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_clipped(x, zh ? y12 : y8, max_w, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiCentered(UI_Display *disp, int x, int y8, int y12, int w,
                                  uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    disp->draw_text_centered(x, zh ? y12 : y8, w, zh ? 12 : 8, fg, bg, s);
}

static inline void drawUiRight(UI_Display *disp, int right_x, int y8, int y12,
                               uint8_t fg, int16_t bg, const char *s) {
    const bool zh = UI_Display::hasNonAscii(s);
    const uint8_t f = zh ? 12 : 8;
    int tw = disp->measure_text_px(s, f);
    disp->draw_text_raw(right_x - tw, zh ? y12 : y8, f, fg, bg, s);
}


static __attribute__((noinline)) CALC_DRAW_FAST void
drawClippedMathSegment(UI_Display *disp,
                       double x0, double y0, double x1, double y1,
                       double x_min, double x_max, double y_min, double y_max,
                       double x_scale, double y_scale,
                       uint8_t col, bool thick) {
    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) return;
    if ((y0 < y_min && y1 < y_min) || (y0 > y_max && y1 > y_max)) return;
    if ((x0 < x_min && x1 < x_min) || (x0 > x_max && x1 > x_max)) return;

    double dx = x1 - x0;
    double dy = y1 - y0;
    double t0 = 0.0;
    double t1 = 1.0;

    auto clipTest = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };

    // Liang-Barsky is only needed on axes with an outside endpoint.
    // In-view segments dominate dense plots; each skipped pair saves up
    // to two software double divisions on ARM926. Keep the same endpoint
    // reconstruction and rounding for pixel-identical output.
    const bool clip_x = x0 < x_min || x1 < x_min || x0 > x_max || x1 > x_max;
    const bool clip_y = y0 < y_min || y1 < y_min || y0 > y_max || y1 > y_max;
    if ((clip_x && (!clipTest(-dx, x0 - x_min) || !clipTest(dx, x_max - x0))) ||
        (clip_y && (!clipTest(-dy, y0 - y_min) || !clipTest(dy, y_max - y0)))) {
        return;
    }

    double cx0 = x0 + t0 * dx;
    double cy0 = y0 + t0 * dy;
    double cx1 = x0 + t1 * dx;
    double cy1 = y0 + t1 * dy;

    int px0 = PLOT_X0 + calcFastPlotRound((cx0 - x_min) * x_scale);
    int py0 = PLOT_Y0 + calcFastPlotRound((y_max - cy0) * y_scale);
    int px1 = PLOT_X0 + calcFastPlotRound((cx1 - x_min) * x_scale);
    int py1 = PLOT_Y0 + calcFastPlotRound((y_max - cy1) * y_scale);

    if (px0 < PLOT_X0) px0 = PLOT_X0;
    if (px0 > PLOT_X1) px0 = PLOT_X1;
    if (px1 < PLOT_X0) px1 = PLOT_X0;
    if (px1 > PLOT_X1) px1 = PLOT_X1;
    if (py0 < PLOT_Y0) py0 = PLOT_Y0;
    if (py0 > PLOT_Y1) py0 = PLOT_Y1;
    if (py1 < PLOT_Y0) py1 = PLOT_Y0;
    if (py1 > PLOT_Y1) py1 = PLOT_Y1;

    if (px0 == px1 && py0 == py1) {
        disp->draw_point((uint32_t)px0, (uint32_t)py0, col);
        if (thick && py0 + 1 <= PLOT_Y1) {
            disp->draw_point((uint32_t)px0, (uint32_t)(py0 + 1), col);
        }
        return;
    }

    disp->draw_line((uint32_t)px0, (uint32_t)py0, (uint32_t)px1, (uint32_t)py1, col);
    if (thick) {
        int adx = (px1 >= px0) ? (px1 - px0) : (px0 - px1);
        int ady = (py1 >= py0) ? (py1 - py0) : (py0 - py1);
        if (adx >= ady) {
            int oy = (py0 + 1 <= PLOT_Y1 && py1 + 1 <= PLOT_Y1) ? 1 : -1;
            disp->draw_line((uint32_t)px0, (uint32_t)(py0 + oy),
                            (uint32_t)px1, (uint32_t)(py1 + oy), col);
        } else {
            int ox = (px0 + 1 <= PLOT_X1 && px1 + 1 <= PLOT_X1) ? 1 : -1;
            disp->draw_line((uint32_t)(px0 + ox), (uint32_t)py0,
                            (uint32_t)(px1 + ox), (uint32_t)py1, col);
        }
    }
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawPoleBranch(UI_Display *disp, const CalcEngine &engine, int slot, bool deg_mode,
               double x_in, double y_in, double x_other, double y_other,
               double x_min, double x_max, double y_min, double y_max,
               double x_scale, double y_scale, uint8_t col, bool thick) {
    if (y_in < y_min || y_in > y_max) return;

    double xg = x_in;
    double yg = y_in;
    double xb = x_other;
    for (int k = 0; k < 10; k++) {
        double xm = 0.5 * (xg + xb);
        double ym = 0.0;
        if (engine.evalPlotPointFast(xm, deg_mode, &ym, slot) &&
            fabs(ym) < 1e30 &&
            ((ym - yg) * (y_other - yg) <= 0.0)) {
            xg = xm;
            yg = ym;
            if (yg < y_min || yg > y_max) break;
        } else {
            xb = xm;
        }
    }
    if (xg != x_in || yg != y_in) {
        drawClippedMathSegment(disp, x_in, y_in, xg, yg,
                               x_min, x_max, y_min, y_max,
                               x_scale, y_scale, col, thick);
    }
}



// Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View, Table View

static void drawCurveSwatch(UI_Display *disp, int x, int y, int slot, bool enabled) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (!enabled) {
        disp->draw_rect(x, y, 6, 6, UI_COL_BORDER, UI_COL_WHITE);
        return;
    }
    if constexpr (kIsMono1) {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, UI_COL_WHITE);
        if (slot == 0) {
            disp->draw_rect(x + 1, y + 1, 4, 4, -1, UI_COL_INK);
        } else if (slot == 1) {
            disp->draw_hline(x + 1, x + 4, y + 3, UI_COL_INK);
        } else if (slot == 2) {
            disp->draw_point(x + 1, y + 3, UI_COL_INK);
            disp->draw_point(x + 2, y + 3, UI_COL_INK);
            disp->draw_point(x + 4, y + 3, UI_COL_INK);
        } else {
            disp->draw_point(x + 1, y + 3, UI_COL_INK);
            disp->draw_point(x + 3, y + 3, UI_COL_INK);
        }
    } else {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, kPlotCurveCol[slot]);
    }
}

static int drawTopPill(UI_Display *disp, int x, int max_x, const char *text,
                       uint8_t fill_col, uint8_t text_col) {
    int tw = disp->measure_text_px(text, 8);
    int pw = tw + 4;
    if (x + pw > max_x) return x;
    if constexpr (kCompact) {
        disp->draw_text_raw(x, UI_TOPBAR_Y, 8, fill_col == UI_COL_WHITE ? UI_COL_WHITE : UI_COL_WHITE, -1, text);
        return x + tw + 3;
    } else {
        disp->draw_round_rect(x, 2, pw, 10, -1, fill_col);
        disp->draw_text_raw(x + 2, 3, 8, text_col, -1, text);
        return x + pw + 2;
    }
}

static void drawTopBar(UI_Display *disp, CalcState *st, double *trace_y = NULL) {
    disp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    disp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);
    const int ty8 = kCompact ? UI_TOPBAR_Y : 3;

    if (st->mode == MODE_CALC) {
        /* Right cluster: HH:MM (+"~" session marker) + battery/USB */
        int rx = LCD_PIX_W - (kCompact ? 2 : 5);
        char hm[8];
        flint::sys::SystemState::format_time_hm(hm, sizeof(hm));
        int hm_w = disp->measure_text_px(hm, 8);
        rx -= hm_w;
        disp->draw_text_raw(rx, ty8, 8, UI_COL_WHITE, -1, hm);

        if constexpr (flint::pal::caps().has_battery) {
            rx -= (kCompact ? 4 : 6);
            const auto batt = flint::pal::power::battery_status();
            char bat[16];
            if (batt.external_power) {
                calcCopyStrSafe(bat, sizeof(bat), "USB");
            } else {
                snprintf(bat, sizeof(bat), "%lu.%luV",
                         (unsigned long)(batt.mv / 1000U),
                         (unsigned long)((batt.mv % 1000U) / 100U));
            }
            int bat_w = disp->measure_text_px(bat, 8);
            rx -= bat_w;
            disp->draw_text_raw(rx, ty8, 8, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1, bat);
        }

        int max_left = rx - 4;

        /* Left title + compact status pills */
        int px = kCompact ? 2 : 5;
        if constexpr (!kCompact) {
            const char *title = ui_tr("Calc", "计算");
            disp->draw_text_raw(px, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);
            px += disp->measure_text_px(title, 12) + 4;
        }
        px = drawTopPill(disp, px, max_left, st->deg_mode ? "DEG" : "RAD",
                         UI_COL_PILL_BG, UI_COL_INK);
        px = drawTopPill(disp, px, max_left, st->approx_mode ? (kCompact ? "DEC" : "DEC") : (kCompact ? "EX" : "EXACT"),
                         UI_COL_PILL_BG, UI_COL_INK);

        if (viewShift() != 0) {
            const bool nat_edit = calcUseNaturalEditor(st) && st->popup == POPUP_NONE && st->hist_focus < 0 &&
                                  !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed;
            const bool editing = st->popup == POPUP_NONE && st->hist_focus < 0 && st->editor.len &&
                                 !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed;
            const char *sh_lbl = nat_edit ? "SH F1:2D" : (editing ? "SH F2:Pair" : "SH");
            px = drawTopPill(disp, px, max_left, sh_lbl, UI_COL_WHITE, UI_COL_BLACK);
        }
        if (viewAlpha() == 1) {
            px = drawTopPill(disp, px, max_left, "A-Z", UI_COL_WHITE, UI_COL_BLACK);
        } else if (viewAlpha() == 2) {
            px = drawTopPill(disp, px, max_left, "a-z", UI_COL_WHITE, UI_COL_BLACK);
        }
        if (!st->engine.isReady()) {
            px = drawTopPill(disp, px, max_left, "CAS...", UI_COL_WHITE, UI_COL_INK);
        } else if (st->engine.isBusy()) {
            static const char *const kBusyStr[3] = { "BUSY.", "BUSY..", "BUSY..." };
            px = drawTopPill(disp, px, max_left, kBusyStr[st->busy_anim % 3U],
                             UI_COL_WHITE, UI_COL_INK);
        } else if (st->engine.varsReadFailed()) {
            drawTopPill(disp, px, max_left, "VARS!", UI_COL_WHITE, UI_COL_INK);
        } else if (st->history_read_failed) {
            drawTopPill(disp, px, max_left, "HIST!", UI_COL_WHITE, UI_COL_INK);
        }
    } else if (st->mode == MODE_SYSPLOT && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        if (sp->kind == SYSPLOT_BODE) {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_BODE_N) i = SYS_BODE_N - 1;
            double frac = (double)i / (double)(SYS_BODE_N - 1);
            double w = pow(10.0, sp->bode.log_w_min + frac * (sp->bode.log_w_max - sp->bode.log_w_min));
            double fv = sp->use_hz ? (w / (2.0 * 3.14159265358979323846)) : w;
            char sw[20];
            calcEeFormatEngScalar(fv, sw, sizeof(sw));
            snprintf(st->scratch, sizeof(st->scratch), "%s=%s%s  %.1fdB  %.0fdeg",
                     sp->use_hz ? "f" : "w", sw, sp->use_hz ? "Hz" : "",
                     (double)sp->bode.mag_db[i], (double)sp->bode.phase_deg[i]);
            disp->draw_text_clipped(4, 3, LCD_PIX_W - 8, 8, UI_COL_WHITE, -1, st->scratch);
        } else if (sp->kind == SYSPLOT_RLOCUS) {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_RL_STEPS) i = SYS_RL_STEPS - 1;
            int b = (sp->rlocus.n_branches > 0) ? (sp->rl_branch % sp->rlocus.n_branches) : 0;
            double K = sp->rlocus.k_vals[i];
            double sr = (sp->rlocus.n_branches > 0) ? (double)sp->rlocus.re[i][b] : 0.0;
            double si = (sp->rlocus.n_branches > 0) ? (double)sp->rlocus.im[i][b] : 0.0;
            double wn = hypot(sr, si);
            double zeta = (wn > 1e-9) ? (-sr / wn) : 0.0;
            char sk[16];
            calcFormatCompactNum(K, sk, sizeof(sk));
            if (fabs(si) > 1e-3) {
                snprintf(st->scratch, sizeof(st->scratch), "K=%s s=%.2f%+.2fj z=%.2f",
                         sk, sr, si, zeta);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), ui_tr("K=%s  s=%.3f  (real)", "K=%s  s=%.3f (实)"), sk, sr);
            }
            drawUiClipped(disp, 4, 3, 1, LCD_PIX_W - 8, UI_COL_WHITE, -1, st->scratch);
        } else {
            int i = sp->trace_idx;
            if (i < 0) i = 0;
            if (i >= SYS_NYQ_N) i = SYS_NYQ_N - 1;
            char sw[20];
            calcEeFormatEngScalar(sp->nyq.w_vals[i], sw, sizeof(sw));
            if (sp->nyq.finite[i]) {
                double gr = (double)sp->nyq.re[i];
                double gi = (double)sp->nyq.im[i];
                snprintf(st->scratch, sizeof(st->scratch), "w=%s (%.2f%+.2fj) |G|=%.2f",
                         sw, gr, gi, hypot(gr, gi));
            } else {
                snprintf(st->scratch, sizeof(st->scratch), ui_tr("Nyquist  w=%s (pole)", "奈氏图  w=%s (极点)"), sw);
            }
            drawUiClipped(disp, 4, 3, 1, LCD_PIX_W - 8, UI_COL_WHITE, -1, st->scratch);
        }
    } else if (st->mode == MODE_SYMB) {
        const char *title = ui_tr("Symb", "函数");
        disp->draw_text_raw(5, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);
        int rx = LCD_PIX_W - 4;
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        rx -= ang_w;
        disp->draw_round_rect(rx, 2, ang_w, 10, -1, UI_COL_PILL_BG);
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_INK, -1, ang);

        if (viewShift() != 0) {
            const char *label = st->plot_editing_fx && st->plot_edit.len && st->popup==POPUP_NONE ?
                                "SH F2:Pair" : "SH";
            int sw = disp->measure_text_px(label, 8) + 4;
            rx -= (sw + 2);
            disp->draw_round_rect(rx, 2, sw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, label);
        } else if (viewAlpha() != 0) {
            const char *al = (viewAlpha() == 1) ? "A-Z" : "a-z";
            int aw = disp->measure_text_px(al, 8) + 4;
            rx -= (aw + 2);
            disp->draw_round_rect(rx, 2, aw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, al);
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_editing_fx) {
                snprintf(st->scratch, sizeof(st->scratch),
                         ui_tr("Edit f%d(x) or eq", "编辑 f%d(x) 或方程"), st->plot_edit_slot + 1);
            } else {
                snprintf(st->scratch, sizeof(st->scratch),
                         ui_tr("f1..f4 (%d active)", "f1..f4 (启用 %d)"), calcActivePlotCount(st));
            }
            drawUiClipped(disp, info_x, 3, 1, info_w, UI_COL_PILL_BG, -1, st->scratch);
        }
    } else if (st->mode == MODE_TABLE) {
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        if (st->table_detail) {
            const char *tt = ui_tr("Row", "详情");
            disp->draw_text_raw(5, UI_Display::hasNonAscii(tt) ? 1 : 0, 12, UI_COL_WHITE, -1, tt);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("NUM:grid   ENTER:f%d   %s", "NUM:表  ENTER:f%d  %s"),
                     st->table_fn + 1, ang);
        } else if (!st->table_digits) {
            char base[32];
            calc_decimal::format(base, calcTableBase(st), 17);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("Base=%s  f%d %s", "基值=%s  f%d %s"), base, st->table_fn + 1, ang);
        } else {
            const char *tt = ui_tr("Table", "数表");
            disp->draw_text_raw(5, UI_Display::hasNonAscii(tt) ? 1 : 0, 12, UI_COL_WHITE, -1, tt);
            char sdx[16];
            if (st->table_custom_step > 0.0) calcFormatCompactNum(st->table_custom_step, sdx, sizeof(sdx));
            else calcCopyStrSafe(sdx, sizeof(sdx), kTableStepLabels[st->table_step_idx % TABLE_STEP_COUNT]);
            snprintf(st->scratch, sizeof(st->scratch),
                     ui_tr("NUM:row  f%d  dx=%s  %s", "NUM:行  f%d  dx=%s  %s"),
                     st->table_fn + 1, sdx, ang);
        }
        drawUiRight(disp, LCD_PIX_W - 5, 3, 1, UI_COL_PILL_BG, -1, st->scratch);
    } else {
        /* Plot mode top bar */
        const bool slope = st->plot_trace_mode && st->plot_trace_slope;
        const char *title = slope ? "d/dx" : ui_tr("Plot", "绘图");
        disp->draw_text_raw(5, UI_Display::hasNonAscii(title) ? 1 : 0, 12, UI_COL_WHITE, -1, title);

        /* Right angle pill */
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        int rx = LCD_PIX_W - 4 - ang_w;
        disp->draw_round_rect(rx, 2, ang_w, 10, -1, UI_COL_PILL_BG);
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_INK, -1, ang);

        if (viewShift() != 0) {
            int sw = disp->measure_text_px("SH", 8) + 4;
            rx -= (sw + 2);
            disp->draw_round_rect(rx, 2, sw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, "SH");
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_trace_mode) {
                const int fn = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
                const double tx = calcTraceX(st);
                double ty = NAN, derivative = NAN;
                // Never run Giac from a paint or interpolate a derivative.
                // Even if the slope is absent, show any valid original point.
                if (slope && fn >= 0 && !st->plot_pending && !st->plot_compile_queue &&
                    !st->engine.isBusy() && calcPlotSamplesMatchView(st, fn) &&
                    calcPlotRpnReady(st, fn) && !st->plot_data[fn].is_implicit) {
                    const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[fn], st->deg_mode, tx);
                    if (r.found) { ty = r.y; derivative = r.slope; }
                }
                if (!isfinite(ty)) calcPlotGetTracePoint(st, NULL, &ty);
                if (trace_y) *trace_y = ty;
                char sx[20], sy[20];
                calcFormatCompactNum(tx, sx, sizeof(sx));
                calcFormatCompactNum(slope ? derivative : ty, sy, sizeof(sy));
                // Mark interpolated and implicit readings, just as NUM
                // marks interpolation. Never present them as an RPN value.
                const bool estimated = !slope && fn >= 0 && isfinite(ty) &&
                    (st->plot_data[fn].is_implicit || (!calcPlotRpnReady(st,fn) &&
                     !(st->measured_slot==fn && tx==st->measured_x)));
                snprintf(st->scratch, sizeof(st->scratch), slope ? "f%d x=%s f'=%s" :
                         estimated ? "f%d x=%s y~%s" : "f%d x=%s y=%s",
                         fn < 0 ? 1 : fn + 1, sx, sy);
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_WHITE, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN", UI_COL_WHITE, UI_COL_INK);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    int fn = calcFirstActivePlotSlot(st);
                    if (fn < 0) fn = 0;
                    snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", fn + 1, st->plot_expr[fn]);
                    disp->draw_text_clipped(nx, 3, rem_w, 8, UI_COL_PILL_BG, -1, st->scratch);
                }
            }
        }
    }

    disp->resetClip();
}

static void drawSoftkeyBar(UI_Display *disp, const CalcState *st) {
    const char *labels[UI_SOFTKEY_COUNT] = { "", "", "", "", "", "" };
    int active_idx = -1;
    bool dim_others = false;
    const bool zh = ui_is_zh();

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
            labels[0] = stats_view::axisKey(0,ed.stats,ed.report.ySlot);
            labels[1] = stats_view::axisKey(1,ed.stats,ed.report.ySlot);
            if (ed.report.ySlot) {
                labels[2] = zh ? "拟合" : "Fit";
                labels[3] = zh ? "散点" : "Plot";
                active_idx = ed.stats == STAT_BOX_X ? 0 : ed.stats == STAT_BOX_Y ? 1 : ed.stats-1;
            } else {
                active_idx = ed.stats == STAT_BOX_X ? 1 : 0;
            }
            labels[4] = zh ? "换Y" : "Next Y";
            labels[5] = zh ? "返回" : "Back";
        } else if (!ed.pending) {
            labels[0] = !ed.editing ? (zh ? "编辑" : "Edit")
                      : mat ? (viewShift() ? (zh ? "减行" : "Row-") : (zh ? "增行" : "Row+"))
                            : (viewShift() ? (zh ? "插入" : "Insert") : (zh ? "追加" : "Add"));
            labels[1] = !ed.editing ? (zh ? "清空" : "Clear")
                      : mat ? (viewShift() ? (zh ? "减列" : "Col-") : (zh ? "增列" : "Col+"))
                            : (zh ? "删除" : "Del");
            labels[2] = mat ? matOpLabel(ed.op) : listOpLabel(ed.op);
            const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
            labels[3] = save_first ? (zh ? "存插" : "S+Ins") : (zh ? "插入" : "Ins");
            labels[4] = ed.editing && !viewShift() ? (zh ? "保存" : "Save")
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
        static const char *const kNextEn[3] = { "Res", "In", "Both" };
        static const char *const kNextZh[3] = { "结果", "输入", "全部" };
        const int idx = st->pretty_hist_idx;
        const CalcHistEntry *e = idx >= 0 && idx < st->hist_count ? &st->hist[idx] : NULL;
        const bool input = st->pretty_view_mode == 2 || !e || e->displayError();
        labels[0] = input ? (zh ? "取式" : "CopyE") : (zh ? "取果" : "CopyR");
        labels[1] = (zh ? kNextZh : kNextEn)[st->pretty_view_mode % 3];
        labels[2] = e && st->pretty_view_mode!=2 && e->canFlip() ? "F<>D" : "";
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
                                        ? calcEeGet((int)st->ee.matches[st->popup_sel])
                                        : NULL;
        labels[0] = zh ? "<类" : "<Cat";
        labels[1] = zh ? "类>" : "Cat>";
        labels[2] = (st->ee.query_len > 0) ? (zh ? "清空" : "Clr") : (zh ? "翻页" : "Page");
        labels[3] = zh ? "插入" : "Ins";
        labels[4] = (cur != NULL && cur->kind == EE_KIND_CONST) ? (zh ? "插入" : "Ins") : (zh ? "打开" : "Open");
        labels[5] = zh ? "关闭" : "Close";
        active_idx = 4;
    } else if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *cur = calcEeGet(st->ee.active_idx);
        labels[0] = zh ? "清空" : "Clr";
        labels[1] = zh ? "到计算" : "ToCalc";
        labels[2] = (cur != NULL && cur->plot_f1 != NULL) ? (zh ? "绘图" : "Plot") : (zh ? "默认" : "Def");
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
        active_idx = (st->sys_plot != NULL) ? (int)st->sys_plot->kind : 0;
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

    disp->setClip(0, UI_SOFTKEY_Y, LCD_PIX_W - 1, LCD_PIX_H - 1);
    disp->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);

    for (int i = 0; i < UI_SOFTKEY_COUNT; i++) {
        int x0 = (i * LCD_PIX_W) / UI_SOFTKEY_COUNT;
        int x1 = ((i + 1) * LCD_PIX_W) / UI_SOFTKEY_COUNT - 1;
        int w = x1 - x0 + 1;
        bool is_active = (i == active_idx);

        if (is_active) {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_INK);
        } else {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y + 1, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_SURFACE);
            if (i + 1 < UI_SOFTKEY_COUNT && (i + 1) != active_idx) {
                disp->draw_vline(x1, UI_SOFTKEY_Y + 2, LCD_PIX_H - 2, UI_COL_BORDER);
            }
        }

        if (labels[i] != NULL && labels[i][0] != '\0') {
            uint8_t fg = is_active ? UI_COL_WHITE : (dim_others ? UI_COL_MUTED : UI_COL_TEXT);
            if constexpr (kCompact) {
                const bool z = UI_Display::hasNonAscii(labels[i]);
                disp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 1, w - 2, z ? 12 : 8, fg, -1, labels[i]);
            } else {
                int ly = UI_SOFTKEY_Y + (UI_Display::hasNonAscii(labels[i]) ? 2 : 1);
                disp->draw_text_centered(x0 + 1, ly, w - 2, 12, fg, -1, labels[i]);
            }
        }
    }

    disp->resetClip();
}

// The normal scroll bar becomes a compact dark pointer on the side
// containing the off-screen partner. Both pixels stay inside the margin.
static inline int editorHints(const CalcEditor *ed,int width,EditorMarks m) {
    return (ed->scroll>0 ? 1 : 0) | (ed->len-ed->scroll>width ? 2 : 0) |
           (m.second==-3 ? 4 : m.second==-4 ? 8 : 0);
}
static void editorSide(UI_Display *d,int x,int y,int hints,int side) {
    const bool active=hints&(side<<2);
    d->draw_vline(x,y+2,y+9,active ? UI_COL_INK : hints&side ? UI_COL_MUTED : UI_COL_WHITE);
    const int q=x+(side==1 ? 1 : -1);
    d->draw_vline(q,y+2,y+9,active ? UI_COL_INK : UI_COL_WHITE);
    if (active) {
        d->draw_vline(x,y+2,y+3,UI_COL_WHITE);
        d->draw_vline(x,y+8,y+9,UI_COL_WHITE);
    }
}

// A clean editor keeps its border, margins and unmodified cells. Redraw
// conservatively on any change of focus or view. A caret one past the last
// visible column uses two pixels of padding, not a 41st glyph.
static CALC_DRAW_FAST bool paintEditorDelta(UI_Display *d, CalcEditor *ed,
                                          EditorInk &ink, int width, bool visible) {
    if (ink.width != width) return false;
    const bool symb = width == 36;
    const int x = symb ? 18 : CALC_ED_TEXT_X, y = symb ? 52 : CALC_ED_TEXT_Y;
    const int count = ed->len-ed->scroll < width ? ed->len-ed->scroll : width;
    const int caret = visible ? ed->cursor-ed->scroll : -1;
    const char *text = ed->buf+ed->scroll;
    const EditorMarks marks=calcEditorMarks(ed,width);
    const bool highlights=marks!=ink.marks;
    const int hints=editorHints(ed,width,marks);
    if ((hints^ink.hints)&5) editorSide(d,symb ? 16 : CALC_ED_BOX_X+2,y,hints,1);
    if ((hints^ink.hints)&10) editorSide(d,symb ? 239 : CALC_ED_BOX_X+CALC_ED_BOX_W-3,y,hints,2);
    int n = count>ink.count ? count : ink.count;
    if (n<width) ++n;  // insertion caret on the blank cell after the text
    // Text edits damage a suffix; pure cursor moves usually change two
    // cells. A viewport shift can change the entire row. Preserve the
    // unchanged opening bracket when its other end advances.
    int first=ink.offset==ed->scroll ? ed->changed_from-ed->scroll : 0;
    if (first<0) first=0;
    int last=first<n ? n : 0;
    auto include=[&](int i) {
        if (i<0 || i>=n) return;
        if (i<first) first=i;
        if (i>=last) last=i+1;
    };
    if (ink.caret!=caret) { include(ink.caret); include(caret); }
    if (highlights) {
        const auto changed=[&](int i) {
            if (i>=0 && marks.style(i)!=ink.marks.style(i)) include(i);
        };
        changed(marks.first); changed(marks.second);
        changed(ink.marks.first); changed(ink.marks.second);
    }
    for (int i=first;i<last;++i) {
        const char ch = i<count ? text[i] : ' ';
        const char previous = i<ink.count ? ink.cells[i] : ' ';
        ink.cells[i] = ch;
        if (previous==ch && (i==ink.caret)==(i==caret) &&
            (!highlights || marks.style(i)==ink.marks.style(i))) continue;
        if (!d->drawEditorCell(x+6*i,y,ch,i==caret,marks.style(i))) return false;
    }
    if ((ink.caret==width) != (caret==width))
        d->draw_rect(x+width*6, y, 2, 12, -1, caret==width ? UI_COL_INK : UI_COL_WHITE);
    ink.marks = marks;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.count = count;
    ink.caret = caret;
    ink.hints = hints;
    return true;
}

static void drawEditorBox(UI_Display *disp, CalcEditor *ed, EditorInk &ink,
                          int box_x, int box_y, int box_w, int box_h,
                          int text_x, int text_y, int vis_chars,
                          bool focused, bool cursor_vis) {
    disp->draw_round_rect(box_x, box_y, box_w, box_h,
                          focused ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);

    disp->setClip(box_x + 2, box_y + 1, box_x + box_w - 3, box_y + box_h - 2);

    int x = text_x;
    int end_idx = ed->scroll + vis_chars;
    if (end_idx > ed->len) end_idx = ed->len;
    ink.marks=focused ? calcEditorMarks(ed,vis_chars) : EditorMarks{-1,-1};
    ink.hints=editorHints(ed,vis_chars,ink.marks);
    if (ink.hints&1) editorSide(disp,box_x+2,text_y,ink.hints,1);
    if (ink.hints&2) editorSide(disp,box_x+box_w-3,text_y,ink.hints,2);
    for (int i=ed->scroll;i<end_idx;++i) {
        const int mark=ink.marks.style(i-ed->scroll);
        if (!mark || !disp->drawEditorCell(x,text_y,ed->buf[i],cursor_vis && i==ed->cursor,mark))
            disp->draw_char_ascii(x,text_y,ed->buf[i],12,UI_COL_INK,-1);
        x+=6;
    }

    if (focused && cursor_vis) {
        int col = ed->cursor - ed->scroll;
        if (col >= 0 && col <= vis_chars && !ink.marks.touches(col)) {
            int cx = text_x + col * 6;
            if (cx + 1 <= box_x + box_w - 3) {
                disp->draw_rect(cx, text_y, 2, 12, -1, UI_COL_INK);
            }
        }
    }

    disp->resetClip();
    ink.width = focused ? vis_chars : 0;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.caret = cursor_vis ? ed->cursor-ed->scroll : -1;
    ink.count = end_idx-ed->scroll;
    memcpy(ink.cells, ed->buf+ed->scroll, ink.count);
}

static CalcHistAnswer measureAnswer(const char *text) {
    if (calcPrettyHasRichMath(text)) {
        CalcPrettyBounds b;
        const bool small=!calcPrettyMeasure(text,false,&b) || !b.ok || b.height>38;
        if ((!small || (calcPrettyMeasure(text,true,&b) && b.ok)) && b.height>0) {
            return {(int16_t)b.width,(int16_t)b.height,(int16_t)b.baseline,small};
        }
    }
    return {};
}

static constexpr int HIST_INNER_H=CALC_HIST_Y1-CALC_HIST_Y0-1; // 15..91
static void measureHistCard(CalcState *st, CalcHistEntry *e, int inner_w, CalcHistCardLayout *out) {
    if (e->layout_valid && (int)e->layout_inner_w == inner_w) {
        *out = e->layout;
        return;
    }

    // Reserve the taller of the two measured answers, regardless of which
    // one is initially visible (DEC, rapid F3 or returning from Both/Res).
    // Only one live alternate; archived cards require no second parse.
    int max_h=0;
    if (e->canFlip()) {
        st->live_layout=measureAnswer(e->matrix==MatrixPreview::Ready ? st->live_matrix : e->alternate());
        max_h=st->live_layout.height;
    }
    out->primary=e->is_error ? CalcHistAnswer{} : measureAnswer(e->result);
    if (max_h<out->primary.height) max_h=out->primary.height;
    int need=max_h+2;
    if (need<13) need=13;

    // Fit the actual expression, not a fixed output-height threshold.
    // A one-line fallback is stable, scrollable and never costs result rows.
    out->top_base=-1;
    out->top_h=10;
    CalcPrettyBounds eb;
    if (need+10+4<=HIST_INNER_H && calcPrettyHasRichMath(e->expr) &&
        calcPrettyMeasure(e->expr,true,&eb) && eb.ok && eb.width<=inner_w-8 &&
        eb.height+2+need+4<=HIST_INNER_H) {
        out->top_base=(int8_t)eb.baseline;
        if (eb.height+2>10) out->top_h=(uint8_t)(eb.height+2);
    }
    const int room=HIST_INNER_H-out->top_h-4;
    out->res_h=(uint8_t)(need>room ? room : need);
    out->card_h=(uint8_t)(out->top_h+out->res_h+4);

    e->layout=*out;
    e->layout_inner_w=(int16_t)inner_w;
    e->layout_valid=true;
}

// Input and result keep their own endpoints. A short answer (or a
// narrower 2D result) must not make the tail of a long input unreachable.
static int histPan(CalcState *st, int end) {
    if (end > st->hist_end) st->hist_end = end;
    return st->hist_hscroll < end ? st->hist_hscroll : end;
}

static void drawHistInput(UI_Display *disp, CalcState *st, const char *expr,
                          bool focused, int x, int y, int w, bool pan_only, bool flip_only) {
    const int end = (int)strlen(expr) + 2 - w/6;
    const int pan = focused && end > 0 ? histPan(st, end) : 0;
    if (flip_only) return; // preserve the input limit even when not painting
    if (pan_only) {
        if (end <= 0) return;
        disp->fillBand(x,y,w,8,UI_COL_SURFACE);
    }
    disp->draw_char_ascii(x, y, pan ? '<' : '>', 8, UI_COL_MUTED, -1);
    disp->draw_text_clipped(x+12, y, w-12, 8, UI_COL_MUTED, -1, expr+pan);
}

static void drawHistPlainResult(UI_Display *disp, CalcState *st, const CalcHistEntry &entry,
                                bool focused, int card_x, int card_w, int y, bool pan_only) {
    const int inner_x = card_x + 6;
    const int inner_w = card_w - 11;
    const char *prefix = entry.displayError() ? "[!] " : (entry.visibleApprox() ? "~ " : "= ");
    const uint8_t fg = entry.displayError() ? UI_COL_MUTED : UI_COL_INK;
    // Keep the marker outside the 256-byte result buffer so 255-byte answers
    // are not truncated before measuring.
    static_assert(sizeof(st->scratch) >= CALC_OUT_MAX, "history result");
    const char *body = entry.visibleResult(st->live_matrix);
    if (entry.displayError()) {
        body = localizeUiMsg(body);
    } else if (strchr(body, '[') || strchr(body, '(')) {
        calcFormatPlainDisplay(body, st->scratch, sizeof(st->scratch));
        body = st->scratch;
    }
    const int pfx = entry.displayError() ? 4 : 2;
    const int right = card_x + card_w - 5;
    if (UI_Display::hasNonAscii(body)) {
        const int pfx_w = pfx * 6;
        const int body_w = disp->measure_text_px(body, 12);
        const int total_w = pfx_w + body_w;
        if (pan_only) return;
        int x = (total_w <= inner_w) ? (right - total_w) : inner_x;
        disp->draw_text_raw(x, y, 12, fg, -1, prefix);
        disp->draw_text_clipped(x + pfx_w, y, right - (x + pfx_w), 12, fg, -1, body);
        return;
    }
    const int len = pfx + (int)strlen(body);
    const int cap = inner_w / 6;
    const int end = len > cap ? len - cap : 0;
    if (pan_only) {
        if (!end) return;
        // Erase both arrowheads too. The left one covers the second
        // column of the focus stripe: restore it before drawing the text.
        disp->fillBand(card_x+2,y,card_w-3,12,UI_COL_SURFACE);
        disp->draw_vline(card_x+2, y, y+11, UI_COL_INK);
    }
    const int scroll = focused ? histPan(st, end) : 0;
    int x = end ? inner_x : right - len*6;
    if (scroll < pfx) {
        disp->draw_text_raw(x, y, 12, fg, -1, prefix + scroll);
        x += 6*(pfx - scroll);
    } else body += scroll - pfx;
    disp->draw_text_clipped(x, y, right-x, 12, fg, -1, body);
    if (focused && scroll > 0) {
        disp->draw_char_ascii(card_x + 2, y + 3, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
    if (focused && scroll < end) {
        disp->draw_char_ascii(card_x + card_w - 7, y + 3, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
}

// Remove both old arrowheads and the old prefix. The left arrow is on the
// focus stripe; for 2D cards its final row stops one pixel above the border.
static void clearHistAnswer(UI_Display *disp, int x, int y, int w, int h, bool focused, int stripe_end) {
    disp->fillBand(x+2,y,w-3,h,focused ? UI_COL_SURFACE : UI_COL_WHITE);
    if (focused) disp->draw_vline(x+2,y,stripe_end,UI_COL_INK);
}

static void drawCalcHistory(UI_Display *disp, CalcState *st, bool pan_only=false, bool flip_only=false) {
    const bool partial=pan_only || flip_only;
    const int hist_y1 = calcHistBottomY(st);
    const int hist_inner_h = (hist_y1 > CALC_HIST_Y0 + 1) ? (hist_y1 - CALC_HIST_Y0 - 1) : 1;
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
    if (!partial) disp->fillBand(0,CALC_HIST_Y0,LCD_PIX_W,hist_y1-CALC_HIST_Y0+1,UI_COL_WHITE);
    st->hist_end = 0;
    if (st->hist_focus < 0) calcHistEnsureVisible(st);

    if (st->hist_count == 0) {
        if constexpr (kCompact) {
            if (hist_inner_h >= 12) {
                disp->draw_text_centered(2, CALC_HIST_Y0 + (hist_inner_h - 8) / 2,
                                         LCD_PIX_W - 4, 8, UI_COL_MUTED, -1, "FlintOS CAS");
            }
        } else if (hist_inner_h >= 40) {
            int cy = (hist_inner_h >= 66) ? 22 : (CALC_HIST_Y0 + 2);
            int ch = (hist_inner_h >= 66) ? 62 : (hist_inner_h - 2);
            disp->draw_round_rect(8, cy, 240, ch, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_centered(12, cy + 2, 232, 12, UI_COL_INK, -1, "FlintOS CAS");
            if (ch >= 46) {
                disp->draw_hline(24, 231, cy + 16, kLightDivCol);
                drawUiCentered(disp, 12, cy + 21, cy + 18, 232, UI_COL_MUTED, -1,
                               ui_tr("SH+F1: 2D Templates   /: Frac", "SH+F1: 2D模板   /: 分数"));
                disp->draw_text_centered(12, cy + 32, 232, 8, UI_COL_MUTED, -1,
                                         "diff / int / sum / limit / mat");
            }
            if (ch >= 58) {
                drawUiCentered(disp, 12, cy + 46, cy + 44, 232, UI_COL_TEXT, -1,
                               ui_tr("[F1] CAS  [F2] Func  [F6] Plot", "[F1] CAS  [F2] 函数  [F6] 绘图"));
            }
        }
    } else if (!st->pretty_mode) {
        bool has_sb = (st->hist_count > CALC_HIST_VISIBLE);
        int card_x = kCompact ? 2 : 3;
        int card_w = LCD_PIX_W - (has_sb ? (kCompact ? 7 : 11) : (kCompact ? 4 : 6));
        int max_vis = hist_inner_h / CALC_HIST_ITEM_STRIDE;
        if (max_vis < 1) max_vis = 1;
        if (max_vis > CALC_HIST_VISIBLE) max_vis = CALC_HIST_VISIBLE;
        int visible = (st->hist_count < max_vis) ? st->hist_count : max_vis;
        int start_idx = (st->hist_focus >= 0) ? st->hist_scroll : (st->hist_count - visible);
        if (start_idx < 0) start_idx = 0;
        int base_y = hist_y1 - visible * CALC_HIST_ITEM_STRIDE;
        if (base_y < 15) base_y = 15;

        for (int i = 0; i < visible; i++) {
            int idx = start_idx + i;
            if (idx < 0 || idx >= st->hist_count) continue;
            const CalcHistEntry *e = &st->hist[idx];
            bool focused = (idx == st->hist_focus);
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) continue;
            int card_y = base_y + i * CALC_HIST_ITEM_STRIDE;

            if (focused && !partial) {
                disp->draw_round_rect(card_x, card_y, card_w, CALC_HIST_ITEM_H,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, CALC_HIST_ITEM_H - 4,
                                -1, UI_COL_INK);
            } else if (!partial && i + 1 < visible) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + CALC_HIST_ITEM_H, kLightDivCol);
            }

            /* Top sub-row: "> expr" left-aligned */
            int inner_x = card_x + 6;
            int inner_w = card_w - 11;
            drawHistInput(disp, st, e->expr, focused, inner_x, card_y+2, inner_w, pan_only, flip_only);
            if (flip_only) clearHistAnswer(disp,card_x,card_y+10,card_w,12,focused,card_y+21);
            drawHistPlainResult(disp, st, *e, focused, card_x, card_w, card_y + 10, pan_only);
        }

        if (has_sb && !partial && hist_inner_h >= 12) {
            disp->draw_scrollbar(LCD_PIX_W - (kCompact ? 4 : 5), CALC_HIST_Y0 + 2, hist_inner_h - 2,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)visible,
                                 (uint32_t)start_idx);
        }
    } else {
        /* Inline Adaptive 2D Natural Display Mode */
        const int avail_h = hist_inner_h;
        bool has_sb = (st->hist_count > 1);
        int card_x = kCompact ? 2 : 3;
        int card_w = LCD_PIX_W - (has_sb ? (kCompact ? 7 : 11) : (kCompact ? 4 : 6));
        int inner_x = card_x + 6;
        int inner_w = card_w - 11;

        /* Pack visible cards (up to 3 fit in 77px) */
        int vis_idx[CALC_HIST_VISIBLE];
        CalcHistCardLayout vis_lay[CALC_HIST_VISIBLE];
        int vis_cnt = 0;
        int total_h = 0;

        if (st->hist_focus < 0 || st->hist_focus >= st->hist_count) {
            /* Editor focused: anchor newest entries at bottom */
            for (int idx = st->hist_count - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout lay;
                measureHistCard(st, &st->hist[idx], inner_w, &lay);
                int need = lay.card_h + ((vis_cnt > 0) ? 1 : 0);
                if (vis_cnt > 0 && total_h + need > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                vis_cnt++;
                total_h += need;
            }
            /* Reverse so vis_idx[0..vis_cnt-1] is oldest -> newest */
            for (int i = 0; i < vis_cnt / 2; i++) {
                int ti = vis_idx[i];
                vis_idx[i] = vis_idx[vis_cnt - 1 - i];
                vis_idx[vis_cnt - 1 - i] = ti;
                CalcHistCardLayout tl = vis_lay[i];
                vis_lay[i] = vis_lay[vis_cnt - 1 - i];
                vis_lay[vis_cnt - 1 - i] = tl;
            }
        } else {
            /* Browsing history: guarantee hist_focus is visible */
            const int f = st->hist_focus;
            vis_idx[0] = f;
            measureHistCard(st, &st->hist[f], inner_w, &vis_lay[0]);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;

            /* Expand downward first, then upward */
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < CALC_HIST_VISIBLE; idx++) {
                measureHistCard(st, &st->hist[idx], inner_w, &vis_lay[vis_cnt]);
                const int need = 1 + vis_lay[vis_cnt].card_h;
                if (total_h + need > avail_h) break;
                vis_idx[vis_cnt++] = idx;
                total_h += need;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout play;
                measureHistCard(st, &st->hist[idx], inner_w, &play);
                if (total_h + 1 + play.card_h > avail_h) break;
                for (int i = vis_cnt; i > 0; i--) {
                    vis_idx[i] = vis_idx[i - 1];
                    vis_lay[i] = vis_lay[i - 1];
                }
                vis_idx[0] = idx;
                vis_lay[0] = play;
                vis_cnt++;
                total_h += 1 + play.card_h;
            }
        }

        if (vis_cnt > 0) {
            st->hist_scroll = vis_idx[0];
        }
        bool show_sb = (vis_cnt < st->hist_count);
        int cur_y = 15 + (avail_h - total_h);
        if (cur_y < 15) cur_y = 15;

        for (int i = 0; i < vis_cnt; i++) {
            int idx = vis_idx[i];
            const CalcHistEntry *e = &st->hist[idx];
            const CalcHistCardLayout &lay = vis_lay[i];
            bool focused = (idx == st->hist_focus);
            int card_y = cur_y;
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) {
                cur_y += lay.card_h + 1;
                continue;
            }
            const auto &rb=e->view==CalcHistoryText::View::Other ? st->live_layout : lay.primary;
            if (focused && !partial) {
                disp->draw_round_rect(card_x, card_y, card_w, lay.card_h,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, lay.card_h - 4,
                                -1, UI_COL_INK);
            } else if (!partial && i + 1 < vis_cnt) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + lay.card_h, kLightDivCol);
            }

            /* Top sub-row: Input expression (compact 2D or 8px text) */
            int top_y = card_y + 2;
            if (lay.top_base>=0 && !partial) {
                int my = top_y + lay.top_base - 6;
                if (my < top_y) my = top_y;
                disp->draw_char_ascii(inner_x, my, '>', 8, UI_COL_MUTED, -1);
                {
                    flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                    calcPrettyRenderEx(&cv, e->expr,
                                       inner_x + 8, top_y, inner_w - 8, lay.top_h,
                                       0, 0, PRETTY_ALIGN_LEFT, true, flint::gfx::Color::Text, NULL);
                }
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
            } else if (lay.top_base<0) {
                drawHistInput(disp, st, e->expr, focused, inner_x, top_y, inner_w, pan_only, flip_only);
            }

            /* Bottom sub-row: Output result (2D right-aligned/pannable or 1D fallback) */
            int res_y = top_y + lay.top_h + 1;
            if (pan_only && rb.height && rb.width<=inner_w-12) {
                // Only a long plain input moved. No parse/paint for a fixed result.
                cur_y += lay.card_h + 1;
                continue;
            }
            if (flip_only || (pan_only && rb.height))
                clearHistAnswer(disp,card_x,res_y,card_w,lay.res_h,focused,card_y+lay.card_h-3);
            if (rb.height) {
                char pfx = e->visibleApprox() ? '~' : '=';
                int draw_top = (rb.height <= lay.res_h)
                                   ? (res_y + (lay.res_h - rb.height) / 2)
                                   : (res_y + 1);
                int pfx_y = draw_top + rb.baseline - 9;
                if (pfx_y < res_y) pfx_y = res_y;
                if (pfx_y + 12 > res_y + lay.res_h) pfx_y = res_y + lay.res_h - 12;

                if (rb.width <= inner_w - 12) {
                    int rx = card_x + card_w - 5 - rb.width;
                    disp->draw_char_ascii(rx - 10, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    {
                        flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                        calcPrettyRenderEx(&cv, e->visibleResult(st->live_matrix),
                                           rx, res_y, rb.width, lay.res_h,
                                           0, 0, PRETTY_ALIGN_LEFT, rb.small, flint::gfx::Color::Ink, NULL);
                    }
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
                } else {
                    int vw = inner_w - 12;
                    int max_px = rb.width - vw + 4;
                    if (max_px < 0) max_px = 0;
                    int pan = 0;
                    if (focused) {
                        pan = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan > max_px) pan = max_px;
                    }
                    disp->draw_char_ascii(inner_x, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    {
                        flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                        calcPrettyRenderEx(&cv, e->visibleResult(st->live_matrix),
                                           inner_x + 10, res_y, vw, lay.res_h,
                                           pan, 0, PRETTY_ALIGN_LEFT, rb.small, flint::gfx::Color::Ink, NULL);
                    }
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, hist_y1);
                    if (focused) {
                        if (pan > 0) {
                            disp->draw_char_ascii(card_x + 2, res_y + lay.res_h / 2 - 4, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                        if (pan < max_px) {
                            disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h / 2 - 4, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                    }
                }
                if (rb.height + 2 > lay.res_h) {
                    disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h - 8, 'v', 8, UI_COL_MUTED,
                                          focused ? UI_COL_SURFACE : UI_COL_WHITE);
                }
            } else {
                drawHistPlainResult(disp, st, *e, focused, card_x, card_w,
                                    res_y+(lay.res_h-13)/2, pan_only);
            }

            cur_y += lay.card_h + 1;
        }

        if (show_sb && !partial && hist_inner_h >= 12) {
            disp->draw_scrollbar(251, 16, hist_inner_h - 2,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)(vis_cnt > 0 ? vis_cnt : 1),
                                 (uint32_t)st->hist_scroll);
        }
    }

    if (st->hist_hscroll > st->hist_end) st->hist_hscroll = st->hist_end;

    /* Floating busy strip or transient toast at bottom of history area */
    int toast_y = hist_y1 - 16;
    if (toast_y < CALC_HIST_Y0 + 2) toast_y = CALC_HIST_Y0 + 2;
    if (st->engine.isBusy()) {
        disp->draw_round_rect(25, toast_y - 1, 208, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(24, toast_y - 2, 208, 16, UI_COL_INK, UI_COL_WHITE);
        drawUiCentered(disp, 28, toast_y + 2, toast_y, 200, UI_COL_INK, -1,
                       ui_tr("Computing... [ON] Cancel", "计算中... 按 [ON] 取消"));
    } else if (st->toast_until_ms != 0U &&
               (int32_t)(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0) {
        const char *tmsg = localizeUiMsg(st->toast_msg);
        const bool zt = UI_Display::hasNonAscii(tmsg);
        int tw = disp->measure_text_px(tmsg, zt ? 12 : 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 236) tw = 236;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, toast_y, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, toast_y + (zt ? 1 : 3), tw - 8, zt ? 12 : 8,
                                 UI_COL_WHITE, -1, tmsg);
    }

    disp->resetClip();
}

static void drawPrettyBand(UI_Display *disp, CalcState *st, const CalcHistEntry &e, bool pan) {
    const int h = st->pretty_last_res_h;
    const int y = PRETTY_Y + PRETTY_H - h;
    if (pan) disp->fillBand(PRETTY_X,y,PRETTY_W,h,UI_COL_WHITE);
    if (st->pretty_view_mode != 2 && e.displayError()) {
        disp->draw_text_centered(PRETTY_X, y + (h > 12 ? (h - 12) / 2 : 0), PRETTY_W, 12,
                                 UI_COL_MUTED, -1, localizeUiMsg(e.visibleResult(st->live_matrix)));
        st->pretty_bounds = {PRETTY_W, 12, true};
        return;
    }
    {
        flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
        calcPrettyRenderEx(&cv, st->pretty_view_mode == 2 ? e.expr : e.visibleResult(st->live_matrix),
                           PRETTY_X, y, PRETTY_W, h, st->pretty_pan_x, st->pretty_pan_y,
                           PRETTY_ALIGN_CENTER, false, flint::gfx::Color::Ink, &st->pretty_bounds);
    }
    // A clipped last column can look like a complete 5x5 matrix. Show
    // the size and two small scroll thumbs without covering the formula.
    if (e.matrix!=MatrixPreview::Ready || !e.canFlip() || st->pretty_view_mode==2) return;
    const auto rail=[&](bool vertical,int size,int span,int pan_at) {
        if (size<=span) return;
        int thumb=span*span/(size+8);
        if (thumb<6) thumb=6;
        int off=pan_at*(span-thumb)/(size+8-span);
        if (off>span-thumb) off=span-thumb;
        if (vertical) {
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y,y+h-1,UI_COL_BORDER);
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y+off,y+off+thumb-1,UI_COL_INK);
        } else {
            disp->draw_hline(PRETTY_X,PRETTY_X+PRETTY_W-1,y+h+1,UI_COL_BORDER);
            disp->draw_hline(PRETTY_X+off,PRETTY_X+off+thumb-1,y+h+1,UI_COL_INK);
        }
    };
    rail(false,st->pretty_bounds.width,PRETTY_W,st->pretty_pan_x);
    rail(true,st->pretty_bounds.height,h,st->pretty_pan_y);
}

// Only these modal pickers share the immutable panel + cursor path.
static bool picker(const CalcState *st) {
    return st->popup==POPUP_CAS || st->popup==POPUP_FUNC || st->popup==POPUP_MENU ||
           st->popup==POPUP_CATALOG || st->popup==POPUP_MODES || st->popup==POPUP_TMPL;
}

static inline void calcPopupBox(int def_x, int def_y, int def_w, int def_h,
                                int &mx, int &my, int &mw, int &mh) {
    if constexpr (kCompact) {
        mx = 1;
        my = UI_CONTENT_Y + 1;
        mw = LCD_PIX_W - 2;
        mh = UI_CONTENT_H - 2;
    } else {
        mx = def_x;
        my = def_y;
        mw = def_w;
        mh = def_h;
    }
}

static int menuFirst(int index) {
    return index<MENU_ROWS ? 0 : index-MENU_ROWS+1;
}

static void drawCalcPopup(UI_Display *disp, CalcState *st, bool moving = false) {
    if (st->popup == POPUP_NONE) return;

    if (st->popup == POPUP_VIEWS) {
        static const char *const views_en[] = {
            "1  Calc", "2  SYMB", "3  Plot", "4  NUM", "5  Matrix", "6  List"
        };
        static const char *const views_zh[] = {
            "1  计算", "2  函数", "3  绘图", "4  数表", "5  矩阵", "6  列表"
        };
        const char *const *views = ui_is_zh() ? views_zh : views_en;
        int mx, my, mw, mh;
        calcPopupBox(9, 17, 238, 92, mx, my, mw, mh);
        if (!moving) {
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            drawUiRaw(disp, mx + (kCompact ? 4 : 7), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, ui_tr("VIEWS", "切换视图"));
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 7, my + 4, my + 1, UI_COL_PILL_BG, -1, "1-6 / ENTER");
            }
        }
        const int cw = kCompact ? ((mw - 8) / 2) : 111;
        const int ch = kCompact ? 10 : 21;
        for (int i=0; i<6; ++i) {
            if (moving && i != st->old_focus && i != st->popup_sel) continue;
            const int x = kCompact ? (mx + 3 + (i % 2) * (cw + 2)) : (15 + i%2*115);
            const int y = kCompact ? (my + 12 + (i / 2) * 10) : (35 + i/2*24);
            const bool sel = i == st->popup_sel;
            disp->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            disp->draw_text_clipped(x + (kCompact ? 3 : 8), y + (kCompact ? 1 : 4),
                                    cw - (kCompact ? 6 : 10), kCompact ? 8 : 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, views[i]);
        }
    } else if (st->popup == POPUP_CONFIRM) {
        int mx, my, mw, mh;
        calcPopupBox(12, 37, 232, 50, mx, my, mw, mh);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(mx + 3, kCompact ? (my + 9) : 46, mw - 6, kCompact ? 8 : 12, UI_COL_INK, -1,
                                 st->popup_sel == 8
                                     ? ui_tr("Clear all history?", "清空全部历史记录?")
                                     : ui_tr("Erase all vars incl. M1-L9?", "清除全部变量(含M1-L9)?"));
        if constexpr (kCompact) {
            disp->draw_text_centered(mx + 3, my + 24, mw - 6, 8, UI_COL_MUTED, -1,
                                     ui_tr("OK/F5: Yes  F6: No", "确定/F5:是 F6:否"));
        } else {
            drawUiCentered(disp, mx + 3, 66, 65, mw - 6, UI_COL_MUTED, -1,
                           ui_tr("ENTER / F5: OK     F6: Cancel", "ENTER / F5: 确定   F6: 取消"));
        }
    } else if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const CalcTemplateItem *items =
            (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
        const int count =
            (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const char *title = (st->popup == POPUP_CAS)
                                ? ui_tr("CAS Templates", "CAS 常用模板")
                                : ui_tr("Math Functions", "常用数学函数");

        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int vis_rows = kCompact ? 3 : 5;
        const int sel_row = st->popup_sel / 2;
        const int scroll_row = (sel_row >= vis_rows) ? (sel_row - vis_rows + 1) : 0;
        const int old_row = st->old_focus / 2;
        const int old_scroll_row = (old_row >= vis_rows) ? (old_row - vis_rows + 1) : 0;
        const bool scrolled = kCompact && moving && (scroll_row != old_scroll_row);

        if (scrolled) {
            disp->draw_rect(mx + 2, my + 11, mw - 4, mh - 12, -1, UI_COL_WHITE);
        } else if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

            drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, title);
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, "1-0 / ENTER");
            }
        }

        const int cw = kCompact ? ((mw - 8) / 2) : 112;
        const int ch = kCompact ? 10 : 13;
        for (int i = 0; i < count; i++) {
            int row = i / 2;
            if (kCompact && (row < scroll_row || row >= scroll_row + vis_rows)) continue;
            int col = i % 2;
            int cx = kCompact ? (mx + 3 + col * (cw + 2)) : (mx + 4 + col * 116);
            int cy = kCompact ? (my + 12 + (row - scroll_row) * 10) : (my + 17 + row * 14);
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i!=st->old_focus) continue;
                disp->draw_rect(cx,cy,cw,ch,-1,UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(cx, cy, cw, ch, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((row & 1) != 0) {
                disp->draw_round_rect(cx, cy, cw, ch, -1, UI_COL_ALT_ROW);
            }

            char digit = (i < 9) ? (char)('1' + i) : '0';
            st->scratch[0]=digit; st->scratch[1]=' ';
            calcCopyStrSafe(st->scratch+2,sizeof(st->scratch)-2,items[i].label);
            disp->draw_text_clipped(cx + (kCompact ? 2 : 3), cy + (kCompact ? 1 : 3),
                                    cw - (kCompact ? 4 : 6), 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
    } else if (st->popup == POPUP_MENU) {
        int mx, my, mw, mh;
        calcPopupBox(28, 15, 200, 96, mx, my, mw, mh);
        const int vis = MENU_ROWS;

        const int scroll=menuFirst(st->popup_sel);
        const bool scrolled=moving && scroll!=menuFirst(st->old_focus);
        if (scrolled) {
            disp->draw_rect(mx+4,my+16,mw-7,13*vis,-1,UI_COL_WHITE);
        } else if (!moving) {
            // The last shadow line otherwise overwrites Close (y=112)
            // whenever the history repaints without the softkey bar.
            disp->setClip(0,UI_CONTENT_Y,LCD_PIX_W-1,UI_SOFTKEY_Y-1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, ui_tr("Menu", "主菜单"));
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, ui_tr("1-0 / OK", "1-0 / 确定"));
        }

        const bool zh_menu = ui_is_zh();
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= MENU_ITEM_COUNT) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i!=st->old_focus) continue;
                disp->draw_rect(mx+4,ry,mw-12,13,-1,UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            static_assert(MENU_ITEM_COUNT<=10,"single-digit menu shortcuts");
            st->scratch[0]=(i<9) ? char('1'+i) : '0'; st->scratch[1]='.'; st->scratch[2]=' ';
            formatMenuItem(i, zh_menu, st->scratch + 3, sizeof(st->scratch) - 3);
            disp->draw_text_clipped(mx + 8, ry, mw - 20, kCompact ? 8 : 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        if (!moving || scrolled) disp->draw_scrollbar(mx+mw-6,my+16,vis*13,MENU_ITEM_COUNT,vis,(uint32_t)scroll);
    } else if (st->popup == POPUP_CATALOG) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 14, 244, 97, mx, my, mw, mh);
        const int vis = CATALOG_ROWS;

        const bool scrolled=moving && st->cat_scroll!=st->old_scroll;
        if (scrolled) {
            // Include the old scrollbar thumb and restore alternating rows.
            disp->draw_rect(mx+4,my+15,mw-7,13*vis,-1,UI_COL_WHITE);
        } else if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

            snprintf(st->scratch, sizeof(st->scratch), "CAS [%s] %s_",
                     calcCatalogCatName(st->cat_id, zh), st->cat_query);
            drawUiClipped(disp, mx + 5, my + 4, my + 1, mw - 38, UI_COL_WHITE, -1, st->scratch);
            char ccnt[12];
            snprintf(ccnt, sizeof(ccnt), "%d", st->cat_match_count);
            int cw = disp->measure_text_px(ccnt, 8);
            disp->draw_text_raw(mx + mw - 5 - cw, my + 4, 8, UI_COL_PILL_BG, -1, ccnt);
        }

        if (st->cat_match_count <= 0) {
            drawUiCentered(disp, mx + 6, my + 38, my + 36, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("No matching commands", "无匹配命令"));
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->cat_scroll + r;
                if (idx >= st->cat_match_count) break;
                const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[idx]);
                if (e == NULL) continue;
                int ry = my + 15 + r * 13;
                bool sel = (idx == st->popup_sel);
                if (moving && !scrolled) {
                    if (!sel && idx!=st->old_focus) continue;
                    disp->draw_rect(mx+4,ry,mw-12,12,-1,UI_COL_WHITE);
                }
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 12, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 12, -1, UI_COL_ALT_ROW);
                }
                disp->draw_text_clipped(mx + 8, ry + 2, kCompact ? (mw - 18) : 110, 8,
                                        sel ? UI_COL_WHITE : UI_COL_INK, -1, e->tmpl);
                if constexpr (!kCompact) {
                    const char *eh = (zh && e->hint_zh) ? e->hint_zh : e->hint;
                    drawUiClipped(disp, mx + 120, ry + 2, ry, mw - 130,
                                  sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, eh);
                }
            }
            if ((!moving || scrolled) && st->cat_match_count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 13,
                                     (uint32_t)st->cat_match_count, (uint32_t)vis, (uint32_t)st->cat_scroll);
            }
            if constexpr (!kCompact) {
                const CalcCatalogEntry *cur = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
                const int fy = my + mh - 14;
                if (moving) {
                    if (!scrolled) { disp->endFrame(); disp->beginFrame(); }
                    disp->draw_rect(mx + 5, fy, mw - 10, 12, -1, UI_COL_WHITE);
                } else {
                    disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 16, UI_COL_BORDER);
                }
                if (cur != NULL) {
                    const char *ch = (zh && cur->hint_zh) ? cur->hint_zh : cur->hint;
                    drawUiClipped(disp, mx + 6, fy + 2, fy, mw - 12, UI_COL_MUTED, -1, ch);
                }
            }
        }
    } else if (st->popup == POPUP_EE) {
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);
        const int vis = EE_VIS_ROWS;
        const bool zh = ui_is_zh();

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        snprintf(st->scratch, sizeof(st->scratch), "EE [%s] %s_",
                 calcEeCatName(st->ee.cat_id, zh), st->ee.query);
        disp->draw_text_clipped(mx + 5, my + 1, mw - 36, 12, UI_COL_WHITE, -1, st->scratch);
        char ccnt[12];
        snprintf(ccnt, sizeof(ccnt), "%d", st->ee.match_count);
        int cw = disp->measure_text_px(ccnt, 8);
        disp->draw_text_raw(mx + mw - 5 - cw, my + 4, 8, UI_COL_PILL_BG, -1, ccnt);

        if (st->ee.match_count <= 0) {
            disp->draw_text_centered(mx + 6, my + 34, mw - 12, zh ? 12 : 8, UI_COL_MUTED, -1,
                                     calcEeUiStr(EE_STR_NO_MATCH, zh));
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->ee.scroll + r;
                if (idx >= st->ee.match_count) break;
                const EeFormulaEntry *e = calcEeGet((int)st->ee.matches[idx]);
                if (e == NULL) continue;
                int ry = my + 15 + r * 12;
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 3, ry, mw - 11, 12, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 3, ry, mw - 11, 12, -1, UI_COL_ALT_ROW);
                }
                const char *title = (zh && e->name_zh != NULL) ? e->name_zh : e->name_en;
                const char *badge = (e->kind == EE_KIND_CONST) ? "[C]"
                                    : (e->kind == EE_KIND_TMPL) ? "[CAS]"
                                    : (e->plot_f1 != NULL) ? "[EQ+P]" : "[EQ]";
                int bw = disp->measure_text_px(badge, 8);
                disp->draw_text_clipped(mx + 6, ry, mw - 20 - bw, 12,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, title);
                disp->draw_text_raw(mx + mw - 10 - bw, ry + 2, 8,
                                    sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, badge);
            }
            if (st->ee.match_count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 12,
                                     (uint32_t)st->ee.match_count, (uint32_t)vis,
                                     (uint32_t)st->ee.scroll);
            }

            /* Live 2D natural math preview of currently selected formula */
            if constexpr (!kCompact) {
                int py = my + 65;
                disp->draw_hline(mx + 3, mx + mw - 4, py - 1, UI_COL_BORDER);
                disp->draw_rect(mx + 3, py, mw - 6, mh - 67, -1, UI_COL_SURFACE);
                const EeFormulaEntry *cur = calcEeGet((int)st->ee.matches[st->popup_sel]);
                if (cur != NULL && cur->pretty != NULL) {
                    {
                        flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                        calcPrettyRenderEx(&cv, cur->pretty, mx + 5, py + 1, mw - 10, mh - 69,
                                           0, 0, PRETTY_ALIGN_CENTER, true, flint::gfx::Color::Ink, NULL);
                    }
                }
            }
        }
    } else if (st->popup == POPUP_EE_SOLVE) {
        const EeFormulaEntry *e = calcEeGet(st->ee.active_idx);
        const bool zh = (config_get_language() == LANG_CHINESE);
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

        if (e != NULL) {
            const char *title = (zh && e->name_zh != NULL) ? e->name_zh : e->name_en;
            const char *mode_hint = (e->kind == EE_KIND_EQ)
                                        ? calcEeUiStr(EE_STR_ONE_BLANK, zh)
                                        : "CAS";
            if constexpr (kCompact) {
                disp->draw_text_clipped(mx + 4, my + 2, mw - 8, 8, UI_COL_WHITE, -1, title);
            } else {
                int hw = disp->measure_text_px(mode_hint, zh ? 12 : 8);
                disp->draw_text_clipped(mx + 5, my + 1, mw - 14 - hw, 12, UI_COL_WHITE, -1, title);
                disp->draw_text_raw(mx + mw - 5 - hw, zh ? (my + 1) : (my + 4), zh ? 12 : 8,
                                    UI_COL_PILL_BG, -1, mode_hint);
                /* Compact 1-line equation reference */
                disp->draw_text_clipped(mx + 6, my + 16, mw - 12, 8, UI_COL_MUTED, -1, e->pretty);
            }

            /* Parameter rows with scrollbar */
            const int vis_rows = kCompact ? 1 : 3;
            int n = e->param_count;
            if (st->ee.field_scroll > 0 && st->ee.field_sel < st->ee.field_scroll) {
                st->ee.field_scroll = st->ee.field_sel;
            }
            if (st->ee.field_sel >= st->ee.field_scroll + vis_rows) {
                st->ee.field_scroll = (uint8_t)(st->ee.field_sel - vis_rows + 1);
            }
            for (int r = 0; r < vis_rows; r++) {
                int i = (int)st->ee.field_scroll + r;
                if (i >= n) break;
                int ry = kCompact ? (my + 13) : (my + 27 + r * 16);
                bool sel = (i == (int)st->ee.field_sel);
                int box_x = kCompact ? (mx + 26) : (mx + 40);
                int box_w = kCompact ? (mw - 50) : (mw - 88);
                int box_h = kCompact ? 13 : 14;

                disp->draw_text_clipped(mx + (kCompact ? 3 : 6), ry + 3, kCompact ? 21 : 32, 8,
                                        sel ? UI_COL_INK : UI_COL_TEXT, -1, e->params[i].sym);
                disp->draw_round_rect(box_x, ry, box_w, box_h,
                                      sel ? UI_COL_INK : UI_COL_BORDER,
                                      sel ? UI_COL_SURFACE : UI_COL_WHITE);
                snprintf(st->scratch, sizeof(st->scratch), "%s%s",
                         st->ee.fields[i], sel ? "_" : "");
                disp->draw_text_clipped(box_x + 3, ry + 3, box_w - 6, 8, UI_COL_INK, -1, st->scratch);

                if (e->params[i].unit != NULL && e->params[i].unit[0] != '\0') {
                    disp->draw_text_clipped(box_x + box_w + 3, ry + 3, kCompact ? 18 : 36, 8,
                                            UI_COL_MUTED, -1, e->params[i].unit);
                }
            }
            if (n > vis_rows) {
                disp->draw_scrollbar(mx + mw - 5, kCompact ? (my + 13) : (my + 27),
                                     vis_rows * (kCompact ? 13 : 16),
                                     (uint32_t)n, (uint32_t)vis_rows, (uint32_t)st->ee.field_scroll);
            }

            /* Bottom result banner */
            const char *res_text = st->ee.solve_pending
                                       ? calcEeUiStr(EE_STR_SOLVING, zh)
                                       : (st->ee.result_banner[0] != '\0')
                                             ? localizeUiMsg(st->ee.result_banner)
                                             : ((e->kind == EE_KIND_EQ)
                                                    ? ui_tr("10k/4.7u/100n/j ok  ENTER:Solve", "支持10k/4.7u/j  ENTER:求解")
                                                    : ui_tr("Edit slots & press ENTER/Solve", "填参数后按 ENTER 求解"));
            disp->draw_round_rect(mx + (kCompact ? 2 : 4), my + mh - (kCompact ? 12 : 18),
                                  mw - (kCompact ? 4 : 8), kCompact ? 11 : 15, -1, UI_COL_INK);
            if constexpr (kCompact) {
                disp->draw_text_centered(mx + 3, my + mh - 10, mw - 6, 8,
                                         UI_COL_WHITE, -1, res_text);
            } else {
                drawUiCentered(disp, mx + 6, my + mh - 15, my + mh - 17, mw - 12,
                               UI_COL_WHITE, -1, res_text);
            }
        }
    } else if (st->popup == POPUP_SYSPLOT_TF && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(4, 14, 248, 97, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 5), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("G(s) Transfer Function", "G(s) 传递函数"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 5, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        sp->editing_tf ? ui_tr("DN:Presets", "下键:预设") : ui_tr("UP:Edit G(s)", "上键:编辑"));
        }

        /* Editable G(s) input box */
        int by = my + (kCompact ? 12 : 17);
        disp->draw_text_raw(mx + (kCompact ? 3 : 5), by + (kCompact ? 2 : 3), 8, UI_COL_INK, -1, "G=");
        disp->draw_round_rect(mx + (kCompact ? 17 : 20), by, mw - (kCompact ? 20 : 25), kCompact ? 12 : 14,
                              sp->editing_tf ? UI_COL_INK : UI_COL_BORDER,
                              sp->editing_tf ? UI_COL_SURFACE : UI_COL_WHITE);
        snprintf(st->scratch, sizeof(st->scratch), "%s%s", sp->edit_buf, sp->editing_tf ? "_" : "");
        disp->draw_text_clipped(mx + (kCompact ? 20 : 24), by + (kCompact ? 2 : 3), mw - (kCompact ? 26 : 33), 8, UI_COL_INK, -1, st->scratch);

        /* Preset list */
        disp->draw_hline(mx + 4, mx + mw - 5, my + (kCompact ? 26 : 34), UI_COL_BORDER);
        const int n_pr = calcSysPresetCount();
        const int vis = kCompact ? 1 : 4;
        int sc = 0;
        if (sp->preset_sel >= vis) sc = sp->preset_sel - vis + 1;
        if (sc > n_pr - vis && n_pr > vis) sc = n_pr - vis;
        for (int r = 0; r < vis; r++) {
            int idx = sc + r;
            if (idx >= n_pr) break;
            const SysTfPreset *pr = calcSysPresetGet(idx);
            if (pr == NULL) continue;
            int ry = kCompact ? (my + 28) : (my + 36 + r * 14);
            bool sel = (!sp->editing_tf && idx == sp->preset_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, kCompact ? 12 : 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, kCompact ? 12 : 13, -1, UI_COL_ALT_ROW);
            }
            const char *lbl = (zh && pr->label_zh) ? pr->label_zh : pr->label_en;
            if constexpr (kCompact) {
                disp->draw_text_clipped(mx + 6, ry + 2, mw - 16, 8,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, pr->expr);
            } else {
                disp->draw_text_clipped(mx + 7, ry, 108, 12,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, lbl);
                disp->draw_text_clipped(mx + 118, ry + 2, mw - 128, 8,
                                        sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, pr->expr);
            }
        }
        if (n_pr > vis) {
            disp->draw_scrollbar(mx + mw - 6, my + (kCompact ? 28 : 36), vis * (kCompact ? 12 : 14),
                                 (uint32_t)n_pr, (uint32_t)vis, (uint32_t)sc);
        }
    } else if (st->popup == POPUP_SYSPLOT_INFO && st->sys_plot != NULL) {
        const SysPlotSession *sp = st->sys_plot;
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 95, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("System Margins & Poles/Zeros", "系统裕度与零极点"));

        disp->setClip(mx + 1, my + (kCompact ? 11 : 15), mx + mw - 2, my + mh - 2);
        int y = my + (kCompact ? 12 : (zh ? 16 : 18));
        const int step = kCompact ? 8 : 12;
        snprintf(st->scratch, sizeof(st->scratch), "G(s)=%s", sp->expr);
        disp->draw_text_clipped(mx + (kCompact ? 3 : 6), y + ((zh && !kCompact) ? 2 : 0), mw - 12, 8, UI_COL_INK, -1, st->scratch);
        y += step;

        if (sp->info_has_pm) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "PM: %.2f deg  w_gc=%.3g rad/s" : "PM: %.2f deg  at w_gc=%.3g rad/s",
                     sp->info_pm_deg, sp->info_w_gc);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), "%s",
                     zh ? "PM: 无穷 (无 0dB 穿越)" : "PM: inf (no 0 dB crossover)");
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        if (sp->info_has_gm) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "GM: %+.2f dB  w_pc=%.3g rad/s" : "GM: %+.2f dB  at w_pc=%.3g rad/s",
                     sp->info_gm_db, sp->info_w_pc);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), "%s",
                     zh ? "GM: 无穷 (无 -180deg 穿越)" : "GM: inf (no -180 deg crossover)");
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        int pos = snprintf(st->scratch, sizeof(st->scratch),
                           zh ? "极点(%d): " : "Poles(%d): ", sp->info_n_poles);
        for (int i = 0; i < sp->info_n_poles && pos < (int)sizeof(st->scratch) - 18; i++) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, ", ");
            if (fabs(sp->info_poles[i].im) > 1e-3) {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f%+.2fj",
                                sp->info_poles[i].re, sp->info_poles[i].im);
            } else {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f",
                                sp->info_poles[i].re);
            }
        }
        if (sp->info_n_poles == 0) snprintf(st->scratch, sizeof(st->scratch), "%s", zh ? "极点(0): 无" : "Poles(0): none");
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_TEXT, -1, st->scratch);
        y += 12;

        pos = snprintf(st->scratch, sizeof(st->scratch),
                       zh ? "零点(%d): " : "Zeros(%d): ", sp->info_n_zeros);
        for (int i = 0; i < sp->info_n_zeros && pos < (int)sizeof(st->scratch) - 18; i++) {
            if (i > 0) pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, ", ");
            if (fabs(sp->info_zeros[i].im) > 1e-3) {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f%+.2fj",
                                sp->info_zeros[i].re, sp->info_zeros[i].im);
            } else {
                pos += snprintf(st->scratch + pos, sizeof(st->scratch) - (size_t)pos, "%.2f",
                                sp->info_zeros[i].re);
            }
        }
        if (sp->info_n_zeros == 0) snprintf(st->scratch, sizeof(st->scratch), "%s", zh ? "零点(0): 无" : "Zeros(0): none");
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_MUTED, -1, st->scratch);
        y += 12;

        if (sp->kind == SYSPLOT_RLOCUS && sp->rlocus.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "临界稳定: K_cr=%.3g  w=%.3g" : "RLocus Crit: K_cr=%.3g  w=%.3g",
                     sp->rlocus.k_crit, sp->rlocus.w_crit);
        } else {
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "阶次: 分子=%d 分母=%d  F1-F3:视图" : "Order: num=%d den=%d  F1-F3:View",
                     sp->tf.num.deg, sp->tf.den.deg);
        }
        drawUiClipped(disp, mx + 6, y, y, mw - 12, UI_COL_INK, -1, st->scratch);
        disp->resetClip();
    } else if (st->popup == POPUP_VARS) {
        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int vis = VARS_VIS_ROWS;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  st->engine.varsReadFailed()
                      ? ui_tr("VARS: session only", "变量: 仅本次有效")
                      : ui_tr("Variables (VARS)", "用户变量 (VARS)"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("OK:Ins DEL:Rm", "确定:插 BS:删"));
        }

        if (st->vars_pending || st->purge_pending) {
            drawUiCentered(disp, mx + 6, my + (kCompact ? 20 : 40), my + (kCompact ? 18 : 38), mw - 12, UI_COL_MUTED, -1,
                           ui_tr("Loading...", "读取中..."));
        } else if (st->vars_list.count <= 0) {
            drawUiCentered(disp, mx + 6, my + (kCompact ? 18 : 38), my + (kCompact ? 16 : 34), mw - 12, UI_COL_MUTED, -1,
                           ui_tr("No user variables", "暂无用户变量"));
            if constexpr (!kCompact) {
                drawUiCentered(disp, mx + 6, my + 52, my + 50, mw - 12, UI_COL_MUTED, -1,
                               ui_tr("Use a:=5 or f(x):=x^2", "可用 a:=5 或 f(x):=x^2 定义"));
            }
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->vars_scroll + r;
                if (idx >= st->vars_list.count) break;
                int ry = my + (kCompact ? 13 : 17) + r * (kCompact ? 13 : 14);
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
                }
                char plain_prev[sizeof(st->vars_list.items[idx].preview)];
                calcFormatPlainDisplay(st->vars_list.items[idx].preview, plain_prev, sizeof(plain_prev));
                snprintf(st->scratch, sizeof(st->scratch), "%s = %s",
                         st->vars_list.items[idx].name, localizeUiMsg(plain_prev));
                drawUiClipped(disp, mx + 8, ry + 3, ry, mw - 20,
                              sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
            }
            if (st->vars_list.count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + (kCompact ? 13 : 17), vis * (kCompact ? 13 : 14),
                                     (uint32_t)st->vars_list.count, (uint32_t)vis, (uint32_t)st->vars_scroll);
            }
        }
    } else if (st->popup == POPUP_PRETTY) {
        int mx, my, mw, mh;
        calcPopupBox(6, 16, 244, 93, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);

        if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
            const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
            const bool zh = ui_is_zh();
            static const char *const kModeNamesEn[3] = { "Both", "Result", "Input" };
            static const char *const kModeNamesZh[3] = { "全部", "结果", "输入" };
            const char *const *kModeNames = zh ? kModeNamesZh : kModeNamesEn;
            snprintf(st->scratch, sizeof(st->scratch), "2D [%s] #%d/%d",
                     kModeNames[st->pretty_view_mode % 3],
                     st->pretty_hist_idx + 1, st->hist_count);
            if (e.matrix==MatrixPreview::Ready && e.canFlip() && st->live_shape && st->pretty_view_mode!=2) {
                if (st->live_shape>CALC_PREVIEW_FLAT)
                    snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d n=%u",
                             kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                             unsigned(st->live_shape-CALC_PREVIEW_FLAT));
                else snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d %ux%u",
                              kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                              unsigned(st->live_shape>>4),unsigned(st->live_shape&15));
            }
            if (e.view==CalcHistoryText::View::Other && e.matrix_digits && st->pretty_view_mode!=2) {
                const size_t n=strlen(st->scratch);
                snprintf(st->scratch+n,sizeof(st->scratch)-n,
                         zh ? " ~%u位" : " ~%u sig", unsigned(e.matrix_digits));
            }
            const char *rhint = zh ? "SH:边缘" : "SH: Edges";
            int rw = disp->measure_text_px(rhint, zh ? 12 : 8);
            drawUiClipped(disp, mx + 5, my + 4, my + 1, mw - 14 - rw, UI_COL_WHITE, -1, st->scratch);
            drawUiRight(disp, mx + mw - 5, my + 4, my + 1, UI_COL_PILL_BG, -1, rhint);
            st->pretty_last_res_h = PRETTY_H;
            if (st->pretty_view_mode == 0) {
                /* Both mode: input expr in top band (up to 28px), divider, result in bottom band */
                CalcPrettyBounds eb;
                bool small_in = false;
                int in_h = 26;
                if (calcPrettyMeasure(e.expr, false, &eb) && eb.ok && eb.height <= 26) {
                    in_h = (eb.height < 16) ? 18 : (eb.height + 4);
                } else {
                    small_in = true;
                    if (calcPrettyMeasure(e.expr, true, &eb) && eb.ok) {
                        in_h = eb.height + 4;
                        if (in_h < 14) in_h = 14;
                        if (in_h > 28) in_h = 28;
                    }
                }
                {
                    flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                    calcPrettyRenderEx(&cv, e.expr, PRETTY_X, PRETTY_Y, PRETTY_W, in_h,
                                       0, 0, PRETTY_ALIGN_LEFT, small_in, flint::gfx::Color::Text, NULL);
                }
                disp->draw_hline(PRETTY_X+2, PRETTY_X+PRETTY_W-3, PRETTY_Y+in_h+1, kLightDivCol);
                st->pretty_last_res_h = PRETTY_H-in_h-3;
            }
            drawPrettyBand(disp, st, e, false);
        }
    } else if (st->popup == POPUP_PLOT_CALC) {
        int mx, my, mw, mh;
        calcPopupBox(28, 15, 200, 96, mx, my, mw, mh);
        const int vis = PLOT_CALC_VIS_ROWS;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        int fk = calcPlotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : calcFirstActivePlotSlot(st);
        if (fk < 0) fk = 0;
        snprintf(st->scratch, sizeof(st->scratch), ui_tr("Plot Analysis (f%d)", "图像分析 (f%d)"), fk + 1);
        drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, st->scratch);
        drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, ui_tr("1-0 / OK", "1-0 / 确定"));

        int scroll = 0;
        if (st->popup_sel >= vis) scroll = st->popup_sel - vis + 1;
        if (scroll > PLOT_CALC_COUNT - vis) scroll = PLOT_CALC_COUNT - vis;

        const char *const *items = ui_is_zh() ? kPlotCalcZh : kPlotCalc;
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= PLOT_CALC_COUNT) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", (i < 9) ? (i + 1) : 0, items[i]);
            disp->draw_text_clipped(mx + 8, ry, mw - 20, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13, PLOT_CALC_COUNT, vis, (uint32_t)scroll);
    } else if (st->popup == POPUP_LIST && st->grid.stats) {
        GridEditor &ed = st->grid;
        stats_view::draw(disp, ed.report, ed.stats, ed.point, ed.data.slot+1, g_view->stats_trace);
    } else if (gridPopup(st->popup) && !st->grid.editing) {
        const GridEditor &ed = st->grid;
        const CalcGrid &g = ed.data;
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 96, mx, my, mw, mh);
        if (!moving) {
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            drawUiRaw(disp, mx + (kCompact ? 4 : 7), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                      g.matrix ? ui_tr("Matrix    M1 - M9", "矩阵  M1 - M9")
                               : ui_tr("List    L1 - L9", "列表  L1 - L9"));
            if (ed.pending && g.cmd == GRID_INDEX) {
                drawUiCentered(disp, mx + 3, kCompact ? (my + 20) : 58, kCompact ? (my + 18) : 56, mw - 6, UI_COL_MUTED, -1,
                               ui_tr("Reading slots...", "读取槽位中..."));
                return;  // no empty placeholders while the catalog is unknown
            }
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_WHITE, -1, ui_tr("1-9: Edit", "1-9: 编辑"));
            }
        }
        const int cw = kCompact ? ((mw - 8) / 3) : 76;
        const int ch = kCompact ? 10 : 19;
        for (int i=0; i<9; ++i) {
            if (moving && i != st->old_focus && i != g.slot) continue;
            const int x = kCompact ? (mx + 3 + (i % 3) * (cw + 1)) : (12 + i%3*78);
            const int y = kCompact ? (my + 12 + (i / 3) * 10) : (33 + i/3*21);
            const bool sel = i == g.slot;
            const int size = g.sizes[i];
            char info[16];
            if (size == 255 || !size) calcCopyStrSafe(info, sizeof(info), size ? ui_tr("Other", "其他") : ui_tr("Empty", "空"));
            else if (g.matrix) snprintf(info, sizeof(info), "%dx%d", size/8, size%8);
            else snprintf(info, sizeof(info), "%d", size);
            snprintf(st->scratch, sizeof(st->scratch), kCompact ? "%c%d:%s" : "%c%d  %s", g.matrix ? 'M' : 'L', i+1, info);
            disp->draw_round_rect(x, y, cw, ch, sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            if constexpr (kCompact) {
                disp->draw_text_clipped(x + 2, y + 1, cw - 4, 8, sel ? UI_COL_WHITE : UI_COL_INK, -1, st->scratch);
            } else {
                drawUiCentered(disp, x+1, y+6, y+3, cw-2, sel ? UI_COL_WHITE : UI_COL_INK, -1, st->scratch);
            }
        }
        if (!moving && !kCompact)
            drawUiCentered(disp, mx + 3, 99, 97, mw - 6, UI_COL_MUTED, -1,
                           g.matrix ? ui_tr("F3: Op    F4: Insert    F5: Evaluate", "F3:运算  F4:插入  F5:求值")
                                    : ui_tr("NUM: Stats   F3: Op   F4/F5: Ins/Eval", "NUM:统计  F3:运算  F4/F5:插/算"));
    } else if (st->popup == POPUP_MATRIX) {
        const GridEditor *m = &st->grid;
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 96, mx, my, mw, mh);

        if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
            snprintf(st->scratch, sizeof(st->scratch), "M%d%s  %dx%d [%s]", m->data.slot+1, m->dirty ? "*" : "",
                     m->data.rows, m->data.cols, matOpLabel(m->op));
            drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
            if constexpr (!kCompact) {
                drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                            ui_tr("SH: F1/2 -  F5 Eval", "SH:F1/2减  F5求值"));
            }
        }
        int cell_w = (mw - 12) / m->data.cols;
        if (cell_w > 56) cell_w = 56;
        int cell_h = kCompact ? 6 : 12;
        int grid_w = cell_w * m->data.cols;
        int gx0 = mx + (mw - grid_w) / 2;
        int gy0 = my + (kCompact ? 11 : 17);

        if constexpr (kCompact) disp->setClip(mx + 1, my + 11, mx + mw - 2, my + mh - 11);
        for (int r = 0; r < m->data.rows; r++) {
            for (int c = 0; c < m->data.cols; c++) {
                int cx = gx0 + c * cell_w;
                int cy = gy0 + r * (cell_h + 1);
                bool sel = (r == m->r && c == m->c);
                if (moving && !sel && 5*r+c != st->old_focus) continue;
                disp->draw_rect(cx, cy, cell_w - 1, cell_h,
                                sel ? UI_COL_INK : UI_COL_BORDER,
                                sel ? UI_COL_FOCUS_BG : ((r & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE));
                if constexpr (!kCompact) {
                    const char *val = m->data.cells[5*r+c][0] ? m->data.cells[5*r+c] : "0";
                    disp->draw_text_clipped(cx + 2, cy + 3, cell_w - 5, 8,
                                            sel ? UI_COL_WHITE : UI_COL_TEXT, -1, val);
                }
            }
        }
        if constexpr (kCompact) disp->resetClip();
        if (moving) {
            // Flush the two cells and the disjoint value strip separately.
            disp->endFrame();
            disp->beginFrame();
            disp->draw_rect(mx+6, my+mh-10, mw-12, 8, -1, UI_COL_WHITE);
        } else disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 12, UI_COL_BORDER);
        snprintf(st->scratch, sizeof(st->scratch), "R%d C%d = %s_", m->r + 1, m->c + 1,
                 m->data.cells[5*m->r+m->c]);
        disp->draw_text_clipped(mx + 6, my + mh - 10, mw - 12, 8, UI_COL_MUTED, -1, st->scratch);
    } else if (st->popup == POPUP_LIST) {
        GridEditor *l = &st->grid;
        int mx, my, mw, mh;
        calcPopupBox(14, 14, 228, 97, mx, my, mw, mh);
        const int vis = LIST_VIS_ROWS;
        const int old_rows = l->painted_rows;
        const bool added = old_rows != l->data.rows;
        l->painted_rows = l->data.rows;
        if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        }
        if (!moving || added) {
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
            snprintf(st->scratch, sizeof(st->scratch), "L%d%s  (%d) [%s]", l->data.slot+1, l->dirty ? "*" : "",
                     l->data.rows, listOpLabel(l->op));
            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, st->scratch);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("SH+F5: Eval", "SH+F5:求值"));
        }
        for (int r = 0; r < vis; r++) {
            int idx = l->scroll + r;
            if (idx >= l->data.rows) break;
            int ry = my + 15 + r * 13;
            bool sel = (idx == l->r);
            if (moving && idx < old_rows && st->old_scroll == l->scroll && !sel && idx != st->old_focus) continue;
            if (moving) disp->draw_rect(mx+4, ry, mw-14, 12, -1, UI_COL_WHITE);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 14, 12, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 14, 12, -1, UI_COL_ALT_ROW);
            }
            const char *val = l->data.cells[idx][0] ? l->data.cells[idx] : "_";
            snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx + 1, val);
            disp->draw_text_clipped(mx + 8, ry + 2, mw - 22, 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        if (l->data.rows > vis && (!moving || added || st->old_scroll != l->scroll)) {
            if (moving) disp->draw_rect(mx+mw-6, my+15, 3, vis*13, -1, UI_COL_WHITE);
            disp->draw_scrollbar(mx + mw - 6, my + 15, vis * 13,
                                 (uint32_t)l->data.rows, (uint32_t)vis, (uint32_t)l->scroll);
        }
        if (!moving && !kCompact) {
            disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 16, UI_COL_BORDER);
            drawUiClipped(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                          ui_tr("<> Pg  SH+Up/Dn Ends  SH+F1 Insert", "<>翻页  SH+上下首尾  SH+F1插入"));
        }
    } else if (st->popup == POPUP_CHARS) {
        int mx, my, mw, mh;
        calcPopupBox(10, 17, 236, 92, mx, my, mw, mh);
        const int cols = 6;

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch), ui_is_zh() ? "特殊符号 (%s)" : "Special Chars (%s)",
                 flint::pal::keymap::labels().chars_combo);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("OK:Insert", "确定:插入"));
        }

        int cw = (mw - (kCompact ? 6 : 10)) / cols;
        int ch = kCompact ? 8 : 16;
        int gx0 = mx + (mw - cw * cols) / 2;
        for (int i = 0; i < CHARS_COUNT; i++) {
            int r = i / cols;
            int c = i % cols;
            int cx = gx0 + c * cw;
            int cy = kCompact ? (my + 11 + r * 8) : (my + 18 + r * (ch + 1));
            bool sel = (i == st->popup_sel);
            disp->draw_round_rect(cx, cy, cw - (kCompact ? 1 : 2), ch,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : ((r & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE));
            disp->draw_text_centered(cx + 1, cy + (kCompact ? 0 : 4), cw - (kCompact ? 2 : 4), 8,
                                     sel ? UI_COL_WHITE : UI_COL_TEXT, -1, kCharsItems[i].label);
        }
    } else if (st->popup == POPUP_PLOT_SETUP) {
        static const char *const kLabels[4] = { "Xmin:", "Xmax:", "Ymin:", "Ymax:" };
        int mx, my, mw, mh;
        calcPopupBox(10, 14, 236, 96, mx, my, mw, mh);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->resetClip();
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("Plot Window Setup", "绘图窗口设置"));
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1,
                        ui_tr("Expr ok (pi)", "支持表达式(pi)"));
        }

        for (int i = 0; i < 4; i++) {
            int ry = kCompact ? (my + 11 + i * 8) : (my + 17 + i * 15);
            int box_x = kCompact ? (mx + 34) : (mx + 46);
            int box_w = kCompact ? (mw - 38) : (mw - 54);
            int box_h = kCompact ? 8 : 13;
            bool sel = (i == st->form_sel);
            disp->draw_text_raw(mx + (kCompact ? 3 : 8), ry + (kCompact ? 0 : 3), 8, UI_COL_TEXT, -1, kLabels[i]);
            disp->draw_round_rect(box_x, ry, box_w, box_h,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_SURFACE : UI_COL_WHITE);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->draw_text_clipped(box_x + 3, ry + (kCompact ? 0 : 3), box_w - 6, 8, UI_COL_INK, -1, st->scratch);
        }
        if constexpr (!kCompact) {
            drawUiCentered(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("F1:Std  F2:Trig  F3:1:1  F5:OK", "F1:标准  F2:三角  F3:1:1  F5:确定"));
        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        const bool area = st->popup == POPUP_INTEGRAL;
        const bool zh = ui_is_zh();
        static const char *const kLabelsEn[2] = { "Xstart:", "Xstep:" };
        static const char *const kLabelsZh[2] = { "起点:", "步长:" };
        static const char *const kBoundsEn[2] = { "From:", "To:" };
        static const char *const kBoundsZh[2] = { "下限:", "上限:" };
        int mx, my, mw, mh;
        calcPopupBox(10, 24, 236, area ? 76 : 70, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        if (area) snprintf(st->scratch, sizeof(st->scratch),
                           zh ? "定积分 f%d(x)  [%s]" : "Signed integral of f%d(x)  [%s]",
                           st->plot_root_slot1+1, st->deg_mode ? "DEG" : "RAD");
        else snprintf(st->scratch, sizeof(st->scratch),
                      zh ? "数表设置 (%s+%s)" : "Table Setup (%s+%s)",
                      flint::pal::keymap::labels().shift, flint::pal::keymap::labels().num);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);

        for (int i = 0; i < 2; i++) {
            int ry = kCompact ? (my + 12 + i * 11) : (my + 19 + i * 17);
            int box_x = kCompact ? (mx + 38) : (mx + 56);
            int box_w = kCompact ? (mw - 42) : (mw - 64);
            int box_h = kCompact ? 10 : 14;
            bool sel = (i == st->form_sel);
            const char *flbl = area ? (zh ? kBoundsZh[i] : kBoundsEn[i])
                                    : (zh ? kLabelsZh[i] : kLabelsEn[i]);
            drawUiRaw(disp, mx + (kCompact ? 3 : 8), ry + (kCompact ? 1 : 3), ry + 1, UI_COL_TEXT, -1, flbl);
            disp->draw_round_rect(box_x, ry, box_w, box_h,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_SURFACE : UI_COL_WHITE);
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", st->form_buf[i], sel ? "_" : "");
            disp->draw_text_clipped(box_x + 3, ry + (kCompact ? 1 : 3), box_w - 6, 8, UI_COL_INK, -1, st->scratch);
        }
        if (area) {
            const char *text = st->follow_root
                                   ? ui_tr("Integrating... ON:Cancel", "积分计算中... ON:取消")
                                   : st->form_buf[2][0] ? localizeUiMsg(st->form_buf[2])
                                                        : ui_tr("Set bounds, ENTER for estimate", "设置上下限后按 ENTER 计算");
            disp->draw_round_rect(mx + (kCompact ? 2 : 5), kCompact ? (my + mh - 11) : (my + 55),
                                  mw - (kCompact ? 4 : 10), kCompact ? 10 : 16, -1, UI_COL_INK);
            if constexpr (kCompact) {
                disp->draw_text_centered(mx + 3, my + mh - 10, mw - 6, 8, UI_COL_WHITE, -1, text);
            } else {
                drawUiCentered(disp, mx+7, my+59, my+57, mw-14, UI_COL_WHITE, -1, text);
            }
        } else if constexpr (!kCompact) {
            drawUiCentered(disp, mx + 6, my + mh - 12, my + mh - 14, mw - 12, UI_COL_MUTED, -1,
                           ui_tr("UP/DN:Field  ENTER/F5:Apply", "上下:切换栏  ENTER/F5:应用"));
        }
    } else if (st->popup == POPUP_JUMP_X) {
        int mx, my, mw, mh;
        calcPopupBox(30, 32, 196, 54, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1,
                  ui_tr("Jump Trace to x =", "跳转追踪至 x ="));

        disp->draw_round_rect(mx + (kCompact ? 4 : 8), kCompact ? (my + 13) : (my + 19),
                              mw - (kCompact ? 8 : 16), kCompact ? 12 : 15, UI_COL_INK, UI_COL_SURFACE);
        snprintf(st->scratch, sizeof(st->scratch), "%s_", st->form_buf[0]);
        disp->draw_text_clipped(mx + (kCompact ? 7 : 12), kCompact ? (my + 15) : (my + 23),
                                mw - (kCompact ? 14 : 24), 8, UI_COL_INK, -1, st->scratch);
        drawUiCentered(disp, mx + 4, kCompact ? (my + 28) : (my + 40), kCompact ? (my + 27) : (my + 39),
                       mw - 8, UI_COL_MUTED, -1,
                       ui_tr("Supports pi, e, /  [ENTER] Go", "支持 pi, e, /  [ENTER] 跳转"));
    } else if (st->popup == POPUP_TMPL) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(8, 15, 240, 95, mx, my, mw, mh);
        if (!moving) {
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        }
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, ui_tr("2D Templates", "2D 数学模板"));
        if constexpr (!kCompact) {
            const char *tname = calcNatTemplateName((NatTemplateId)(st->popup_sel % NAT_TMPL_COUNT), zh);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, UI_COL_PILL_BG, -1, tname);
        }

        const int cw = kCompact ? ((mw - 6) / 4) : 56;
        const int ch = kCompact ? 10 : 24;
        for (int i = 0; i < NAT_TMPL_COUNT; ++i) {
            bool sel = (i == st->popup_sel);
            if (moving && !sel && i != st->old_focus) continue;
            int col = i % 4;
            int row = i / 4;
            int cx = kCompact ? (mx + 3 + col * cw) : (mx + 5 + col * 58);
            int cy = kCompact ? (my + 12 + row * 10) : (my + 16 + row * 26);
            if (moving) disp->draw_rect(cx, cy, cw, ch, -1, UI_COL_WHITE);
            disp->draw_round_rect(cx, cy, cw, ch,
                                  sel ? UI_COL_INK : UI_COL_BORDER,
                                  sel ? UI_COL_FOCUS_BG : UI_COL_ALT_ROW);
            if constexpr (kCompact) {
                disp->draw_text_centered(cx + 1, cy + 1, cw - 2, 8,
                                         sel ? UI_COL_WHITE : UI_COL_INK, -1,
                                         calcNatTemplateName((NatTemplateId)i, false));
            } else {
                {
                    flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                    calcNatDrawTemplateIcon(&cv, (NatTemplateId)i, cx, cy, cw, ch,
                                            sel ? flint::gfx::Color::Background : flint::gfx::Color::Ink);
                }
            }
        }
    } else if (st->popup == POPUP_MODES) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(16, 15, 224, 96, mx, my, mw, mh);
        const int vis = MENU_ROWS; /* 6 visible rows x 13px with scrollbar on 256x127 */

        const int scroll = menuFirst(st->popup_sel);
        const bool scrolled = moving && scroll != menuFirst(st->old_focus);
        if (scrolled) {
            disp->draw_rect(mx + 4, my + 16, mw - 7, 13 * vis, -1, UI_COL_WHITE);
        } else if (!moving) {
            disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_SOFTKEY_Y - 1);
            if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
            disp->resetClip();
            disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
            char modes_title[40];
            snprintf(modes_title, sizeof(modes_title), zh ? "模式设置 (%s)" : "Modes (%s)",
                     flint::pal::keymap::labels().modes_combo);
            drawUiRaw(disp, mx + 6, my + 4, my + 1, UI_COL_WHITE, -1, modes_title);
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1,
                        ui_tr("OK:Toggle", "确定:切换"));
        }

        char contrast_row[40];
        if constexpr (flint::pal::caps().has_contrast) {
            snprintf(contrast_row, sizeof(contrast_row),
                     zh ? "屏幕对比度: %d (左右)" : "Contrast: %d (L/R)", config_get_contrast());
        } else {
            snprintf(contrast_row, sizeof(contrast_row),
                     zh ? "屏幕对比度: 无" : "Contrast: N/A");
        }
        char digits_row[40];
        const uint8_t digits = config_get_calc_digits();
        if (digits) snprintf(digits_row, sizeof(digits_row),
                             zh ? "有效位数: %u (左右)" : "Sig digits: %u (L/R)", (unsigned)digits);
        else calcCopyStrSafe(digits_row, sizeof(digits_row),
                         zh ? "有效位数: CAS (默认12)" : "Sig digits: CAS (default 12)");
        const char *rows[MODE_ROWS] = {
            st->deg_mode ? (zh ? "角度制: 角度 (DEG)" : "Angle: Degrees (DEG)")
                         : (zh ? "角度制: 弧度 (RAD)" : "Angle: Radians (RAD)"),
            st->approx_mode ? (zh ? "输出格式: 小数 (DEC)" : "Format: Decimal (DEC)")
                            : (zh ? "输出格式: 精确 (EXACT)" : "Format: Exact (EXACT)"),
            st->pretty_mode ? (zh ? "2D 数学显示: 开" : "2D Math Display: ON")
                            : (zh ? "2D 数学显示: 关" : "2D Math Display: OFF"),
            st->natural_mode ? (zh ? "2D 自然输入: 开" : "2D Natural Input: ON")
                             : (zh ? "2D 自然输入: 关" : "2D Natural Input: OFF"),
            contrast_row,
            config_get_calc_scientific()
                ? (zh ? "小数记法: 科学 (SCI)" : "Decimal notation: SCI")
                : (zh ? "小数记法: 自动 (Auto)" : "Decimal notation: Auto"),
            digits_row
        };
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= MODE_ROWS) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (moving && !scrolled) {
                if (!sel && i != st->old_focus) continue;
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_WHITE);
            }
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            disp->draw_text_clipped(mx + 8, ry, mw - 20, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, rows[i]);
        }
        if (!moving || scrolled) {
            disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13, MODE_ROWS, vis, (uint32_t)scroll);
        }
    } else if (st->popup == POPUP_HELP) {
        const bool zh = ui_is_zh();
        int mx, my, mw, mh;
        calcPopupBox(6, 15, 244, 95, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch),
                 zh ? "按键帮助 (%d/2)" : "Keymap Help (%d/2)", (st->help_page & 1) + 1);
        drawUiRaw(disp, mx + 4, kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);
        if constexpr (!kCompact) {
            drawUiRight(disp, mx + mw - 6, my + 4, my + 1, kIsMono1 ? UI_COL_WHITE : UI_COL_PILL_BG, -1,
                        zh ? "左右:翻页 F6:关" : "L/R:Page F6:X");
        }

        const auto &lines = flint::pal::keymap::calc_help(st->help_page, zh);
        if constexpr (kCompact) {
            for (int i = 0; i < 3; i++) {
                disp->draw_text_clipped(mx + 3, my + 13 + i * 9, mw - 6, 8,
                                        UI_COL_TEXT, -1, lines[static_cast<size_t>(i)]);
            }
        } else {
            for (int i = 0; i < 6; i++) {
                drawUiClipped(disp, mx + 6, my + 18 + i * 12, my + 16 + i * 12, mw - 12,
                              UI_COL_TEXT, -1, lines[static_cast<size_t>(i)]);
            }
        }
    }
    if (gridPopup(st->popup) && (st->grid.confirm || st->grid.pending)) {
        const GridEditor &ed = st->grid;
        const bool zh = ui_is_zh();
        char name[3];
        ed.data.name(name);
        if (ed.confirm == GRID_PROMPT_OMIT)
            snprintf(st->scratch, sizeof(st->scratch),
                     zh ? "%s[%d] 为空，跳过全部空位?" : "%s[%d] blank. Omit all gaps?", name, ed.r+1);
        else snprintf(st->scratch, sizeof(st->scratch), ed.confirm ?
                 (ed.editing ? (zh ? "放弃对 %s 的修改?" : "Discard changes to %s?")
                             : (zh ? "清空 %s?" : "Clear %s?")) :
                 (ed.data.cmd == GRID_STATS ? (zh ? "统计 %s...  ON:停止" : "Stats %s...  ON: Stop") :
                  ed.data.cmd == GRID_SAVE || ed.data.cmd == GRID_CLEAR
                      ? (zh ? "正在保存 %s..." : "Saving %s...")
                      : (zh ? "正在读取 %s..." : "Loading %s...")), name);
        int mx, my, mw, mh;
        calcPopupBox(20, 45, 216, 32, mx, my, mw, mh);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(mx + 3, my + (kCompact ? 16 : 10), mw - 6, kCompact ? 8 : 12, UI_COL_INK, -1, st->scratch);
        if (ed.confirm == GRID_PROMPT_OMIT) st->grid.omit_shown = true;
    }
}

// Even the widest x-axis label (120 px) leaves all four tags visible.
static void drawTraceLegend(UI_Display *disp, const CalcState *st, bool changed_only) {
    static_assert(kCompact || (PLOT_X1 - 120 - 4 - 3 >= 2 + CALC_PLOT_SLOTS*23), "curve legend");
    int lx = 2;
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        if (!calcPlotSlotEnabled(st, s)) continue;
        if (!changed_only) drawCurveSwatch(disp, lx + 1, PLOT_Y1 - 8, s, true);
        if (!changed_only || s == g_view->marker_slot || s == st->plot_trace_fn) {
            // Repaint exactly the same glyph mask in the new shade.
            const char tag[3] = {'f', char('1' + s), 0};
            disp->draw_text_raw(lx + 9, PLOT_Y1 - 9, 8,
                                s == st->plot_trace_fn ? UI_COL_INK : UI_COL_MUTED, -1, tag);
        }
        lx += 23;
    }
}

// Background of the marker's 37 opaque pixels only. The off-screen
// 3x2 indicator lies entirely within the central 5x5 square as well.
static void markerPixels(UI_Display *disp, CalcState *st, bool save) {
    int n = 0;
    for (int j=-5; j<=5; ++j) {
        const int half = j == 0 ? 5 : (j < -2 || j > 2) ? 0 : 2;
        for (int i=-half; i<=half; ++i) {
            const int x = g_view->marker_x+i, y = g_view->marker_y+j;
            if (save) g_view->marker_bg[n] = disp->pixelAt(x, y);
            else disp->draw_point(x, y, g_view->marker_bg[n]);
            ++n;
        }
    }
}

static void drawTraceMarker(UI_Display *disp, CalcState *st, double y, bool restore) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    if (restore && g_view->marker_x >= 0) markerPixels(disp, st, false);
    if (restore && g_view->marker_slot != st->plot_trace_fn && calcActivePlotCount(st) > 1) {
        // The old marker can cover the old tag and the new marker can
        // overlap the new one. Restore first, then update tags, then cache.
        // Separate small LCD regions instead of spanning the whole graph.
        disp->endFrame();
        disp->beginFrame();
        drawTraceLegend(disp, st, true);
        disp->endFrame();
        disp->beginFrame();
    }
    g_view->marker_slot = st->plot_trace_fn;
    g_view->marker_x = -1;
    int py;
    if (st->plot_trace_mode && calcPlotSlotEnabled(st, st->plot_trace_fn) &&
        calcPlotSamplesMatchView(st, st->plot_trace_fn) &&
        calcPlotMapY(st, y, st->plot_y_min, st->plot_y_max, &py)) {
        py += PLOT_Y0;
        const int cx = st->trace_px;
        const bool visible = py >= PLOT_Y0 && py <= PLOT_Y1;
        if (!visible) py = py < PLOT_Y0 ? PLOT_Y0 + 1 : PLOT_Y1 - 2;
        g_view->marker_x = cx;
        g_view->marker_y = py;
        markerPixels(disp, st, true);
        if (visible) {
            disp->draw_hline(cx - 5, cx - 3, py, UI_COL_INK);
            disp->draw_hline(cx + 3, cx + 5, py, UI_COL_INK);
            disp->draw_vline(cx, py - 5, py - 3, UI_COL_INK);
            disp->draw_vline(cx, py + 3, py + 5, UI_COL_INK);
            disp->draw_rect(cx - 2, py - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            disp->draw_point(cx, py, UI_COL_BLACK);
        } else {
            disp->draw_rect(cx - 1, py, 3, 2, -1, UI_COL_INK);
        }
    }
    disp->resetClip();
}

// Fast projection is only legal for a real one-sample-per-column view.
// Avoid assuming that property on windows near the double precision limit.
static inline bool plotHasUnitColumns(int n, double lo, double hi) {
    const double span = hi - lo;
    return n == PLOT_W && span > 0.0 && isfinite(span) &&
           span > 1e-10 * fmax(fabs(lo), fabs(hi));
}

static inline void drawColumnPair(UI_Display::RasterBatch &ink, int px,
                                  int prev, int cur, uint8_t col, int slot = 0) {
    if constexpr (kIsMono1) {
        if (slot == 2 && (px & 4)) return;
        if (slot == 3 && (px & 2)) return;
        ink.edge(px - 1, prev, px, cur, UI_COL_INK);
        if (slot == 0) {
            if (abs(cur - prev) <= 1) {
                const int oy = (prev == PLOT_Y1 || cur == PLOT_Y1) ? -1 : 1;
                ink.edge(px - 1, prev + oy, px, cur + oy, UI_COL_INK);
            } else {
                const int ox = px == PLOT_X1 ? -1 : 1;
                ink.edge(px - 1 + ox, prev, px + ox, cur, UI_COL_INK);
            }
        }
    } else {
        (void)slot;
        ink.edge(px - 1, prev, px, cur, col);
        if (abs(cur - prev) <= 1) {
            const int oy = (prev == PLOT_Y1 || cur == PLOT_Y1) ? -1 : 1;
            ink.edge(px - 1, prev + oy, px, cur + oy, col);
        } else {
            const int ox = px == PLOT_X1 ? -1 : 1;
            ink.edge(px - 1 + ox, prev, px + ox, cur, col);
        }
    }
}

static CALC_DRAW_FAST void
drawPlotCanvas(UI_Display *disp, CalcState *st, bool accelerate=true) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_scale = (double)(PLOT_W - 1) / x_span;
        double y_scale = (double)(PLOT_H - 1) / y_span;
        double x_step = calcNiceGridStep(x_span, 6);
        double y_step = st->plot_y_fitted ? calcNiceGridStep(y_span, 5) : x_step;
        double tick_step_x = (!st->plot_y_fitted) ? (0.5 * x_step) : x_step;
        double tick_step_y = (!st->plot_y_fitted) ? (0.5 * y_step) : y_step;

        /* Dotted gridlines (Gray4bpp only) */
        if constexpr (!kIsMono1) {
            double gx0 = ceil(x_min / x_step) * x_step;
            for (int n = 0; n < 24; n++) {
                double gx = gx0 + (double)n * x_step;
                if (gx > x_max + 1e-9 * x_step) break;
                int px = calcFastPlotRound((gx - x_min) * x_scale);
                if (px >= PLOT_X0 && px <= PLOT_X1) {
                    for (int py = PLOT_Y0 + 1; py <= PLOT_Y1 - 1; py += 3) {
                        disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_SURFACE);
                    }
                }
            }

            double gy0 = ceil(y_min / y_step) * y_step;
            for (int n = 0; n < 24; n++) {
                double gy = gy0 + (double)n * y_step;
                if (gy > y_max + 1e-9 * y_step) break;
                int py = PLOT_Y0 + calcFastPlotRound((y_max - gy) * y_scale);
                if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                    for (int px = PLOT_X0 + 1; px <= PLOT_X1 - 1; px += 3) {
                        disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_SURFACE);
                    }
                }
            }
        }

        /* Axes at x=0 and y=0 with unit ticks (dotted on Mono1bpp) */
        int ax_x = -1;
        if (x_min <= 0.0 && x_max >= 0.0) {
            ax_x = calcFastPlotRound((0.0 - x_min) * x_scale);
            if (ax_x >= PLOT_X0 && ax_x <= PLOT_X1) {
                if constexpr (kIsMono1) {
                    for (int py = PLOT_Y0; py <= PLOT_Y1; py += 2) {
                        disp->draw_point((uint32_t)ax_x, (uint32_t)py, UI_COL_INK);
                    }
                } else {
                    disp->draw_vline(ax_x, PLOT_Y0, PLOT_Y1, UI_COL_PILL_BG);
                }
                double ty0 = ceil(y_min / tick_step_y) * tick_step_y;
                for (int n = 0; n < 32; n++) {
                    double gy = ty0 + (double)n * tick_step_y;
                    if (gy > y_max + 1e-9 * tick_step_y) break;
                    int py = PLOT_Y0 + calcFastPlotRound((y_max - gy) * y_scale);
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_BORDER);
                    }
                }
            }
        }

        int ax_y = -1;
        if (y_min <= 0.0 && y_max >= 0.0) {
            ax_y = PLOT_Y0 + calcFastPlotRound((y_max - 0.0) * y_scale);
            if (ax_y >= PLOT_Y0 && ax_y <= PLOT_Y1) {
                if constexpr (kIsMono1) {
                    for (int px = PLOT_X0; px <= PLOT_X1; px += 2) {
                        disp->draw_point((uint32_t)px, (uint32_t)ax_y, UI_COL_INK);
                    }
                } else {
                    disp->draw_hline(PLOT_X0, PLOT_X1, ax_y, UI_COL_PILL_BG);
                }
                double tx0 = ceil(x_min / tick_step_x) * tick_step_x;
                for (int n = 0; n < 32; n++) {
                    double gx = tx0 + (double)n * tick_step_x;
                    if (gx > x_max + 1e-9 * tick_step_x) break;
                    int px = calcFastPlotRound((gx - x_min) * x_scale);
                    if (px >= PLOT_X0 && px <= PLOT_X1) {
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_BORDER);
                    }
                }
            }
        }

        using Projection = calc_projection::Projector<PLOT_H>;
        const Projection project(y_max,y_scale);
        /* Function curves: solid 2px grayscale shades f4 (lightest) down to f1 (black) */
        for (int pass = CALC_PLOT_SLOTS - 1; pass >= 0; pass--) {
            if (!calcPlotSamplesMatchView(st, pass)) {
                continue;
            }
            const CalcPlotData &pdata = st->plot_data[pass];
            uint8_t col = kPlotCurveCol[pass];
            bool thick = true;

            if (pdata.is_implicit) {
                if (pdata.implicit_bits == NULL) continue;
                const int iw = pdata.impl_w;
                const int ih = pdata.impl_h;
                const int stride = static_cast<int>(pdata.implStrideBytes());
                for (int py = 0; py < ih; py++) {
                    const uint8_t *row = pdata.implicit_bits + py * stride;
                    for (int w = 0; w < (stride / 4); w++) {
                        uint32_t mask;
                        memcpy(&mask, row + w * sizeof(mask), sizeof(mask));
                        if (mask == 0U) continue;
                        int base_x = w * 32;
                        while (mask != 0U) {
                            int b = __builtin_ctz(mask);
                            mask &= (mask - 1U);
                            int px = base_x + b;
                            if (px >= iw) continue;
                            int scr_x = PLOT_X0 + px;
                            int scr_y = PLOT_Y0 + py;
                            disp->draw_point((uint32_t)scr_x, (uint32_t)scr_y, col);
                            if (thick && (!kIsMono1 || pass == 0)) {
                                if (calcPlotImplTestBit(pdata.implicit_bits, px + 1, py, iw, ih) ||
                                    calcPlotImplTestBit(pdata.implicit_bits, px - 1, py, iw, ih)) {
                                    int ny = (py + 1 < ih) ? (scr_y + 1) : (scr_y - 1);
                                    disp->draw_point((uint32_t)scr_x, (uint32_t)ny, col);
                                } else {
                                    int nx = (px + 1 < iw) ? (scr_x + 1) : (scr_x - 1);
                                    disp->draw_point((uint32_t)nx, (uint32_t)scr_y, col);
                                }
                            }
                        }
                    }
                }
                continue;
            }

            if (pdata.count <= 0) {
                continue;
            }
            int cnt = pdata.count;
            if (cnt > PLOT_W) cnt = PLOT_W;
            bool rpn_ok = calcPlotRpnReady(st, pass);
            double dx_col = (cnt > 1) ? ((pdata.x_max - pdata.x_min) / (double)(cnt - 1)) : 0.0;

            UI_Display::RasterBatch ink(*disp);
            const bool unit = isfinite(y_scale) && plotHasUnitColumns(cnt, x_min, x_max);
            const bool fast = accelerate && unit && project.factor;
            bool has_prev = false;
            int prev_side = 2, prev_py = 0;
            for (int px = 0; px < cnt; px++) {
                // Both samples must be unambiguously on the same side or
                // in view. Never cross a hole, clip or final column here.
                if (fast && prev_side!=2 && px<PLOT_W-1) {
                    const uint32_t a = calc_projection::bits(pdata.samples.y[px-1]);
                    const uint32_t b = calc_projection::bits(pdata.samples.y[px]);
                    if (a==b) {
                        if (!prev_side) drawColumnPair(ink,px,prev_py,prev_py,col,pass);
                        continue;
                    }
                    const int row = project.row(b);
                    if (!prev_side && (unsigned)row < PLOT_H) {
                        const int cur_py = PLOT_Y0+row;
                        // Endpoints add at most one pixel of uncertainty.
                        // Strict inequality keeps the 30%-jump policy.
                        if ((abs(cur_py-prev_py)+1)*10 < 3*(PLOT_H-1) &&
                            calc_projection::reversible(a,b)) {
                            drawColumnPair(ink,px,prev_py,cur_py,col,pass);
                            prev_py=cur_py;
                            continue;
                        }
                    } else if ((prev_side==1 && row==Projection::above) ||
                               (prev_side==-1 && row==Projection::below)) continue;
                }
                const double prev_y = has_prev ? double(pdata.samples.y[px-1]) : 0.;
                double cur_y = (double)pdata.samples.y[px];
                bool cur_ok = isfinite(cur_y);
                int side = 2, py = 0;
                bool done = false;
                // On a dense graph most adjacent columns are both in view.
                // Only project the new ordinate; keep Liang-Barsky for the
                // final rounded x, clipped spans, jumps and domain boundaries.
                if (unit && cur_ok && px < PLOT_W - 1) {
                    side = cur_y < y_min ? -1 : cur_y > y_max ? 1 : 0;
                    if (!side) {
                        py = PLOT_Y0 + int((y_max - cur_y) * y_scale + 0.5);
                        if (!prev_side) {
                            const double dy = cur_y - prev_y;
                            // Match the original t=1 reconstruction even for
                            // cancellation between widely separated exponents.
                            if (fabs(dy) <= 0.30 * y_span && prev_y + dy == cur_y) {
                                drawColumnPair(ink, px, prev_py, py, col, pass);
                                done = true;
                            }
                        }
                    } else if (side == prev_side) done = true;
                }
                if (cur_ok && !done) {
                    const double cur_x = pdata.x_min + dx_col * (double)px;
                    if (has_prev) {
                        const double prev_x = pdata.x_min + dx_col * (double)(px - 1);
                        if (!((prev_y < y_min && cur_y < y_min) ||
                              (prev_y > y_max && cur_y > y_max))) {
                            double ady = fabs(cur_y - prev_y);
                            if (ady <= 0.30 * y_span) {
                                drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                       x_min, x_max, y_min, y_max,
                                                       x_scale, y_scale, col, thick);
                            } else if (rpn_ok) {
                                double x_mid = 0.5 * (prev_x + cur_x);
                                double y_mid = 0.0;
                                double lo = (prev_y < cur_y) ? prev_y : cur_y;
                                double hi = (prev_y > cur_y) ? prev_y : cur_y;
                                bool mid_ok = st->engine.evalPlotPointFast(x_mid, st->deg_mode, &y_mid, pass) &&
                                              fabs(y_mid) < 1e30;
                                if (mid_ok && y_mid > lo && y_mid < hi) {
                                    /* Smooth monotonic steep curve (e.g. ln(x), exp(x), 1/x^2): connect via midpoint */
                                    drawClippedMathSegment(disp, prev_x, prev_y, x_mid, y_mid,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                    drawClippedMathSegment(disp, x_mid, y_mid, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                } else {
                                    /* Pole or jump discontinuity: never bridge across pole; extend visible branches */
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   prev_x, prev_y, cur_x, cur_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   cur_x, cur_y, prev_x, prev_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                }
                            } else {
                                bool opp_sides = ((prev_y > y_max && cur_y < y_min) ||
                                                  (prev_y < y_min && cur_y > y_max));
                                if (!opp_sides && ady < 3.0 * y_span) {
                                    drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            }
                        }
                    } else {
                        drawClippedMathSegment(disp, cur_x, cur_y, cur_x, cur_y,
                                               x_min, x_max, y_min, y_max,
                                               x_scale, y_scale, col, thick);
                    }
                }

                has_prev = cur_ok;
                prev_side = side;
                prev_py = py;
            }

            /* Domain boundary / domain-asymptote refined endpoints */
            int ecnt = pdata.edge_count;
            if (ecnt > CALC_PLOT_MAX_EDGES) ecnt = CALC_PLOT_MAX_EDGES;
            for (int e = 0; e < ecnt; e++) {
                drawClippedMathSegment(disp,
                                       pdata.samples.edges[e].x0, pdata.samples.edges[e].y0,
                                       pdata.samples.edges[e].x1, pdata.samples.edges[e].y1,
                                       x_min, x_max, y_min, y_max,
                                       x_scale, y_scale, col, thick);
            }
        }

    }

    /* Corner labels on white backing boxes */
    if constexpr (!kCompact) {
        char sy0[16], sy1[16];
        calcFormatCompactNum(y_min, sy0, sizeof(sy0));
        calcFormatCompactNum(y_max, sy1, sizeof(sy1));
        char ylbl[44];
        snprintf(ylbl, sizeof(ylbl), "y:[%s,%s]", sy0, sy1);
        int yw = disp->measure_text_px(ylbl, 8);
        if (yw > 120) yw = 120;
        disp->draw_rect(1, PLOT_Y0 + 1, yw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(3, PLOT_Y0 + 2, yw, 8, UI_COL_MUTED, -1, ylbl);

        char sx0[16], sx1[16];
        calcFormatCompactNum(x_min, sx0, sizeof(sx0));
        calcFormatCompactNum(x_max, sx1, sizeof(sx1));
        char xlbl[44];
        snprintf(xlbl, sizeof(xlbl), "x:[%s,%s]", sx0, sx1);
        int xw = disp->measure_text_px(xlbl, 8);
        if (xw > 120) xw = 120;
        int bx = PLOT_X1 - xw - 4;
        disp->draw_rect(bx, PLOT_Y1 - 10, xw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(bx + 2, PLOT_Y1 - 9, xw, 8, UI_COL_MUTED, -1, xlbl);

        /* Bottom-left grayscale swatch legend for active curves */
        int max_lx = bx - 3;
        int active_n = calcActivePlotCount(st);
        if (active_n > 0 && max_lx > 20) {
            if (active_n == 1) {
                int s = calcFirstActivePlotSlot(st);
                snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", s + 1, st->plot_expr[s]);
                int fw = disp->measure_text_px(st->scratch, 8);
                if (fw > max_lx - 12) fw = max_lx - 12;
                if (fw > 8) {
                    disp->draw_rect(1, PLOT_Y1 - 10, fw + 12, 10, -1, UI_COL_WHITE);
                    drawCurveSwatch(disp, 3, PLOT_Y1 - 8, s, true);
                    disp->draw_text_clipped(11, PLOT_Y1 - 9, fw, 8, UI_COL_MUTED, -1, st->scratch);
                }
            } else {
                disp->draw_rect(1, PLOT_Y1 - 10, active_n * 23 + 1, 10, -1, UI_COL_WHITE);
                drawTraceLegend(disp, st, false);
            }
        }
    }

    /* Error card if all enabled curves failed */
    {
        bool any_valid = false;
        bool any_pending = false;
        const char *first_err = NULL;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (!calcPlotSlotEnabled(st, s)) continue;
            if (calcPlotSlotPending(st, s)) any_pending = true;
            else if (st->plot_data[s].valid) any_valid = true;
            else if (first_err == NULL && st->plot_data[s].err_msg[0] != '\0') {
                first_err = st->plot_data[s].err_msg;
            }
        }
        if (!any_valid && !any_pending && first_err != NULL && st->popup == POPUP_NONE) {
            const int ew = kCompact ? (LCD_PIX_W - 8) : 212;
            const int eh = kCompact ? 26 : 42;
            const int ex = (LCD_PIX_W - ew) / 2;
            const int ey = PLOT_Y0 + (PLOT_H - eh) / 2;
            disp->draw_round_rect(ex, ey, ew, eh, UI_COL_INK, UI_COL_WHITE);
            disp->draw_text_centered(ex + 3, ey + (kCompact ? 4 : 7), ew - 6, kCompact ? 8 : 12, UI_COL_INK, -1, localizeUiMsg(first_err));
            char ehint[48];
            snprintf(ehint, sizeof(ehint), ui_tr("Press [%s] / [F5] to edit", "按 [%s] / [F5] 编辑"),
                     flint::pal::keymap::labels().symb);
            drawUiCentered(disp, ex + 3, ey + (kCompact ? 14 : 24), ey + (kCompact ? 14 : 23), ew - 6,
                           UI_COL_MUTED, -1, ehint);
        }
    }

    /* Transient toast on Plot (e.g. Root / Min / Max / Intersect / Slope result) */
    if (!st->plot_pending && st->popup == POPUP_NONE &&
        st->toast_until_ms != 0U && (int32_t)(flint::pal::os::ticks_ms() - st->toast_until_ms) < 0) {
        const char *tmsg = localizeUiMsg(st->toast_msg);
        const bool zt = UI_Display::hasNonAscii(tmsg);
        int tw = disp->measure_text_px(tmsg, zt ? 12 : 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 240) tw = 240;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, 18, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, zt ? 19 : 21, tw - 8, zt ? 12 : 8, UI_COL_WHITE, -1, tmsg);
    }

    /* Busy badge during Giac fallback sampling */
    if (st->plot_pending || (st->engine.isBusy() && st->popup != POPUP_INTEGRAL)) {
        static const char *const kPlotBusyEn[3] = {
            "Plotting.   [ON] Cancel",
            "Plotting..  [ON] Cancel",
            "Plotting... [ON] Cancel"
        };
        static const char *const kPlotBusyZh[3] = {
            "绘图中.   按 [ON] 取消",
            "绘图中..  按 [ON] 取消",
            "绘图中... 按 [ON] 取消"
        };
        const char *pb = (ui_is_zh() ? kPlotBusyZh : kPlotBusyEn)[st->busy_anim % 3U];
        const int bw = kCompact ? (LCD_PIX_W - 8) : 186;
        const int bx = (LCD_PIX_W - bw) / 2;
        const int by = PLOT_Y0 + 4;
        if constexpr (!kCompact) disp->draw_round_rect(bx + 1, by + 1, bw, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(bx, by, bw, kCompact ? 12 : 16, UI_COL_INK, UI_COL_WHITE);
        drawUiCentered(disp, bx + 4, by + (kCompact ? 2 : 4), by + 2, bw - 8, UI_COL_INK, -1, pb);
    }

    disp->resetClip();
}

static void drawSysPixelSeg(UI_Display *disp, int x0, int y0, int x1, int y1, uint8_t col) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        disp->draw_point((uint32_t)x0, (uint32_t)y0, col);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void drawSysDashedHline(UI_Display *disp, int x0, int x1, int y, uint8_t col) {
    for (int x = x0; x <= x1; x += 4) {
        disp->draw_point((uint32_t)x, (uint32_t)y, col);
        if (x + 1 <= x1) disp->draw_point((uint32_t)(x + 1), (uint32_t)y, col);
    }
}

static void drawSysPlotCanvas(UI_Display *disp, CalcState *st) {
    if (st == NULL || st->sys_plot == NULL) return;
    const SysPlotSession *sp = st->sys_plot;

    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    if (sp->kind == SYSPLOT_BODE) {
        const SysBodeData &bd = sp->bode;
        const int x0 = 2, x1 = LCD_PIX_W - 3;
        const int pw = x1 - x0;
        const int m_y0 = PLOT_Y0 + 1;
        const int m_y1 = PLOT_Y0 + (PLOT_H / 2) - 2; /* Magnitude pane */
        const int p_y0 = m_y1 + 4;
        const int p_y1 = PLOT_Y1 - 1;                /* Phase pane */
        const int div_y = m_y1 + 2;
        const double lspan = bd.log_w_max - bd.log_w_min;

        /* Logarithmic vertical decade grid lines across both panes */
        int dec_lo = (int)ceil(bd.log_w_min);
        int dec_hi = (int)floor(bd.log_w_max);
        for (int d = dec_lo; d <= dec_hi; d++) {
            double frac = ((double)d - bd.log_w_min) / lspan;
            int gx = x0 + calcFastPlotRound(frac * (double)pw);
            if (gx >= x0 && gx <= x1) {
                if constexpr (kIsMono1) {
                    for (int y = m_y0; y <= m_y1; y += 3) disp->draw_point((uint32_t)gx, (uint32_t)y, UI_COL_INK);
                    for (int y = p_y0; y <= p_y1; y += 3) disp->draw_point((uint32_t)gx, (uint32_t)y, UI_COL_INK);
                } else {
                    disp->draw_vline(gx, m_y0, m_y1, UI_COL_PILL_BG);
                    disp->draw_vline(gx, p_y0, p_y1, UI_COL_PILL_BG);
                }
                char dlbl[10];
                snprintf(dlbl, sizeof(dlbl), "1e%d", d);
                int tw = disp->measure_text_px(dlbl, 8);
                int lx = gx - tw / 2;
                if (lx < x0) lx = x0;
                if (lx + tw > x1) lx = x1 - tw;
                disp->draw_text_raw(lx, p_y1 - 8, 8, UI_COL_MUTED, -1, dlbl);
            }
        }

        /* Pane divider */
        disp->draw_hline(0, LCD_PIX_W - 1, div_y, UI_COL_BORDER);

        /* Magnitude 0 dB reference line */
        double mspan = (double)(bd.mag_max_db - bd.mag_min_db);
        if (mspan < 1.0) mspan = 1.0;
        if (0.0 >= bd.mag_min_db && 0.0 <= bd.mag_max_db) {
            int y0db = m_y0 + calcFastPlotRound(((double)bd.mag_max_db / mspan) * (double)(m_y1 - m_y0));
            drawSysDashedHline(disp, x0, x1, y0db, UI_COL_MUTED);
        }

        /* Phase -180 deg reference line */
        double pspan = (double)(bd.ph_max_deg - bd.ph_min_deg);
        if (pspan < 1.0) pspan = 1.0;
        if (-180.0 >= bd.ph_min_deg && -180.0 <= bd.ph_max_deg) {
            int y180 = p_y0 + calcFastPlotRound((((double)bd.ph_max_deg + 180.0) / pspan) * (double)(p_y1 - p_y0));
            drawSysDashedHline(disp, x0, x1, y180, UI_COL_MUTED);
        }

        /* Plot Magnitude & Phase curves */
        int prev_x = -1, prev_my = -1, prev_py = -1;
        for (int i = 0; i < SYS_BODE_N; i++) {
            int px = x0 + calcFastPlotRound(((double)i / (double)(SYS_BODE_N - 1)) * (double)pw);
            int my = m_y0 + calcFastPlotRound((((double)bd.mag_max_db - (double)bd.mag_db[i]) / mspan) * (double)(m_y1 - m_y0));
            int py = p_y0 + calcFastPlotRound((((double)bd.ph_max_deg - (double)bd.phase_deg[i]) / pspan) * (double)(p_y1 - p_y0));
            if (my < m_y0) my = m_y0;
            if (my > m_y1) my = m_y1;
            if (py < p_y0) py = p_y0;
            if (py > p_y1) py = p_y1;
            if (prev_x >= 0) {
                drawSysPixelSeg(disp, prev_x, prev_my, px, my, UI_COL_INK);
                drawSysPixelSeg(disp, prev_x, prev_py, px, py, UI_COL_INK);
            }
            prev_x = px;
            prev_my = my;
            prev_py = py;
        }

        /* Synchronized trace vertical line & curve markers */
        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_BODE_N) ti = SYS_BODE_N - 1;
        int tx = x0 + calcFastPlotRound(((double)ti / (double)(SYS_BODE_N - 1)) * (double)pw);
        int tmy = m_y0 + calcFastPlotRound((((double)bd.mag_max_db - (double)bd.mag_db[ti]) / mspan) * (double)(m_y1 - m_y0));
        int tpy = p_y0 + calcFastPlotRound((((double)bd.ph_max_deg - (double)bd.phase_deg[ti]) / pspan) * (double)(p_y1 - p_y0));
        if (tmy < m_y0) tmy = m_y0;
        if (tmy > m_y1) tmy = m_y1;
        if (tpy < p_y0) tpy = p_y0;
        if (tpy > p_y1) tpy = p_y1;
        for (int y = m_y0; y <= m_y1; y += 2) disp->draw_point((uint32_t)tx, (uint32_t)y, UI_COL_MUTED);
        for (int y = p_y0; y <= p_y1; y += 2) disp->draw_point((uint32_t)tx, (uint32_t)y, UI_COL_MUTED);
        disp->draw_rect(tx - 2, tmy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(tx - 2, tpy - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);

        /* Corner labels + PM/GM margin pill */
        snprintf(st->scratch, sizeof(st->scratch), "dB[%+.0f..%+.0f]", (double)bd.mag_min_db, (double)bd.mag_max_db);
        disp->draw_text_raw(x0 + 1, m_y0, 8, UI_COL_MUTED, -1, st->scratch);
        disp->draw_text_raw(x0 + 1, p_y0, 8, UI_COL_MUTED, -1, "Ph(deg)");
        if (bd.has_pm || bd.has_gm) {
            if (bd.has_pm && bd.has_gm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM%.0f GM%.1f", bd.pm_deg, bd.gm_db);
            } else if (bd.has_pm) {
                snprintf(st->scratch, sizeof(st->scratch), "PM %.1fdeg", bd.pm_deg);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "GM %.1fdB", bd.gm_db);
            }
            int mw = disp->measure_text_px(st->scratch, 8) + 4;
            disp->draw_round_rect(x1 - mw, m_y0, mw, 10, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_raw(x1 - mw + 2, m_y0 + 1, 8, UI_COL_INK, -1, st->scratch);
        }
        disp->resetClip();
        return;
    }

    /* Common 1:1 complex plane mapping for Root Locus & Nyquist */
    double xmin = sp->plane_xmin, xmax = sp->plane_xmax;
    double ymin = sp->plane_ymin, ymax = sp->plane_ymax;
    if (!(xmax > xmin) || !(ymax > ymin)) {
        xmin = -5.0; xmax = 5.0; ymin = -2.0; ymax = 2.0;
    }
    double x_scale = (double)(PLOT_W - 1) / (xmax - xmin);
    double y_scale = (double)(PLOT_H - 1) / (ymax - ymin);
    auto mapX = [&](double v) -> int { return PLOT_X0 + calcFastPlotRound((v - xmin) * x_scale); };
    auto mapY = [&](double v) -> int { return PLOT_Y0 + calcFastPlotRound((ymax - v) * y_scale); };

    if (0.0 >= ymin && 0.0 <= ymax) {
        int ay = mapY(0.0);
        disp->draw_hline(PLOT_X0, PLOT_X1, ay, UI_COL_BORDER);
    }
    if (0.0 >= xmin && 0.0 <= xmax) {
        int ax = mapX(0.0);
        disp->draw_vline(ax, PLOT_Y0, PLOT_Y1, UI_COL_BORDER);
    }

    if (sp->kind == SYSPLOT_RLOCUS) {
        const SysRlocusData &rl = sp->rlocus;
        static constexpr uint8_t kBranchCol[4] = {
            kIsMono1 ? UI_COL_INK : 0,
            kIsMono1 ? UI_COL_INK : 68,
            kIsMono1 ? UI_COL_INK : 102,
            kIsMono1 ? UI_COL_INK : 136,
        };

        for (int b = 0; b < rl.n_branches; b++) {
            uint8_t col = kBranchCol[b & 3];
            for (int s = 1; s < SYS_RL_STEPS; s++) {
                double x0 = (double)rl.re[s - 1][b], y0 = (double)rl.im[s - 1][b];
                double x1 = (double)rl.re[s][b],     y1 = (double)rl.im[s][b];
                if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) continue;
                drawClippedMathSegment(disp, x0, y0, x1, y1, xmin, xmax, ymin, ymax,
                                       x_scale, y_scale, col, (b == sp->rl_branch));
            }
        }

        for (int i = 0; i < rl.n_poles; i++) {
            int px = mapX(rl.poles[i].re), py = mapY(rl.poles[i].im);
            if (px >= PLOT_X0 - 3 && px <= PLOT_X1 + 3 && py >= PLOT_Y0 - 3 && py <= PLOT_Y1 + 3) {
                for (int d = -2; d <= 2; d++) {
                    disp->draw_point((uint32_t)(px + d), (uint32_t)(py + d), UI_COL_INK);
                    disp->draw_point((uint32_t)(px + d), (uint32_t)(py - d), UI_COL_INK);
                }
            }
        }

        for (int i = 0; i < rl.n_zeros; i++) {
            int px = mapX(rl.zeros[i].re), py = mapY(rl.zeros[i].im);
            if (px >= PLOT_X0 - 3 && px <= PLOT_X1 + 3 && py >= PLOT_Y0 - 3 && py <= PLOT_Y1 + 3) {
                disp->draw_round_rect(px - 2, py - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            }
        }

        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_RL_STEPS) ti = SYS_RL_STEPS - 1;
        for (int b = 0; b < rl.n_branches; b++) {
            int px = mapX((double)rl.re[ti][b]);
            int py = mapY((double)rl.im[ti][b]);
            if (px >= PLOT_X0 && px <= PLOT_X1 && py >= PLOT_Y0 && py <= PLOT_Y1) {
                if (b == sp->rl_branch) {
                    disp->draw_rect(px - 3, py - 3, 7, 7, UI_COL_INK, UI_COL_WHITE);
                    disp->draw_rect(px - 1, py - 1, 3, 3, -1, UI_COL_INK);
                } else {
                    disp->draw_rect(px - 1, py - 1, 3, 3, -1, UI_COL_INK);
                }
            }
        }

        drawUiRaw(disp, 3, PLOT_Y0 + 1, PLOT_Y0, UI_COL_MUTED, -1,
                  ui_tr("RLocus (x:P o:Z)", "根轨迹 (x:极 o:零)"));
        if (rl.has_kcrit) {
            snprintf(st->scratch, sizeof(st->scratch), "Kcr=%.3g", rl.k_crit);
            int kw = disp->measure_text_px(st->scratch, 8) + 4;
            disp->draw_round_rect(PLOT_X1 - kw - 1, PLOT_Y1 - 11, kw, 10, UI_COL_BORDER, UI_COL_SURFACE);
            disp->draw_text_raw(PLOT_X1 - kw + 1, PLOT_Y1 - 10, 8, UI_COL_INK, -1, st->scratch);
        }
    } else {
        const SysNyquistData &nq = sp->nyq;

        const int segs = 48;
        for (int k = 0; k < segs; k++) {
            if constexpr (kIsMono1) {
                if (k & 1) continue;
            }
            double a0 = (2.0 * 3.14159265358979323846 * (double)k) / (double)segs;
            double a1 = (2.0 * 3.14159265358979323846 * (double)(k + 1)) / (double)segs;
            drawClippedMathSegment(disp, cos(a0), sin(a0), cos(a1), sin(a1),
                                   xmin, xmax, ymin, ymax, x_scale, y_scale,
                                   kIsMono1 ? UI_COL_INK : UI_COL_PILL_BG, false);
        }

        for (int i = 1; i < SYS_NYQ_N; i++) {
            if ((i & 1) != 0) continue;
            if (!nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, (double)nq.re[i - 1], -(double)nq.im[i - 1],
                                   (double)nq.re[i], -(double)nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale,
                                   kIsMono1 ? UI_COL_INK : 136, false);
        }

        for (int i = 1; i < SYS_NYQ_N; i++) {
            if (!nq.finite[i - 1] || !nq.finite[i]) continue;
            drawClippedMathSegment(disp, (double)nq.re[i - 1], (double)nq.im[i - 1],
                                   (double)nq.re[i], (double)nq.im[i],
                                   xmin, xmax, ymin, ymax, x_scale, y_scale, UI_COL_INK, true);
        }

        int cx = mapX(-1.0), cy = mapY(0.0);
        if (cx >= PLOT_X0 && cx <= PLOT_X1 && cy >= PLOT_Y0 && cy <= PLOT_Y1) {
            disp->draw_hline(cx - 3, cx + 3, cy, UI_COL_INK);
            disp->draw_vline(cx, cy - 3, cy + 3, UI_COL_INK);
            disp->draw_text_raw(cx - 8, cy + 4, 8, UI_COL_INK, -1, "-1");
        }

        int ti = sp->trace_idx;
        if (ti < 0) ti = 0;
        if (ti >= SYS_NYQ_N) ti = SYS_NYQ_N - 1;
        if (nq.finite[ti]) {
            int tx = mapX((double)nq.re[ti]), ty = mapY((double)nq.im[ti]);
            if (tx >= PLOT_X0 && tx <= PLOT_X1 && ty >= PLOT_Y0 && ty <= PLOT_Y1) {
                disp->draw_rect(tx - 2, ty - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
            }
        }
        drawUiRaw(disp, 3, PLOT_Y0 + 1, PLOT_Y0, UI_COL_MUTED, -1,
                  ui_tr("Nyquist (+:(-1,0))", "奈氏图 (+:(-1,0))"));
    }

    disp->resetClip();
}

static void drawSymbView(UI_Display *disp, CalcState *st) {
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        int ry = UI_CONTENT_Y + (kCompact ? 1 : 3) + s * (kCompact ? 11 : 19);
        bool sel = (s == st->symb_sel);
        bool en = calcPlotSlotEnabled(st, s);
        if (sel) {
            disp->draw_round_rect(kCompact ? 1 : 3, ry, LCD_PIX_W - (kCompact ? 2 : 6), kCompact ? 10 : 17, UI_COL_INK, UI_COL_SURFACE);
            disp->draw_rect(kCompact ? 2 : 4, ry + 2, 2, kCompact ? 6 : 13, -1, UI_COL_INK);
        } else {
            disp->draw_hline(kCompact ? 2 : 6, LCD_PIX_W - (kCompact ? 3 : 7), ry + (kCompact ? 10 : 18), kLightDivCol);
        }

        /* Checkbox [x] / [ ] */
        disp->draw_rect(kCompact ? 5 : 9, ry + (kCompact ? 2 : 4), kCompact ? 7 : 9, kCompact ? 7 : 9, UI_COL_INK, en ? UI_COL_INK : UI_COL_WHITE);
        if (en && !kCompact) {
            disp->draw_char_ascii(11, ry + 5, 'x', 8, UI_COL_WHITE, -1);
        }

        /* 6x6 swatch */
        if constexpr (!kCompact) drawCurveSwatch(disp, 22, ry + 6, s, en);

        /* f1..f4 label */
        char flbl[6];
        snprintf(flbl, sizeof(flbl), "f%d:", s + 1);
        disp->draw_text_raw(kCompact ? 14 : 31, ry + (kCompact ? 1 : 3), kCompact ? 8 : 12, UI_COL_INK, -1, flbl);

        /* Status badge on right */
        const char *badge = "";
        if (st->plot_expr[s][0] != '\0') {
            if (calcPlotSlotPending(st, s)) badge = "...";
            else if (st->plot_data[s].err_msg[0] != '\0' && !st->plot_data[s].valid) badge = ui_tr("!Err", "!错");
            else if (st->plot_data[s].is_implicit || strchr(st->plot_expr[s], '=') != NULL) badge = "eq";
        }
        const bool zb = UI_Display::hasNonAscii(badge);
        int bw = badge[0] ? (disp->measure_text_px(badge, zb ? 12 : 8) + 4) : 0;
        if (bw > 0) {
            disp->draw_text_raw(LCD_PIX_W - 6 - bw, ry + (zb ? 3 : 5), zb ? 12 : 8, UI_COL_MUTED, -1, badge);
        }

        int expr_x = kCompact ? 34 : 50;
        int expr_w = LCD_PIX_W - expr_x - (kCompact ? 4 : 8) - bw;
        if (st->plot_expr[s][0] != '\0') {
            disp->draw_text_clipped(expr_x, ry + (kCompact ? 1 : 3), expr_w, kCompact ? 8 : 12,
                                    en ? UI_COL_INK : UI_COL_MUTED, -1, st->plot_expr[s]);
        } else {
            drawUiClipped(disp, expr_x, ry + (kCompact ? 1 : 5), ry + (kCompact ? 1 : 3), expr_w, UI_COL_BORDER, -1, ui_tr("(empty)", "(空)"));
        }
    }

    /* Bottom hint bar inside Symb content area (y=94..107) */
    if constexpr (!kCompact) {
        disp->draw_hline(4, LCD_PIX_W - 5, UI_CONTENT_Y + 80, UI_COL_BORDER);
        drawUiCentered(disp, 4, UI_CONTENT_Y + 83, UI_CONTENT_Y + 82, LCD_PIX_W - 8, UI_COL_MUTED, -1,
                       ui_tr("ENTER:Edit  F2:Chk  F4:Win  F5/PLOT:Draw",
                             "ENTER:编辑  F2:启用  F4:窗口  F5:绘图"));
    }

    /* Inline edit box overlay when editing selected slot */
    if (st->plot_editing_fx) {
        int mx, my, mw, mh;
        calcPopupBox(8, 32, 240, 54, mx, my, mw, mh);

        if constexpr (!kCompact) disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, kCompact ? 10 : 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch),
                 ui_tr("Edit f%d(x) or F(x,y)=0", "编辑 f%d(x) 或隐式方程 F(x,y)=0"),
                 st->plot_edit_slot + 1);
        drawUiRaw(disp, mx + (kCompact ? 4 : 6), kCompact ? (my + 2) : (my + 4), my + 1, UI_COL_WHITE, -1, st->scratch);

        const int ed_y = my + (kCompact ? 12 : 18);
        const int ed_h = kCompact ? 13 : 16;
        const int vis_chars = kCompact ? ((mw - 16) / 6) : 36;
        drawEditorBox(disp, &st->plot_edit, g_view->ink,
                      mx + (kCompact ? 4 : 6), ed_y, mw - (kCompact ? 8 : 12), ed_h,
                      mx + (kCompact ? 7 : 10), ed_y + 2, vis_chars,
                      true, st->cursor_visible);

        disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
        drawUiCentered(disp, mx + 4, kCompact ? (my + mh - 10) : (my + 39),
                       kCompact ? (my + mh - 11) : (my + 38), mw - 8, UI_COL_MUTED, -1,
                       kCompact ? ui_tr("OK:Save F3:y F4:=", "确定:存 F3:y F4:=")
                                : ui_tr("[ENTER] Save   [F3] y   [F4] =", "[ENTER] 保存   [F3] y   [F4] ="));
    }

    disp->resetClip();
}

// A narrow table still has room for more than three or four digits.
// Never clip an exponent: reduce precision, not the right-hand end.
static void tableNumber(double v, char *buf, size_t cap, int digits = 9) {
    if (!isfinite(v)) { calcCopyStrSafe(buf, cap, "undef"); return; }
    if (v == 0.0 && digits != 17) { calcCopyStrSafe(buf, cap, "0"); return; }
    char value[32];
    calc_decimal::format(value, v, digits);
    if (strlen(value) >= cap) calc_decimal::format(value, v, 5);
    calcCopyStrSafe(buf, cap, value);
}

static void formatTableValue(const CalcState *st, int slot, double x, char *buf, size_t cap,
                             int digits = 9) {
    if (calcPlotSlotPending(st, slot)) {
        calcCopyStrSafe(buf, cap, "...");
        return;
    }
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot)) {
        calcCopyStrSafe(buf, cap, "eq");
        return;
    }
    double y;
    if (calcPlotEvalAtX(st, slot, x, &y)) {
        if (!calcPlotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x)) {
            *buf++ = '~';
            --cap;
        }
        tableNumber(y, buf, cap, digits);
    } else if (!calcPlotRpnReady(st, slot) &&
               (!st->plot_data[slot].valid || x < st->plot_data[slot].x_min ||
                x > st->plot_data[slot].x_max)) {
        calcCopyStrSafe(buf, cap, "--");
    } else {
        calcCopyStrSafe(buf, cap, "undef");
    }
}

// One row at full binary64 display precision. Keep the interpolation
// marker: extra display digits never improve the underlying plot samples.
static void drawTableDetail(UI_Display *disp, CalcState *st, bool moved) {
    const double x = calcTableX(st);
    static const char *const names[] = {"x", "dx", "f1", "f2", "f3", "f4"};
    static_assert(CALC_PLOT_SLOTS == 4, "row labels");
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    if (!moved) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        if constexpr (!kCompact) {
            disp->draw_hline(4, LCD_PIX_W-5, UI_CONTENT_Y+81, UI_COL_BORDER);
            drawUiCentered(disp, 0, UI_CONTENT_Y+85, UI_CONTENT_Y+84, LCD_PIX_W, UI_COL_MUTED, -1,
                           ui_tr("~ interp.  eq implicit  -- out of view",
                                 "~ 插值   eq 隐函数   -- 视口外"));
        }
    }
    const int row_h = kCompact ? 8 : 13;
    const int val_x = kCompact ? 22 : 38;
    for (int i=0; i<CALC_PLOT_SLOTS+2; ++i) {
        const int slot = i-2, y = UI_CONTENT_Y + (kCompact ? 0 : 1) + i * row_h;
        const bool on = slot < 0 || calcPlotSlotEnabled(st, slot);
        const bool selected = slot == st->table_fn && slot >= 0;
        if (moved && (i == 1 || !on)) continue;
        const int bg = selected ? UI_COL_INK : (i & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE;
        const int fg = selected ? UI_COL_WHITE : on ? UI_COL_INK : UI_COL_MUTED;
        int left = moved ? (kCompact ? 20 : 36) : 0;
        disp->draw_rect(left, y, LCD_PIX_W-left, row_h, -1, bg);
        if (!moved) disp->draw_text_raw(kCompact ? 2 : 6, y + (kCompact ? 0 : 2), 8, fg, -1, names[i]);
        char value[32];
        if (slot < 0) tableNumber(i ? calcTableStep(st) : x, value, sizeof(value), 17);
        else if (on) formatTableValue(st, slot, x, value, sizeof(value), 17);
        else calcCopyStrSafe(value, sizeof(value), "-");
        disp->draw_text_clipped(val_x, y + (kCompact ? 0 : 2), LCD_PIX_W - val_x - 2, 8, fg, -1, value);
    }
    disp->resetClip();
}

static void drawTableView(UI_Display *disp, CalcState *st, int delta = 0) {
    if (st->table_detail) {
        drawTableDetail(disp, st, delta != 0);
        return;
    }
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    const int y0 = UI_CONTENT_Y + (kCompact ? 10 : 15), h = kCompact ? 11 : 13;
    if (delta && !disp->moveScanlines(y0 + (delta > 0 ? h : 0),
                                     y0 + (delta < 0 ? h : 0), (TABLE_VIS_ROWS - 1) * h))
        delta = 0;
    int active_slots[CALC_PLOT_SLOTS];
    int active_n = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (calcPlotSlotEnabled(st, s)) active_slots[active_n++] = s;
    }
    if (active_n == 0) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        disp->resetClip();
        return;
    }
    int max_off = (active_n > 2) ? (active_n - 2) : 0;
    if (st->table_col_offset < 0) st->table_col_offset = 0;
    if (st->table_col_offset > max_off) st->table_col_offset = max_off;

    int slotA = active_slots[st->table_col_offset];
    bool has_B = (st->table_col_offset + 1 < active_n);
    int slotB = has_B ? active_slots[st->table_col_offset + 1] : -1;

    int col_x = kCompact ? 2 : 4;
    int col_f1 = kCompact ? (has_B ? 42 : 56) : (has_B ? 84 : 112);
    int col_f2 = kCompact ? 86 : 170;

    if (!delta) {
        // Header + visible rows cover the rest of the content.
        disp->draw_hline(0, LCD_PIX_W - 1, y0 - 1, UI_COL_WHITE);
        disp->draw_rect(0, y0 + TABLE_VIS_ROWS * h, LCD_PIX_W,
                        UI_CONTENT_Y + UI_CONTENT_H - y0 - TABLE_VIS_ROWS * h,
                        -1, UI_COL_WHITE);
        /* Column header row (y=14..26) */
        disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 12, -1, UI_COL_SURFACE);
        disp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + 13, UI_COL_BORDER);
        drawUiRaw(disp, col_x + 4, UI_CONTENT_Y + 3, UI_CONTENT_Y + 1, UI_COL_INK, -1,
                  st->table_digits ? "x" : ui_tr("x-Base", "x-基"));
        if (!st->table_digits)
            disp->draw_text_raw(col_x + 46, UI_CONTENT_Y + 3, 8, UI_COL_MUTED, -1, "[NUM]");

        char hdrA[12];
        snprintf(hdrA, sizeof(hdrA), "f%d(x)", slotA + 1);
        drawCurveSwatch(disp, col_f1 + 4, UI_CONTENT_Y + 4, slotA, true);
        disp->draw_text_clipped(col_f1 + 13, UI_CONTENT_Y + 3, has_B ? 70 : 126, 8, UI_COL_INK, -1, hdrA);
        if (has_B) {
            char hdrB[12];
            snprintf(hdrB, sizeof(hdrB), "f%d(x)", slotB + 1);
            drawCurveSwatch(disp, col_f2 + 4, UI_CONTENT_Y + 4, slotB, true);
            disp->draw_text_clipped(col_f2 + 13, UI_CONTENT_Y + 3, 70, 8, UI_COL_INK, -1, hdrB);
        }

        /* Vertical dividers */
        disp->draw_vline(col_f1, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        if (has_B) {
            disp->draw_vline(col_f2, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        }
    }

    // Row colour follows the anchored index, so moving a painted row
    // is pixel-identical to a full redraw, including negative offsets.
    const double step = calcTableStep(st);
    const double base = st->table_digits ? 0.0 : calcTableBase(st);
    int first = delta > 0 ? (TABLE_VIS_ROWS - 1) : 0, end = delta < 0 ? 1 : TABLE_VIS_ROWS;
    for (int r = first; r < end; ++r) {
        const int ry = y0 + r*h;
        const int index = st->table_row + r;
        disp->draw_rect(0, ry, LCD_PIX_W, h, -1, (index & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE);
        disp->draw_vline(col_f1, ry, ry + h-1, UI_COL_BORDER);
        if (has_B) disp->draw_vline(col_f2, ry, ry + h-1, UI_COL_BORDER);

        const double xv = calcTableCoordinate(st->table_x0, step, index);
        char bx[13], b1[14], b2[14];
        if (st->table_digits) tableNumber(xv, bx, sizeof(bx), st->table_digits);
        else tableNumber(xv - base, bx, sizeof(bx));
        formatTableValue(st, slotA, xv, b1, sizeof(b1));
        disp->draw_text_clipped(col_x + 2, ry + 2, col_f1 - col_x - 4, 8, UI_COL_TEXT, -1, bx);
        disp->draw_text_clipped(col_f1 + 4, ry + 2, (has_B ? col_f2 : LCD_PIX_W) - col_f1 - 6, 8, UI_COL_INK, -1, b1);
        if (has_B) {
            formatTableValue(st, slotB, xv, b2, sizeof(b2));
            disp->draw_text_clipped(col_f2 + 4, ry + 2, LCD_PIX_W - col_f2 - 6, 8, UI_COL_TEXT, -1, b2);
        }
    }

    // The fixed pointer marks the row ENTER will send back to Trace.
    if (delta < 0)
        disp->draw_rect(0, y0+h, 4, h, -1, ((st->table_row+1)&1) ? UI_COL_ALT_ROW : UI_COL_WHITE);
    disp->draw_rect(0, y0+2, 4, h-4, -1, UI_COL_INK);
    disp->resetClip();
}

static bool plotForm(CalcPopup popup) {
    return popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
           popup == POPUP_JUMP_X || popup == POPUP_PLOT_CALC || popup == POPUP_INTEGRAL;
}

static void openPlotAnalysisPopup(CalcState *st) {
    // The menu hides the Trace marker, not the underlying graph. A queued
    // pan, toast, invalid plot or unsettled worker still needs a full redraw.
    const bool clean = calcCanOverlayPlot(st);
    st->popup=POPUP_PLOT_CALC;
    st->popup_sel=0;
    st->dirty_mask=clean ? CALC_DIRTY_TOP|CALC_DIRTY_POPUP|CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

static void invalidateModalBody(CalcState *st) {
    // Do not promote a stale, occluded graph if an earlier key in this FIFO
    // batch opened a new dialog, moved the view or showed a validation error.
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_POPUP)))
        st->dirty_mask = CALC_DIRTY_FULL;
    else st->dirty_mask |= CALC_DIRTY_POPUP;
}

static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL || st->dirty_mask == 0U) return;
    if (st->popup == POPUP_LIST && st->grid.stats == STAT_GRAPH &&
        !g_view->stats_trace.valid && (st->dirty_mask & CALC_DIRTY_POPUP)) {
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    uint8_t mask = st->dirty_mask;
    st->dirty_mask = 0U;
    if (st->mode == MODE_TABLE && (mask & (CALC_DIRTY_TABLE | CALC_DIRTY_HIST))) {
        const uint8_t digits = calcTableDigits(st, mask == CALC_DIRTY_TABLE ? st->table_delta : 0);
        if (mask == CALC_DIRTY_TABLE && (digits != st->table_digits ||
            (!digits && calcTableBand(st->table_row) != calcTableBand(st->table_row - st->table_delta))))
            mask = CALC_DIRTY_FULL;
        st->table_digits = digits;
    }

    disp->beginFrame();
    if ((mask & CALC_DIRTY_ED) && !(mask & ~(CALC_DIRTY_ED | CALC_DIRTY_TOP)) &&
        st->popup==POPUP_NONE && ((st->mode==MODE_CALC && st->hist_focus<0) ||
                                  (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed = calcActiveEditor(st, &width);
        const bool visible = st->cursor_visible && (st->mode==MODE_SYMB || !st->engine.isBusy());
        if (paintEditorDelta(disp, ed, g_view->ink, width, visible)) {
            disp->endFrame();
            // Do not submit the entire screen between two small changed strips.
            if (mask & CALC_DIRTY_TOP) {
                disp->beginFrame();
                drawTopBar(disp, st);
                disp->endFrame();
            }
            return;
        }
    }
    // The latest dual-view card reserves a fixed result band. Do not
    // reuse surrounding pixels across a pan+flip burst, overlay or job.
    const bool flip=(mask & ~CALC_DIRTY_TOP)==CALC_DIRTY_RESULT;
    const bool pan=(mask & ~CALC_DIRTY_TOP)==CALC_DIRTY_PAN;
    if (st->mode==MODE_CALC && st->popup==POPUP_NONE && !st->toast_until_ms &&
        ((pan && st->hist_focus>=0 && st->hist_focus<st->hist_count) ||
         (flip && st->hist_count>0 && (st->hist_focus<0 || st->hist_focus==st->hist_count-1))) &&
        !st->engine.isBusy()) {
        drawCalcHistory(disp,st,pan,flip);
        disp->endFrame();
        if (mask & CALC_DIRTY_TOP) {
            disp->beginFrame();
            drawTopBar(disp, st);
            disp->endFrame();
        }
        return;
    }
    if ((mask & CALC_DIRTY_PAN) || (st->mode==MODE_CALC && (mask & CALC_DIRTY_RESULT)))
        mask |= CALC_DIRTY_HIST;
    // Leave the title and the input in Both mode untouched. Rendering
    // the input again may displace the panned result from the bounded arena.
    if ((mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP && st->popup == POPUP_PRETTY &&
        st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawPrettyBand(disp, st, st->hist[st->pretty_hist_idx], true);
        disp->endFrame();
        return;
    }
    // Only a single row event against an otherwise clean table is reusable.
    // Key bursts, overlays, unit changes and worker replies take the full path.
    if (mask == CALC_DIRTY_TABLE && st->mode == MODE_TABLE &&
        st->popup == POPUP_NONE && !st->toast_until_ms) {
        drawTableView(disp, st, st->table_delta);
        disp->endFrame();
        return;
    }
    if (mask == CALC_DIRTY_POPUP && st->popup == POPUP_LIST &&
        st->grid.stats == STAT_GRAPH && g_view->stats_trace.valid &&
        !st->grid.pending && !st->toast_until_ms) {
        stats_view::cursor(disp, st->grid.report, st->grid.point, g_view->stats_trace, true);
        disp->endFrame();
        return;
    }
    // Movement inside an unchanged opaque overlay cannot affect the hidden
    // graph or history. A completion, dismissal, resize or toast wins instead.
    if ((mask & CALC_DIRTY_POPUP) && !(mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED | CALC_DIRTY_TRACE)) &&
        (st->popup == POPUP_VIEWS || gridPopup(st->popup) || plotForm(st->popup) || picker(st) ||
         st->popup == POPUP_EE || st->popup == POPUP_EE_SOLVE ||
         st->popup == POPUP_SYSPLOT_TF || st->popup == POPUP_SYSPLOT_INFO)) {
        if ((st->popup == POPUP_PLOT_CALC || st->popup == POPUP_INTEGRAL || st->popup == POPUP_JUMP_X) &&
            (mask & CALC_DIRTY_SOFT) && g_view->marker_x>=0) {
            disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
            markerPixels(disp, st, false);
            disp->resetClip();
            g_view->marker_x=-1;
        }
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        // The Plot Analysis shadow reaches the first softkey scanline.
        if (plotForm(st->popup)) disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W-1, UI_SOFTKEY_Y-1);
        drawCalcPopup(disp, st, true);
        if (plotForm(st->popup)) disp->resetClip();
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
        disp->endFrame();
        return;
    }
    if (st->mode == MODE_CALC) {
        int cur_box_h = calcEditorBoxH(st);
        if (cur_box_h != st->nat_box_h) {
            st->nat_box_h = cur_box_h;
            mask |= (CALC_DIRTY_HIST | CALC_DIRTY_ED);
        }
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
        }
        // A full-screen formula pan only changes the opaque popup. The
        // narrow history margins remain intact until the next full redraw.
        if ((mask & CALC_DIRTY_HIST) && !(mask == CALC_DIRTY_HIST && st->popup == POPUP_PRETTY)) {
            drawCalcHistory(disp, st);
        }
        if (mask & CALC_DIRTY_ED) {
            bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
            if (st->natural_mode) {
                int box_y = 110 - cur_box_h;
                int ed_y0 = box_y - 1;
                disp->draw_box(0, ed_y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
                {
                    flint::gfx::Canvas cv = flint::classic::make_canvas(disp);
                    st->nat.render(&cv, CALC_ED_BOX_X, box_y, CALC_ED_BOX_W, cur_box_h,
                                   ed_focused, st->cursor_visible && !st->engine.isBusy());
                }
            } else {
                disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
                drawEditorBox(disp, &st->editor, g_view->ink,
                              CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                              CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                              ed_focused, st->cursor_visible && !st->engine.isBusy());
            }
        }
        if (st->popup != POPUP_NONE && (mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED))) {
            drawCalcPopup(disp, st);
        }
        if (mask & CALC_DIRTY_SOFT) {
            drawSoftkeyBar(disp, st);
        }
    } else if (mask == CALC_DIRTY_TOP) {
        drawTopBar(disp, st);
    } else {
        double trace_y = NAN;
        drawTopBar(disp, st, &trace_y);
        bool trace_only = st->mode == MODE_PLOT && st->popup == POPUP_NONE &&
                          (mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_TRACE;
        if (trace_only) {
            // Flush the header separately, avoiding the rectangle spanning
            // the entire screen width from the header down to the cursor.
            disp->endFrame();
            disp->beginFrame();
        } else if (st->mode == MODE_SYMB) {
            drawSymbView(disp, st);
        } else if (st->mode == MODE_TABLE) {
            drawTableView(disp, st);
        } else if (st->mode == MODE_SYSPLOT) {
            drawSysPlotCanvas(disp, st);
        } else {
            drawPlotCanvas(disp, st);
        }
        if (st->popup != POPUP_NONE) drawCalcPopup(disp, st);
        else if (st->mode == MODE_PLOT) drawTraceMarker(disp, st, trace_y, trace_only);
        if (!trace_only) drawSoftkeyBar(disp, st);
    }
    if ((mask & CALC_DIRTY_HIST) && st->toast_until_ms &&
        (st->popup != POPUP_NONE || st->mode == MODE_SYMB || st->mode == MODE_TABLE)) {
        // Errors must stay visible above modal forms without closing them.
        const char *tmsg = localizeUiMsg(st->toast_msg);
        const bool zt = UI_Display::hasNonAscii(tmsg);
        disp->resetClip();
        disp->draw_round_rect(8, 16, LCD_PIX_W - 16, zt ? 14 : 13, UI_COL_WHITE, UI_COL_INK);
        disp->draw_text_centered(11, zt ? 17 : 19, LCD_PIX_W - 22, zt ? 12 : 8, UI_COL_WHITE, -1, tmsg);
    }
    disp->endFrame();
}



static uint32_t homeOverlayToKey(uint8_t k) {
    switch (k) {
    case CALC_HOME_KEY_UP:    return KEY_UP;
    case CALC_HOME_KEY_DOWN:  return KEY_DOWN;
    case CALC_HOME_KEY_LEFT:  return KEY_LEFT;
    case CALC_HOME_KEY_RIGHT: return KEY_RIGHT;
    case CALC_HOME_KEY_ON:    return KEY_ON;
    default:                  return KEY_HOME;
    }
}

static int classicKeyToQuickIndex(uint32_t key) {
    switch (key) {
    case KEY_1: return 0; case KEY_2: return 1; case KEY_3: return 2;
    case KEY_4: return 3; case KEY_5: return 4; case KEY_6: return 5;
    case KEY_7: return 6; case KEY_8: return 7; case KEY_9: return 8;
    case KEY_0: return 9; default:    return -1;
    }
}

static flint::input::CalcEvent translateClassicCalcKey(ClassicCalcView &view,
                                                       uint32_t key, bool is_repeat) {
    using flint::input::CalcEvent;
    using flint::input::CalcEventKind;
    using flint::input::AlphaMode;

    const CalcInputContext ctx = view.st.input_context();
    const bool shift_held = is_repeat && view.st.mode == MODE_PLOT &&
                            flint::pal::input::is_key_down(KEY_SHIFT);
    const bool shifted = view.mod.has_shift() || shift_held;

    if (ctx == CalcInputContext::HomeWait) {
        switch (key) {
        case KEY_APPS:  return CalcEvent::simple(CalcEventKind::ReturnToCalc, false, is_repeat);
        case KEY_ON:    return CalcEvent::simple(CalcEventKind::CancelOrBack, false, is_repeat);
        case KEY_HOME:  return CalcEvent::simple(CalcEventKind::GoHome, false, is_repeat);
        case KEY_UP:    return CalcEvent::simple(CalcEventKind::NavUp, false, is_repeat);
        case KEY_DOWN:  return CalcEvent::simple(CalcEventKind::NavDown, false, is_repeat);
        case KEY_LEFT:  return CalcEvent::simple(CalcEventKind::NavLeft, false, is_repeat);
        case KEY_RIGHT: return CalcEvent::simple(CalcEventKind::NavRight, false, is_repeat);
        default:        return CalcEvent::simple(CalcEventKind::None, false, is_repeat);
        }
    }
    if (ctx == CalcInputContext::IntegralBusy) {
        if (key == KEY_ON) return CalcEvent::simple(CalcEventKind::CancelOrBack, false, is_repeat);
        if (key == KEY_F6) return CalcEvent::soft(5U, false, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, false, is_repeat);
    }
    if (ctx == CalcInputContext::GridPending) {
        if (key == KEY_ON) return CalcEvent::simple(CalcEventKind::CancelOrBack, shifted, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, false, is_repeat);
    }

    /* Global SHIFT + ON -> Shutdown */
    if (!is_repeat && key == KEY_ON && view.mod.has_shift()) {
        return CalcEvent::simple(CalcEventKind::RequestShutdown, true, false);
    }

    /* Global system / view keys (even while ALPHA is active) */
    if (!is_repeat && key == KEY_HOME) {
        return CalcEvent::simple(shifted ? CalcEventKind::OpenModes : CalcEventKind::GoHome, shifted, false);
    }
    if (!is_repeat && key == KEY_APPS) {
        return CalcEvent::simple(shifted ? CalcEventKind::ShowAboutToast : CalcEventKind::ReturnToCalc, shifted, false);
    }
    if (!is_repeat && key == KEY_ON) {
        return CalcEvent::simple(CalcEventKind::CancelOrBack, false, false);
    }
    if (!is_repeat && key == KEY_VIEWS) {
        return CalcEvent::simple(shifted ? CalcEventKind::OpenHelp : CalcEventKind::OpenViews, shifted, false);
    }

    /* Softkeys & navigation */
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
    case KEY_ENTER:     return CalcEvent::simple(CalcEventKind::Confirm, shifted, is_repeat);
    case KEY_BACKSPACE: return CalcEvent::simple(CalcEventKind::Backspace, shifted, is_repeat);
    default: break;
    }

    if (ctx == CalcInputContext::FilterSearch) {
        char ch = flint::pal::keymap::alpha_char(key, false);
        if (ch >= 'a' && ch <= 'z') return CalcEvent::text(ch, shifted, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, shifted, is_repeat);
    }

    /* HP 39gII View Trinity (active outside field popups) */
    const bool in_field_popup = (view.st.popup == POPUP_EE_SOLVE || view.st.popup == POPUP_PLOT_SETUP ||
                                 view.st.popup == POPUP_NUM_SETUP || view.st.popup == POPUP_JUMP_X ||
                                 view.st.popup == POPUP_INTEGRAL || view.st.popup == POPUP_SYSPLOT_TF ||
                                 gridPopup(view.st.popup));
    if (!in_field_popup) {
        if (key == KEY_SYMB) return CalcEvent::simple(CalcEventKind::OpenSymb, shifted, is_repeat);
        if (key == KEY_PLOT) return CalcEvent::simple(CalcEventKind::OpenPlot, shifted, is_repeat);
        if (key == KEY_NUM)  return CalcEvent::simple(CalcEventKind::OpenTable, shifted, is_repeat);
    } else if (key == KEY_NUM && view.st.popup == POPUP_LIST && !view.st.grid.editing) {
        return CalcEvent::simple(CalcEventKind::OpenTable, shifted, is_repeat);
    }

    if (!shifted && view.mod.alpha() == AlphaMode::None) {
        if (!in_field_popup && key == KEY_MATH) return CalcEvent::simple(CalcEventKind::OpenCatalog, false, is_repeat);
        if (!in_field_popup && key == KEY_VARS) return CalcEvent::simple(CalcEventKind::OpenVars, false, is_repeat);
    }

    if (ctx == CalcInputContext::NavOrQuick) {
        if (key == KEY_PLUS)        return CalcEvent::simple(CalcEventKind::ZoomIn, shifted, is_repeat);
        if (key == KEY_SUBTRACTION) return CalcEvent::simple(CalcEventKind::ZoomOut, shifted, is_repeat);
        const int qi = classicKeyToQuickIndex(key);
        if (qi >= 0) return CalcEvent::quick(static_cast<uint8_t>(qi), shifted, is_repeat);
        return CalcEvent::simple(CalcEventKind::None, shifted, is_repeat);
    }

    /* TextEditor context: alpha letters when active, else CalcMathAction */
    if (!shifted && view.mod.alpha() != AlphaMode::None) {
        char ch = flint::pal::keymap::alpha_char(key, view.mod.alpha() == AlphaMode::Upper);
        if (ch != 0) return CalcEvent::text(ch, false, is_repeat);
    }
    const auto act = flint::pal::keymap::calc_action(key, shifted);
    return CalcEvent::action(act, shifted, is_repeat);
}

static void applyStepResult(ClassicCalcView &view, const CalcStepResult &res) {
    if (res.clear_shift) view.mod.consume_shift();
    if (res.clear_alpha) view.mod.clear_alpha();
    if (res.effects & CALC_FX_NOTIFY_ACTIVITY) {
        SystemNotifyUserActivity();
    }
    if (res.effects & CALC_FX_DRAW_HOME_OVERLAY) {
        SystemDrawCalcHome(homeOverlayToKey(res.home_overlay_key), view.st.home_cancel);
    }
    if (res.effects & CALC_FX_REFRESH_IND) {
        refreshIndicators(&view, (res.effects & CALC_FX_FORCE_IND) != 0U);
    }
    if (res.check_auto_off && SystemCheckAutoPowerOff()) {
        view.st.exit_code = CALC_EXIT_SHUTDOWN;
        view.st.running = false;
    }
}

static void handleClassicInput(ClassicCalcView &view, uint32_t key, bool is_repeat) {
    const CalcInputContext ctx = view.st.input_context();
    if (ctx != CalcInputContext::HomeWait && ctx != CalcInputContext::IntegralBusy &&
        ctx != CalcInputContext::GridPending) {
        if (!is_repeat && key == KEY_SHIFT) {
            SystemNotifyUserActivity();
            view.mod.toggle_primary_shift();
            if (gridPopup(view.st.popup)) view.st.dirty_mask |= CALC_DIRTY_SOFT;
            refreshIndicators(&view, false);
            view.st.dirty_mask |= CALC_DIRTY_TOP;
            return;
        }
        if (!is_repeat && key == KEY_ALPHA) {
            SystemNotifyUserActivity();
            if (view.mod.has_shift()) view.mod.toggle_lower_alpha();
            else view.mod.cycle_alpha();
            refreshIndicators(&view, false);
            view.st.dirty_mask |= CALC_DIRTY_TOP;
            return;
        }
    }
    const auto ev = translateClassicCalcKey(view, key, is_repeat);
    const CalcStepResult res = view.st.dispatch(ev);
    applyStepResult(view, res);
}

static CalcViewport makeClassicViewport() {
    CalcViewport vp{};
    vp.plot_w = PLOT_W;
    vp.plot_h = PLOT_H;
    vp.ed_vis_chars = CALC_ED_VIS_CHARS;
    vp.symb_vis_chars = 36;
    vp.hist_visible = CALC_HIST_VISIBLE;
    vp.menu_rows = MENU_ROWS;
    vp.catalog_rows = CATALOG_ROWS;
    vp.ee_vis_rows = EE_VIS_ROWS;
    vp.vars_vis_rows = VARS_VIS_ROWS;
    vp.list_vis_rows = LIST_VIS_ROWS;
    vp.plot_calc_vis_rows = PLOT_CALC_VIS_ROWS;
    vp.table_vis_rows = TABLE_VIS_ROWS;
    vp.nat_min_h = kCompact ? 12 : 18;
    vp.nat_max_h = kCompact ? 22 : 56;
    vp.linear_ed_h = CALC_ED_BOX_H;
    vp.softkey_y = UI_SOFTKEY_Y;
    vp.pretty_w = PRETTY_W;
    vp.pretty_h = PRETTY_H;
    return vp;
}

}  // namespace

extern "C" int RunNativeCalc(UI_Display *disp) {
    if (disp == NULL || !disp->hasBuffer()) {
        return CALC_EXIT_HOME;
    }

    void *raw = malloc(sizeof(ClassicCalcView));
    if (raw == NULL) {
        UI_Modal::drawCard(disp, UI_APP_CALC, ui_tr("Out of memory", "内存不足"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(1000);
        return CALC_EXIT_HOME;
    }

    ClassicCalcView *view = new (raw) ClassicCalcView();
    g_view = view;
    CalcState *st = &view->st;
    st->init(makeClassicViewport());

    if (!st->start_engine()) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("CAS worker failed to start", "CAS 工作线程启动失败"),
                           ui_tr("Returning...", "正在返回..."));
        flint::pal::os::sleep_ms(1200);
        g_view = nullptr;
        view->~ClassicCalcView();
        free(view);
        return CALC_EXIT_HOME;
    }

    drainKeyFifo();
    refreshIndicators(view, true);
    renderScreen(disp, st);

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
        if (!st->engine.isRunning()) {
            UI_Modal::drawCard(disp, UI_APP_CALC, ui_tr("CAS unavailable", "CAS 不可用"),
                               ui_tr("Returning...", "正在返回..."));
            flint::pal::os::sleep_ms(1200);
            break;
        }

        flint::pal::KeyEvent kev{};
        while (st->running && flint::pal::input::pop_event(kev)) {
            const uint32_t key = static_cast<uint32_t>(kev.key);
            if (kev.pressed) {
                if (((gridPopup(st->popup) && st->grid.pending) ||
                     (st->popup == POPUP_INTEGRAL && st->follow_root)) && !st->engine.isBusy()) {
                    const uint16_t fx = st->poll_engine();
                    if (fx & CALC_FX_REFRESH_IND) refreshIndicators(view, (fx & CALC_FX_FORCE_IND) != 0U);
                }
                const CalcMode prev_mode = st->mode;
                const CalcPopup prev_popup = st->popup;
                const bool prev_plot_ed = st->plot_editing_fx;

                handleClassicInput(*view, key, false);

                if (st->running && isRepeatableKey(key) &&
                    st->mode == prev_mode &&
                    st->popup == prev_popup &&
                    st->plot_editing_fx == prev_plot_ed) {
                    repeater.press(key, flint::pal::os::ticks_ms());
                } else {
                    repeater.cancel();
                }
            } else {
                repeater.release(key);
            }
        }

        if (!st->running) break;

        if (repeater.active()) {
            const uint32_t held = repeater.held();
            if (repeater.poll(flint::pal::os::ticks_ms(), flint::pal::input::is_key_down(held))) {
                handleClassicInput(*view, held, true);
            }
        }

        if (!st->running) break;

        const uint16_t pfx = st->poll_engine();
        if (pfx & CALC_FX_REFRESH_IND) refreshIndicators(view, (pfx & CALC_FX_FORCE_IND) != 0U);

        if (st->home_wait) {
            if (!st->eval_pending) break;
            flint::pal::os::sleep_ms(10);
            continue;
        }

        const auto shown = flint::sys::sample_ui_clock();
        const CalcStepResult tres = st->tick(flint::pal::os::ticks_ms(),
                                             shown.seconds, nullptr, shown.session);
        applyStepResult(*view, tres);
        if (!st->running) break;

        if (st->dirty_mask != 0U) {
            renderScreen(disp, st);
        }

        flint::pal::os::sleep_ms(10);
    }

    bool vars_unsaved = false;
    bool vars_read_failed = false;
    bool hist_unsaved = false;
    st->save_and_cleanup(&vars_unsaved, &vars_read_failed, &hist_unsaved);
    if (vars_unsaved) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("Variables not saved", "变量未能保存"),
                           vars_read_failed
                               ? ui_tr("Read failed - check storage", "读取失败，请检查存储")
                               : ui_tr("Check M/L size and storage", "请检查矩阵/列表大小与存储"));
        flint::pal::os::sleep_ms(1500);
    }
    if (hist_unsaved) {
        UI_Modal::drawCard(disp, UI_APP_CALC,
                           ui_tr("History not saved", "历史未能保存"),
                           ui_tr("Check storage", "请检查存储"));
        flint::pal::os::sleep_ms(1200);
    }
    if constexpr (flint::pal::caps().has_indicators) {
        flint::pal::display::set_indicators({});
    }
    drainKeyFifo();

    const int ret = st->exit_code;
    g_view = nullptr;
    view->~ClassicCalcView();
    free(view);
    return ret;
}
