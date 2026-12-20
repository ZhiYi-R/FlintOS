/**
 * @file Frontends/prime/PrimeCanvasAdapter.hpp
 * @brief Zero-virtual adapter wrapping PrimeDisplay as flint::gfx::Canvas.
 */
#pragma once

#include "PrimeDisplay.hpp"
#include "gfx/Canvas.hpp"

namespace flint::prime {

inline constexpr int32_t map_color(flint::gfx::Color c) noexcept {
    switch (c) {
    case flint::gfx::Color::None:       return -1;
    case flint::gfx::Color::Background: return kColWhite;
    case flint::gfx::Color::AltRow:     return kColAltRow;
    case flint::gfx::Color::Surface:    return kColSurface;
    case flint::gfx::Color::PillBg:     return kColPillBg;
    case flint::gfx::Color::Border:     return kColBorder;
    case flint::gfx::Color::Muted:      return kColMuted;
    case flint::gfx::Color::FocusBg:    return kColAccent;
    case flint::gfx::Color::Text:       return kColText;
    case flint::gfx::Color::Ink:        return kColInk;
    case flint::gfx::Color::Black:      return kColBlack;
    case flint::gfx::Color::Accent:     return kColAccent;
    case flint::gfx::Color::Curve0:     return kColCurve[0];
    case flint::gfx::Color::Curve1:     return kColCurve[1];
    case flint::gfx::Color::Curve2:     return kColCurve[2];
    case flint::gfx::Color::Curve3:     return kColCurve[3];
    default:                            return kColInk;
    }
}

inline flint::gfx::Canvas make_canvas(PrimeDisplay *disp) noexcept {
    using flint::gfx::Canvas;
    using flint::gfx::Color;
    return Canvas{
        .ctx = disp,
        .has_buffer = [](void *c) { return static_cast<PrimeDisplay *>(c)->hasBuffer(); },
        .set_clip = [](void *c, int x0, int y0, int x1, int y1) {
            static_cast<PrimeDisplay *>(c)->setClip(x0, y0, x1, y1);
        },
        .reset_clip = [](void *c) {
            static_cast<PrimeDisplay *>(c)->resetClip();
        },
        .draw_point = [](void *c, int x, int y, Color col) {
            const int32_t v = map_color(col);
            if (v >= 0) static_cast<PrimeDisplay *>(c)->drawPoint(x, y, static_cast<uint16_t>(v));
        },
        .draw_hline = [](void *c, int x0, int x1, int y, Color col) {
            const int32_t v = map_color(col);
            if (v >= 0) static_cast<PrimeDisplay *>(c)->drawHLine(x0, x1, y, static_cast<uint16_t>(v));
        },
        .draw_vline = [](void *c, int x, int y0, int y1, Color col) {
            const int32_t v = map_color(col);
            if (v >= 0) static_cast<PrimeDisplay *>(c)->drawVLine(x, y0, y1, static_cast<uint16_t>(v));
        },
        .draw_line = [](void *c, int x0, int y0, int x1, int y1, Color col) {
            const int32_t v = map_color(col);
            if (v >= 0) static_cast<PrimeDisplay *>(c)->drawLine(x0, y0, x1, y1, static_cast<uint16_t>(v));
        },
        .draw_rect = [](void *c, int x, int y, int w, int h, Color border, Color fill) {
            static_cast<PrimeDisplay *>(c)->drawRect(x, y, w, h, map_color(border), map_color(fill));
        },
        .draw_round_rect = [](void *c, int x, int y, int w, int h, Color border, Color fill) {
            static_cast<PrimeDisplay *>(c)->drawRoundRect(x, y, w, h, map_color(border), map_color(fill));
        },
        .draw_char_ascii = [](void *c, int x, int y, char ch, uint8_t font_size, Color fg, Color bg) {
            const int32_t f = map_color(fg);
            if (f >= 0) {
                static_cast<PrimeDisplay *>(c)->drawCharAscii(x, y, ch, font_size,
                                                              static_cast<uint16_t>(f),
                                                              map_color(bg));
            }
        },
        .draw_math_glyph = [](void *c, int x, int y, const uint8_t *bits, int w, int h, Color fg) {
            const int32_t f = map_color(fg);
            if (f >= 0) {
                static_cast<PrimeDisplay *>(c)->drawMathGlyph(x, y, bits, w, h,
                                                              static_cast<uint16_t>(f));
            }
        },
        .draw_text_raw = [](void *c, int x, int y, uint8_t font_size, Color fg, Color bg, const char *s) {
            const int32_t f = map_color(fg);
            if (f >= 0) {
                static_cast<PrimeDisplay *>(c)->drawTextRaw(x, y, font_size,
                                                            static_cast<uint16_t>(f),
                                                            map_color(bg), s);
            }
        },
        .measure_text_px_fn = [](void *c, const char *s, uint8_t font_size) {
            return static_cast<PrimeDisplay *>(c)->measureTextPx(s, font_size);
        },
    };
}

}  // namespace flint::prime
