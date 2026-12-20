/**
 * @file Core/ui/UI_Config.h
 * @brief 4bpp grayscale palette, screen geometry, and key states
 */

#pragma once

#include <stdint.h>

#include "pal/display.hpp"
#include "pal/input.hpp"

namespace flint::ui {

enum class KeyState : int {
    Trig      = 0,
    LongPress = 1,
    Release   = 2,
};

enum class KeyMessageResult : int {
    Capture   = 1,
    FocusNext = 2,
    FocusPrev = 3,
};

using Palette = flint::pal::Palette;
using Layout = flint::pal::Layout;

inline constexpr Palette kPalette = flint::pal::display::spec().palette;
inline constexpr Layout kLayout = flint::pal::display::spec().layout;

}  // namespace flint::ui

/* Typed compatibility aliases for existing UI/Calc call sites. */
inline constexpr int KEY_TRIG       = static_cast<int>(flint::ui::KeyState::Trig);
inline constexpr int KEY_LONG_PRESS = static_cast<int>(flint::ui::KeyState::LongPress);
inline constexpr int KEY_RELEASE    = static_cast<int>(flint::ui::KeyState::Release);

inline constexpr uint32_t KEY_DEFAULT_PREV = KEY_UP;
inline constexpr uint32_t KEY_DEFAULT_NEXT = KEY_DOWN;

inline constexpr int KEY_MESSAGE_RET_CAPTURE    = static_cast<int>(flint::ui::KeyMessageResult::Capture);
inline constexpr int KEY_MESSAGE_RET_FOCUS_NEXT = static_cast<int>(flint::ui::KeyMessageResult::FocusNext);
inline constexpr int KEY_MESSAGE_RET_FOCUS_PREV = static_cast<int>(flint::ui::KeyMessageResult::FocusPrev);

inline constexpr uint8_t UI_COL_WHITE    = flint::ui::kPalette.white;
inline constexpr uint8_t UI_COL_ALT_ROW  = flint::ui::kPalette.alt_row;
inline constexpr uint8_t UI_COL_SURFACE  = flint::ui::kPalette.surface;
inline constexpr uint8_t UI_COL_PILL_BG  = flint::ui::kPalette.pill_bg;
inline constexpr uint8_t UI_COL_BORDER   = flint::ui::kPalette.border;
inline constexpr uint8_t UI_COL_MUTED    = flint::ui::kPalette.muted;
inline constexpr uint8_t UI_COL_FOCUS_BG = flint::ui::kPalette.focus_bg;
inline constexpr uint8_t UI_COL_TEXT     = flint::ui::kPalette.text;
inline constexpr uint8_t UI_COL_INK      = flint::ui::kPalette.ink;
inline constexpr uint8_t UI_COL_BLACK    = flint::ui::kPalette.black;

inline constexpr int UI_TOPBAR_Y      = flint::ui::kLayout.topbar_y;
inline constexpr int UI_TOPBAR_H      = flint::ui::kLayout.topbar_h;
inline constexpr int UI_CONTENT_Y     = flint::ui::kLayout.content_y;
inline constexpr int UI_CONTENT_H     = flint::ui::kLayout.content_h;
inline constexpr int UI_SOFTKEY_Y     = flint::ui::kLayout.softkey_y;
inline constexpr int UI_SOFTKEY_H     = flint::ui::kLayout.softkey_h;
inline constexpr int UI_SOFTKEY_COUNT = flint::ui::kLayout.softkey_count;

/* Legacy compatibility constants */
inline constexpr uint8_t WIN_DEFAULT_BG_COLOR         = UI_COL_WHITE;
inline constexpr uint8_t WIN_DEFAULT_BORDER_COLOR     = UI_COL_BORDER;
inline constexpr int WIN_DEFAULT_FONTSIZE             = 16;
inline constexpr uint8_t WIN_DEFAULT_TITLE_BG_COLOR   = UI_COL_INK;
inline constexpr uint8_t WIN_DEFAULT_TITLE_FONT_COLOR = UI_COL_WHITE;
inline constexpr int FUNCKEY_FONTSIZE                 = 12;
inline constexpr int FUNCKEY_BAR_Y                    = UI_SOFTKEY_Y;
inline constexpr int FUNCKEY_BAR_X                    = 0;
inline constexpr int FUNCKEY_BAR_WITDH                = LCD_PIX_W;
inline constexpr uint8_t FUNCKEY_BAR_BG_COLOR         = UI_COL_SURFACE;
inline constexpr int FUNCKEY_ITEM_MAX_CHAR            = 8;
