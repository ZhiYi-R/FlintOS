/**
 * @file Frontends/prime/PrimeCalcInternal.hpp
 * @brief Internal shared types and declarations for the 39GII-style HP Prime Calc frontend.
 */
#pragma once

#include "CalcState.hpp"
#include "PrimeCanvasAdapter.hpp"
#include "PrimeDisplay.hpp"
#include "UI_Language.h"
#include "input/InputHelpers.hpp"

namespace flint::prime::calc_ui {

inline constexpr int kPlotW = kW;
inline constexpr int kPlotH = kContentH;
inline constexpr int kPlotX0 = 0;
inline constexpr int kPlotX1 = kW - 1;
inline constexpr int kPlotY0 = kContentY;
inline constexpr int kPlotY1 = kContentY + kContentH - 1;

// 2D Pretty popup interior bounds (320x240 layout).
inline constexpr int kPrettyBoxX = 12;
inline constexpr int kPrettyBoxY = kContentY + 8;
inline constexpr int kPrettyBoxW = kW - 24;
inline constexpr int kPrettyBoxH = kContentH - 16;
inline constexpr int kPrettyX = kPrettyBoxX + 6;
inline constexpr int kPrettyY = kPrettyBoxY + 24;
inline constexpr int kPrettyW = kPrettyBoxW - 12;
inline constexpr int kPrettyH = kPrettyBoxH - 30;

struct PrimeCalcView {
    CalcState st;
    flint::input::StickyModifier mod;
    bool touched_plot = false;
    int last_popup_x = 0;
    int last_popup_y = 0;
    int last_popup_w = 0;
    int last_popup_h = 0;
    int last_popup_scroll = 0;
    int last_popup_rows = 0;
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
    constexpr int vis = 7;
    if (sel < vis) return 0;
    int s = sel - vis + 1;
    if (s > MENU_ITEM_COUNT - vis) s = MENU_ITEM_COUNT - vis;
    return (s < 0) ? 0 : s;
}

// Authentic 39GII shadowless popup frame: 1px kColInk border, solid kColInk 20px header, kColWhite body.
void drawPopupFrame(PrimeDisplay *disp, int mx, int my, int mw, int mh,
                    const char *title, const char *right_hint = nullptr);

void drawPlotMode(PrimeDisplay *disp, CalcState *st);
void drawSysPlotMode(PrimeDisplay *disp, CalcState *st);
void drawPopupOverlay(PrimeDisplay *disp, PrimeCalcView &view);

bool handlePopupTouch(PrimeCalcView &view, int tx, int ty);

}  // namespace flint::prime::calc_ui
