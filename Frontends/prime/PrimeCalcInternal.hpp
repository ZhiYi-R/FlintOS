/**
 * @file Frontends/prime/PrimeCalcInternal.hpp
 * @brief Internal shared types and declarations for the Paper & Ink HP Prime Calc frontend.
 */
#pragma once

#include "CalcState.hpp"
#include "PrimeCanvasAdapter.hpp"
#include "PrimeDisplay.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"

namespace flint::prime::calc_ui {

inline constexpr int kPlotW  = kW;
inline constexpr int kPlotH  = kContentH;
inline constexpr int kPlotX0 = 0;
inline constexpr int kPlotX1 = kW - 1;
inline constexpr int kPlotY0 = kContentY;
inline constexpr int kPlotY1 = kContentY + kContentH - 1;

// Standardized 2D Pretty popup interior bounds (320x240 Paper & Ink layout).
inline constexpr int kPrettyBoxX = 10;
inline constexpr int kPrettyBoxY = kContentY + 6;
inline constexpr int kPrettyBoxW = kW - 20;
inline constexpr int kPrettyBoxH = kContentH - 12;
inline constexpr int kPrettyX    = kPrettyBoxX + 6;
inline constexpr int kPrettyY    = kPrettyBoxY + 28;
inline constexpr int kPrettyW    = kPrettyBoxW - 12;
inline constexpr int kPrettyH    = kPrettyBoxH - 34;

// Standardized popup header height & close-box hit target.
inline constexpr int kPopupHeaderH = 24;
inline constexpr int kPopupCloseId = -2;

struct HistRowRect {
    int idx;
    int y0;
    int y1;
};

enum class PopupTouchKind : uint8_t {
    Ignored = 0,
    RedrawOnly,
    DispatchEvent,
};

struct PrimeCalcView {
    CalcState st;
    flint::input::StickyModifier mod;
    TouchTracker touch;
    bool touched_plot = false;
    bool touched_pretty = false;
    int last_pretty_tx = 0;
    int last_pretty_ty = 0;
    int hist_rect_count = 0;
    HistRowRect hist_rects[8]{};

    // Recorded during popup rendering so touch hit-testing always matches drawn geometry.
    int last_popup_x = 0;
    int last_popup_y = 0;
    int last_popup_w = 0;
    int last_popup_h = 0;
    int last_popup_scroll = 0;
    int last_popup_rows = 0;
    int last_popup_list_y0 = 0;
    int last_popup_row_step = 24;
    int popup_pressed_id = -1;
    bool has_rendered = false;
    int last_ed_h = 0;
    bool had_toast = false;
};

inline bool isZh() noexcept {
    return config_get_language() == LANG_CHINESE;
}

inline const char *matOpLabel(int op) noexcept {
    op = op % MAT_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kMatOpNames[op];
}

inline const char *listOpLabel(int op) noexcept {
    op = op % LIST_OP_COUNT;
    return (op == 0) ? ui_tr("Raw", "原值") : kListOpNames[op];
}

inline int menuFirst(int sel) noexcept {
    constexpr int vis = 6;
    if (sel < vis) return 0;
    int s = sel - vis + 1;
    if (s > MENU_ITEM_COUNT - vis) s = MENU_ITEM_COUNT - vis;
    return (s < 0) ? 0 : s;
}

// Unified Paper & Ink popup frame: alpha scrim, rounded white card, 2px top accent bar, 24px header, optional close button.
void drawPopupFrame(PrimeDisplay *disp, int mx, int my, int mw, int mh,
                    const char *title, const char *right_hint = nullptr,
                    bool has_close = true, bool danger = false, bool close_pressed = false);

void drawPlotMode(PrimeDisplay *disp, CalcState *st);
void drawSysPlotMode(PrimeDisplay *disp, CalcState *st);
void drawPopupOverlay(PrimeDisplay *disp, PrimeCalcView &view);

int hitTestPopupItem(const PrimeCalcView &view, int tx, int ty) noexcept;
PopupTouchKind handlePopupTouch(PrimeCalcView &view, int tx, int ty, int down_item,
                                flint::input::CalcEvent &out_ev);

}  // namespace flint::prime::calc_ui
