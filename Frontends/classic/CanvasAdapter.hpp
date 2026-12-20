/**
 * @file Frontends/classic/CanvasAdapter.hpp
 * @brief Zero-virtual adapter wrapping UI_Display as a flint::gfx::Canvas.
 */
#pragma once

#include "UICore.h"
#include "gfx/Canvas.hpp"

namespace flint::classic {

inline constexpr int16_t map_color(flint::gfx::Color c) noexcept {
    switch (c) {
    case flint::gfx::Color::None:       return -1;
    case flint::gfx::Color::Background: return UI_COL_WHITE;
    case flint::gfx::Color::AltRow:     return UI_COL_ALT_ROW;
    case flint::gfx::Color::Surface:    return UI_COL_SURFACE;
    case flint::gfx::Color::PillBg:     return UI_COL_PILL_BG;
    case flint::gfx::Color::Border:     return UI_COL_BORDER;
    case flint::gfx::Color::Muted:      return UI_COL_MUTED;
    case flint::gfx::Color::FocusBg:    return UI_COL_FOCUS_BG;
    case flint::gfx::Color::Text:       return UI_COL_TEXT;
    case flint::gfx::Color::Ink:
    case flint::gfx::Color::Accent:
    case flint::gfx::Color::Curve0:
    case flint::gfx::Color::Curve1:
    case flint::gfx::Color::Curve2:
    case flint::gfx::Color::Curve3:     return UI_COL_INK;
    case flint::gfx::Color::Black:      return UI_COL_BLACK;
    default:                            return UI_COL_INK;
    }
}

inline flint::gfx::Canvas make_canvas(UI_Display *disp) noexcept {
    using flint::gfx::Canvas;
    using flint::gfx::Color;
    return Canvas{
        .ctx = disp,
        .has_buffer = [](void *c) { return static_cast<UI_Display *>(c)->hasBuffer(); },
        .set_clip = [](void *c, int x0, int y0, int x1, int y1) {
            static_cast<UI_Display *>(c)->setClip(x0, y0, x1, y1);
        },
        .reset_clip = [](void *c) {
            static_cast<UI_Display *>(c)->resetClip();
        },
        .draw_point = [](void *c, int x, int y, Color col) {
            const int16_t v = map_color(col);
            if (v >= 0) {
                static_cast<UI_Display *>(c)->draw_point(static_cast<uint32_t>(x),
                                                         static_cast<uint32_t>(y),
                                                         static_cast<uint8_t>(v));
            }
        },
        .draw_hline = [](void *c, int x0, int x1, int y, Color col) {
            const int16_t v = map_color(col);
            if (v >= 0) static_cast<UI_Display *>(c)->draw_hline(x0, x1, y, static_cast<uint8_t>(v));
        },
        .draw_vline = [](void *c, int x, int y0, int y1, Color col) {
            const int16_t v = map_color(col);
            if (v >= 0) static_cast<UI_Display *>(c)->draw_vline(x, y0, y1, static_cast<uint8_t>(v));
        },
        .draw_line = [](void *c, int x0, int y0, int x1, int y1, Color col) {
            const int16_t v = map_color(col);
            if (v >= 0) {
                static_cast<UI_Display *>(c)->draw_line(static_cast<uint32_t>(x0),
                                                        static_cast<uint32_t>(y0),
                                                        static_cast<uint32_t>(x1),
                                                        static_cast<uint32_t>(y1),
                                                        static_cast<uint8_t>(v));
            }
        },
        .draw_rect = [](void *c, int x, int y, int w, int h, Color border, Color fill) {
            static_cast<UI_Display *>(c)->draw_rect(x, y, w, h, map_color(border), map_color(fill));
        },
        .draw_round_rect = [](void *c, int x, int y, int w, int h, Color border, Color fill) {
            static_cast<UI_Display *>(c)->draw_round_rect(x, y, w, h, map_color(border), map_color(fill));
        },
        .draw_char_ascii = [](void *c, int x, int y, char ch, uint8_t font_size, Color fg, Color bg) {
            const int16_t f = map_color(fg);
            if (f >= 0) {
                static_cast<UI_Display *>(c)->draw_char_ascii(x, y, ch, font_size,
                                                              static_cast<uint8_t>(f),
                                                              map_color(bg));
            }
        },
        .draw_math_glyph = [](void *c, int x, int y, const uint8_t *bits, int w, int h, Color fg) {
            const int16_t f = map_color(fg);
            if (f >= 0) {
                static_cast<UI_Display *>(c)->draw_math_glyph(x, y, bits, w, h,
                                                              static_cast<uint8_t>(f));
            }
        },
        .draw_text_raw = [](void *c, int x, int y, uint8_t font_size, Color fg, Color bg, const char *s) {
            const int16_t f = map_color(fg);
            if (f >= 0) {
                static_cast<UI_Display *>(c)->draw_text_raw(x, y, font_size,
                                                            static_cast<uint8_t>(f),
                                                            map_color(bg), s);
            }
        },
        .measure_text_px_fn = [](void *c, const char *s, uint8_t font_size) {
            return static_cast<UI_Display *>(c)->measure_text_px(s, font_size);
        },
    };
}

}  // namespace flint::classic
