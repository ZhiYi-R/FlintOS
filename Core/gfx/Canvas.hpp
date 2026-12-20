/**
 * @file Core/gfx/Canvas.hpp
 * @brief Hardware- and UI-independent 2D drawing interface using semantic colors.
 */
#pragma once

#include <stdint.h>

namespace flint::gfx {

enum class Color : uint8_t {
    None = 0,
    Background,
    AltRow,
    Surface,
    PillBg,
    Border,
    Muted,
    FocusBg,
    Text,
    Ink,
    Black,
    Accent,
    Curve0,
    Curve1,
    Curve2,
    Curve3,
};

struct Canvas {
    void *ctx = nullptr;
    bool (*has_buffer)(void *ctx) = nullptr;
    void (*set_clip)(void *ctx, int x0, int y0, int x1, int y1) = nullptr;
    void (*reset_clip)(void *ctx) = nullptr;
    void (*draw_point)(void *ctx, int x, int y, Color col) = nullptr;
    void (*draw_hline)(void *ctx, int x0, int x1, int y, Color col) = nullptr;
    void (*draw_vline)(void *ctx, int x, int y0, int y1, Color col) = nullptr;
    void (*draw_line)(void *ctx, int x0, int y0, int x1, int y1, Color col) = nullptr;
    void (*draw_rect)(void *ctx, int x, int y, int w, int h, Color border, Color fill) = nullptr;
    void (*draw_round_rect)(void *ctx, int x, int y, int w, int h, Color border, Color fill) = nullptr;
    void (*draw_char_ascii)(void *ctx, int x, int y, char ch, uint8_t font_size, Color fg, Color bg) = nullptr;
    void (*draw_math_glyph)(void *ctx, int x, int y, const uint8_t *bits, int w, int h, Color fg) = nullptr;
    void (*draw_text_raw)(void *ctx, int x, int y, uint8_t font_size, Color fg, Color bg, const char *s) = nullptr;
    int (*measure_text_px_fn)(void *ctx, const char *s, uint8_t font_size) = nullptr;

    inline bool hasBuffer() const noexcept {
        return ctx != nullptr && has_buffer != nullptr && has_buffer(ctx);
    }

    inline void setClip(int x0, int y0, int x1, int y1) const noexcept {
        if (ctx != nullptr && set_clip != nullptr) set_clip(ctx, x0, y0, x1, y1);
    }

    inline void resetClip() const noexcept {
        if (ctx != nullptr && reset_clip != nullptr) reset_clip(ctx);
    }

    inline void drawPoint(int x, int y, Color col) const noexcept {
        if (ctx != nullptr && draw_point != nullptr) draw_point(ctx, x, y, col);
    }

    inline void drawHLine(int x0, int x1, int y, Color col) const noexcept {
        if (ctx != nullptr && draw_hline != nullptr) draw_hline(ctx, x0, x1, y, col);
    }

    inline void drawVLine(int x, int y0, int y1, Color col) const noexcept {
        if (ctx != nullptr && draw_vline != nullptr) draw_vline(ctx, x, y0, y1, col);
    }

    inline void drawLine(int x0, int y0, int x1, int y1, Color col) const noexcept {
        if (ctx != nullptr && draw_line != nullptr) draw_line(ctx, x0, y0, x1, y1, col);
    }

    inline void drawRect(int x, int y, int w, int h, Color border, Color fill) const noexcept {
        if (ctx != nullptr && draw_rect != nullptr) draw_rect(ctx, x, y, w, h, border, fill);
    }

    inline void drawRoundRect(int x, int y, int w, int h, Color border, Color fill) const noexcept {
        if (ctx != nullptr && draw_round_rect != nullptr) draw_round_rect(ctx, x, y, w, h, border, fill);
    }

    inline void drawCharAscii(int x, int y, char ch, uint8_t font_size, Color fg, Color bg) const noexcept {
        if (ctx != nullptr && draw_char_ascii != nullptr) draw_char_ascii(ctx, x, y, ch, font_size, fg, bg);
    }

    inline void drawMathGlyph(int x, int y, const uint8_t *bits, int w, int h, Color fg) const noexcept {
        if (ctx != nullptr && draw_math_glyph != nullptr) draw_math_glyph(ctx, x, y, bits, w, h, fg);
    }

    inline void drawTextRaw(int x, int y, uint8_t font_size, Color fg, Color bg, const char *s) const noexcept {
        if (ctx != nullptr && draw_text_raw != nullptr) draw_text_raw(ctx, x, y, font_size, fg, bg, s);
    }

    inline int measureTextPx(const char *s, uint8_t font_size) const noexcept {
        if (ctx != nullptr && measure_text_px_fn != nullptr) return measure_text_px_fn(ctx, s, font_size);
        return 0;
    }
};

}  // namespace flint::gfx
