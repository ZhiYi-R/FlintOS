/**
 * @file Frontends/prime/PrimeDisplay.cpp
 * @brief 320x240 RGB565 software renderer with ASCII/CJK glyphs and touch softkeys.
 */
#include "PrimeDisplay.hpp"

#include "cjk_font.h"
#include "font_ascii.h"

#include <stdlib.h>
#include <string.h>

namespace flint::prime {

namespace {

inline uint16_t blend565(uint16_t dst, uint16_t src, uint8_t alpha4) noexcept {
    if (alpha4 >= 15U) return src;
    if (alpha4 == 0U) return dst;
    const uint32_t a = alpha4;
    const uint32_t ia = 15U - a;
    const uint32_t sr = (src >> 11) & 0x1FU;
    const uint32_t sg = (src >> 5) & 0x3FU;
    const uint32_t sb = src & 0x1FU;
    const uint32_t dr = (dst >> 11) & 0x1FU;
    const uint32_t dg = (dst >> 5) & 0x3FU;
    const uint32_t db = dst & 0x1FU;
    const uint32_t r = (sr * a + dr * ia + 7U) / 15U;
    const uint32_t g = (sg * a + dg * ia + 7U) / 15U;
    const uint32_t b = (sb * a + db * ia + 7U) / 15U;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline int glyphHeight(uint8_t font_size) noexcept {
    if (font_size >= 16U) return 16;
    if (font_size >= 12U) return 12;
    return 8;
}

inline int asciiAdvance(uint8_t font_size) noexcept {
    if (font_size >= 16U) return 8;
    return 6;
}

}  // namespace

PrimeDisplay::PrimeDisplay() noexcept {
    resetClip();
}

void PrimeDisplay::setClip(int x0, int y0, int x1, int y1) noexcept {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= kW) x1 = kW - 1;
    if (y1 >= kH) y1 = kH - 1;
    clip_x0_ = x0;
    clip_y0_ = y0;
    clip_x1_ = x1;
    clip_y1_ = y1;
}

void PrimeDisplay::resetClip() noexcept {
    clip_x0_ = 0;
    clip_y0_ = 0;
    clip_x1_ = kW - 1;
    clip_y1_ = kH - 1;
}

void PrimeDisplay::markDirty(int x0, int y0, int x1, int y1) noexcept {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= kW) x1 = kW - 1;
    if (y1 >= kH) y1 = kH - 1;
    if (x0 > x1 || y0 > y1) return;
    if (x0 < dirty_x0_) dirty_x0_ = x0;
    if (y0 < dirty_y0_) dirty_y0_ = y0;
    if (x1 > dirty_x1_) dirty_x1_ = x1;
    if (y1 > dirty_y1_) dirty_y1_ = y1;
}

void PrimeDisplay::putPixelRaw(uint16_t *fb, int x, int y, uint16_t color) const noexcept {
    if (x >= clip_x0_ && x <= clip_x1_ && y >= clip_y0_ && y <= clip_y1_) {
        fb[y * kW + x] = color;
    }
}

void PrimeDisplay::blendPixelRaw(uint16_t *fb, int x, int y, uint16_t color, uint8_t alpha4) const noexcept {
    if (x >= clip_x0_ && x <= clip_x1_ && y >= clip_y0_ && y <= clip_y1_) {
        uint16_t &dst = fb[y * kW + x];
        dst = blend565(dst, color, alpha4);
    }
}

void PrimeDisplay::clear(uint16_t color) noexcept {
    uint16_t *fb = buf();
    if (!fb) return;
    const int total = kW * kH;
    for (int i = 0; i < total; ++i) {
        fb[i] = color;
    }
    markDirty(0, 0, kW - 1, kH - 1);
}

void PrimeDisplay::fillRect(int x, int y, int w, int h, uint16_t color) noexcept {
    uint16_t *fb = buf();
    if (!fb || w <= 0 || h <= 0) return;
    int x0 = x;
    int y0 = y;
    int x1 = x + w - 1;
    int y1 = y + h - 1;
    if (x0 < clip_x0_) x0 = clip_x0_;
    if (y0 < clip_y0_) y0 = clip_y0_;
    if (x1 > clip_x1_) x1 = clip_x1_;
    if (y1 > clip_y1_) y1 = clip_y1_;
    if (x0 > x1 || y0 > y1) return;
    for (int py = y0; py <= y1; ++py) {
        uint16_t *row = fb + py * kW;
        for (int px = x0; px <= x1; ++px) {
            row[px] = color;
        }
    }
    markDirty(x0, y0, x1, y1);
}

void PrimeDisplay::drawPoint(int x, int y, uint16_t color) noexcept {
    uint16_t *fb = buf();
    if (!fb) return;
    if (x >= clip_x0_ && x <= clip_x1_ && y >= clip_y0_ && y <= clip_y1_) {
        fb[y * kW + x] = color;
        markDirty(x, y, x, y);
    }
}

void PrimeDisplay::drawHLine(int x0, int x1, int y, uint16_t color) noexcept {
    if (x0 > x1) {
        const int t = x0;
        x0 = x1;
        x1 = t;
    }
    fillRect(x0, y, x1 - x0 + 1, 1, color);
}

void PrimeDisplay::drawVLine(int x, int y0, int y1, uint16_t color) noexcept {
    if (y0 > y1) {
        const int t = y0;
        y0 = y1;
        y1 = t;
    }
    fillRect(x, y0, 1, y1 - y0 + 1, color);
}

void PrimeDisplay::drawLine(int x0, int y0, int x1, int y1, uint16_t color) noexcept {
    uint16_t *fb = buf();
    if (!fb) return;
    if (y0 == y1) {
        drawHLine(x0, x1, y0, color);
        return;
    }
    if (x0 == x1) {
        drawVLine(x0, y0, y1, color);
        return;
    }
    const int min_x = (x0 < x1) ? x0 : x1;
    const int max_x = (x0 > x1) ? x0 : x1;
    const int min_y = (y0 < y1) ? y0 : y1;
    const int max_y = (y0 > y1) ? y0 : y1;
    if (max_x < clip_x0_ || min_x > clip_x1_ || max_y < clip_y0_ || min_y > clip_y1_) return;

    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        putPixelRaw(fb, x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = err * 2;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    markDirty(min_x, min_y, max_x, max_y);
}

void PrimeDisplay::drawRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept {
    if (w <= 0 || h <= 0) return;
    if (fill >= 0) {
        fillRect(x, y, w, h, static_cast<uint16_t>(fill));
    }
    if (border >= 0) {
        const uint16_t bc = static_cast<uint16_t>(border);
        drawHLine(x, x + w - 1, y, bc);
        drawHLine(x, x + w - 1, y + h - 1, bc);
        drawVLine(x, y, y + h - 1, bc);
        drawVLine(x + w - 1, y, y + h - 1, bc);
    }
}

void PrimeDisplay::drawRoundRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept {
    if (w <= 2 || h <= 2) {
        drawRect(x, y, w, h, border, fill);
        return;
    }
    if (fill >= 0) {
        const uint16_t fc = static_cast<uint16_t>(fill);
        fillRect(x + 1, y, w - 2, 1, fc);
        fillRect(x, y + 1, w, h - 2, fc);
        fillRect(x + 1, y + h - 1, w - 2, 1, fc);
    }
    if (border >= 0) {
        const uint16_t bc = static_cast<uint16_t>(border);
        drawHLine(x + 1, x + w - 2, y, bc);
        drawHLine(x + 1, x + w - 2, y + h - 1, bc);
        drawVLine(x, y + 1, y + h - 2, bc);
        drawVLine(x + w - 1, y + 1, y + h - 2, bc);
    }
}

void PrimeDisplay::drawCharAscii(int x, int y, char ch, uint8_t font_size,
                                 uint16_t fg, int32_t bg) noexcept {
    uint16_t *fb = buf();
    if (!fb) return;
    unsigned char uc = static_cast<unsigned char>(ch);
    if (uc < 32U || uc > 126U) uc = '?';
    const int gh = glyphHeight(font_size);
    const int gw = asciiAdvance(font_size);
    const uint8_t *font = (gh == 16) ? VGA_Ascii_8x16 : (gh == 12) ? orp_Ascii_6x12 : VGA_Ascii_5x8;
    const uint8_t *glyph = font + (uc - 32U) * static_cast<unsigned>(gh);
    if (x + gw <= clip_x0_ || x > clip_x1_ || y + gh <= clip_y0_ || y > clip_y1_) return;

    for (int row = 0; row < gh; ++row) {
        const uint8_t bits = glyph[row];
        for (int col = 0; col < gw; ++col) {
            const bool set = (bits & (0x80U >> col)) != 0U;
            if (set) {
                putPixelRaw(fb, x + col, y + row, fg);
            } else if (bg >= 0) {
                putPixelRaw(fb, x + col, y + row, static_cast<uint16_t>(bg));
            }
        }
    }
    markDirty(x, y, x + gw - 1, y + gh - 1);
}

void PrimeDisplay::drawMathGlyph(int x, int y, const uint8_t *bits, int w, int h,
                                 uint16_t fg) noexcept {
    uint16_t *fb = buf();
    if (!fb || !bits || w <= 0 || h <= 0) return;
    const int row_bytes = (w + 7) >> 3;
    for (int row = 0; row < h; ++row) {
        for (int col = 0; col < w; ++col) {
            if ((bits[row * row_bytes + (col >> 3)] & (0x80U >> (col & 7))) != 0U) {
                putPixelRaw(fb, x + col, y + row, fg);
            }
        }
    }
    markDirty(x, y, x + w - 1, y + h - 1);
}

void PrimeDisplay::drawTextRaw(int x, int y, uint8_t font_size,
                               uint16_t fg, int32_t bg, const char *s) noexcept {
    uint16_t *fb = buf();
    if (!fb || !s) return;
    const int gh = glyphHeight(font_size);
    const int aw = asciiAdvance(font_size);
    int cx = x;
    const char *p = s;

    while (*p != '\0') {
        const unsigned char lead = static_cast<unsigned char>(*p);
        if (lead == '\n') {
            y += gh + 2;
            cx = x;
            ++p;
            continue;
        }
        if (lead < 0x80U) {
            if (cx > clip_x1_) break;
            if (cx + aw > clip_x0_) {
                drawCharAscii(cx, y, static_cast<char>(lead), font_size, fg, bg);
            }
            cx += aw;
            ++p;
            continue;
        }
        const uint32_t cp = cjkfont::utf8_next(p);
        if (cx > clip_x1_) break;
        if (gh >= 16) {
            const uint8_t *g16 = cjkfont::glyph(cp);
            if (g16) {
                if (bg >= 0) fillRect(cx, y, 16, 16, static_cast<uint16_t>(bg));
                for (int r = 0; r < 16; ++r) {
                    const uint16_t row_bits = (static_cast<uint16_t>(g16[r * 2]) << 8) | g16[r * 2 + 1];
                    for (int c = 0; c < 16; ++c) {
                        if ((row_bits & (0x8000U >> c)) != 0U) {
                            putPixelRaw(fb, cx + c, y + r, fg);
                        }
                    }
                }
                markDirty(cx, y, cx + 15, y + 15);
                cx += 16;
                continue;
            }
        }
        const uint8_t *g12 = cjkfont::glyph12(cp);
        if (g12) {
            const int oy = (gh < 12) ? -1 : ((gh > 12) ? (gh - 12) / 2 : 0);
            if (bg >= 0) fillRect(cx, y + oy, 12, 12, static_cast<uint16_t>(bg));
            for (int r = 0; r < 12; ++r) {
                for (int c = 0; c < 12; c += 2) {
                    const uint8_t byte = g12[r * 6 + (c >> 1)];
                    const uint8_t a0 = static_cast<uint8_t>(byte >> 4);
                    const uint8_t a1 = static_cast<uint8_t>(byte & 0x0FU);
                    if (a0) blendPixelRaw(fb, cx + c, y + oy + r, fg, a0);
                    if (a1) blendPixelRaw(fb, cx + c + 1, y + oy + r, fg, a1);
                }
            }
            markDirty(cx, y + oy, cx + 11, y + oy + 11);
            cx += 12;
        } else {
            drawCharAscii(cx, y, '?', font_size, fg, bg);
            cx += aw;
        }
    }
}

int PrimeDisplay::measureTextPx(const char *s, uint8_t font_size) const noexcept {
    if (!s) return 0;
    const int gh = glyphHeight(font_size);
    const int aw = asciiAdvance(font_size);
    const int cw = (gh >= 16) ? 16 : 12;
    int w = 0;
    int max_w = 0;
    const char *p = s;
    while (*p != '\0') {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == '\n') {
            if (w > max_w) max_w = w;
            w = 0;
            ++p;
            continue;
        }
        if (c < 0x80U) {
            w += aw;
            ++p;
        } else {
            (void)cjkfont::utf8_next(p);
            w += cw;
        }
    }
    return (w > max_w) ? w : max_w;
}

void PrimeDisplay::drawTextCentered(int x, int y, int w, uint8_t font_size,
                                    uint16_t fg, int32_t bg, const char *s) noexcept {
    if (!s || w <= 0) return;
    const int tw = measureTextPx(s, font_size);
    const int tx = x + (w - tw) / 2;
    const int old_x0 = clip_x0_;
    const int old_x1 = clip_x1_;
    if (x > clip_x0_) clip_x0_ = x;
    if (x + w - 1 < clip_x1_) clip_x1_ = x + w - 1;
    drawTextRaw((tx < x) ? x : tx, y, font_size, fg, bg, s);
    clip_x0_ = old_x0;
    clip_x1_ = old_x1;
}

void PrimeDisplay::drawTextClipped(int x, int y, int max_w, uint8_t font_size,
                                   uint16_t fg, int32_t bg, const char *s) noexcept {
    if (!s || max_w <= 0) return;
    const int old_x1 = clip_x1_;
    if (x + max_w - 1 < clip_x1_) clip_x1_ = x + max_w - 1;
    drawTextRaw(x, y, font_size, fg, bg, s);
    clip_x1_ = old_x1;
}

void PrimeDisplay::drawTextRight(int right_x, int y, uint8_t font_size,
                                 uint16_t fg, int32_t bg, const char *s) noexcept {
    if (!s) return;
    const int tw = measureTextPx(s, font_size);
    drawTextRaw(right_x - tw, y, font_size, fg, bg, s);
}

void PrimeDisplay::drawScrollbar(int x, int y, int h, uint32_t total, uint32_t vis,
                                 uint32_t pos) noexcept {
    if (h <= 4 || total <= vis || vis == 0U) return;
    fillRect(x, y, 3, h, kColSurface);
    uint32_t thumb = static_cast<uint32_t>(h) * vis / total;
    if (thumb < 10U) thumb = 10U;
    if (thumb > static_cast<uint32_t>(h)) thumb = static_cast<uint32_t>(h);
    const uint32_t max_pos = total - vis;
    if (pos > max_pos) pos = max_pos;
    const uint32_t off = (max_pos > 0U) ? (pos * (static_cast<uint32_t>(h) - thumb) / max_pos) : 0U;
    fillRect(x, y + static_cast<int>(off), 3, static_cast<int>(thumb), kColMuted);
}

uint16_t PrimeDisplay::pixelAt(int x, int y) const noexcept {
    uint16_t *fb = buf();
    if (!fb || x < 0 || x >= kW || y < 0 || y >= kH) return kColWhite;
    return fb[y * kW + x];
}

void PrimeDisplay::drawProgressBar(int x, int y, int w, int h, uint32_t pct) noexcept {
    if (w < 4 || h < 4) return;
    if (pct > 100U) pct = 100U;
    drawRect(x, y, w, h, kColBorder, kColWhite);
    const int inner_w = w - 2;
    const int fill_w = static_cast<int>((static_cast<uint32_t>(inner_w) * pct + 50U) / 100U);
    if (fill_w > 0) {
        fillRect(x + 1, y + 1, fill_w, h - 2, kColInk);
    }
}

void PrimeDisplay::drawToggle(int x, int y, bool on, bool focused) noexcept {
    constexpr int w = 22;
    constexpr int h = 12;
    const uint16_t border = focused ? kColWhite : kColInk;
    const uint16_t track = on ? (focused ? kColWhite : kColInk) : (focused ? kColFocusBg : kColSurface);
    drawRoundRect(x, y, w, h, border, track);
    const int knob_x = on ? (x + w - 9) : (x + 2);
    const uint16_t knob = on ? (focused ? kColFocusBg : kColWhite) : (focused ? kColWhite : kColInk);
    fillRect(knob_x, y + 2, 7, h - 4, knob);
}

void PrimeDisplay::drawEmblem4bpp(int x, int y, int w, int h, const uint8_t *packed4bpp) noexcept {
    if (!packed4bpp || w <= 0 || h <= 0) return;
    const int stride = (w + 1) / 2;
    for (int row = 0; row < h; ++row) {
        const uint8_t *src = packed4bpp + row * stride;
        for (int col = 0; col < w; ++col) {
            const uint8_t byte = src[col >> 1];
            const uint8_t nib = (col & 1) ? static_cast<uint8_t>(byte & 0x0FU)
                                          : static_cast<uint8_t>(byte >> 4);
            if (nib != 0x0FU) {
                const uint8_t v = static_cast<uint8_t>(nib * 17U);
                drawPoint(x + col, y + row, rgb565(v, v, v));
            }
        }
    }
}

void PrimeDisplay::drawSoftkeyBar(const char *const labels[6], int active_idx,
                                  bool dim_others) noexcept {
    drawHLine(0, kW - 1, kSoftY, kColBorder);
    for (int i = 0; i < kSoftCount; ++i) {
        const int x0 = (i * kW) / kSoftCount;
        const int x1 = ((i + 1) * kW) / kSoftCount - 1;
        const int w = x1 - x0 + 1;
        const bool is_active = (i == active_idx);
        if (is_active) {
            fillRect(x0, kSoftY, w, kSoftH, kColInk);
        } else {
            fillRect(x0, kSoftY + 1, w, kSoftH - 1, kColSurface);
            if (i + 1 < kSoftCount && (i + 1) != active_idx) {
                drawVLine(x1, kSoftY + 2, kH - 2, kColBorder);
            }
        }
        const char *lbl = (labels && labels[i]) ? labels[i] : "";
        if (lbl[0] != '\0') {
            const uint16_t fg = is_active ? kColWhite : (dim_others ? kColMuted : kColText);
            const uint8_t fs = (measureTextPx(lbl, 12U) <= w - 4) ? 12U : 8U;
            const int ty = kSoftY + (kSoftH - glyphHeight(fs)) / 2;
            drawTextCentered(x0 + 1, ty, w - 2, fs, fg, -1, lbl);
        }
    }
}

void PrimeDisplay::drawModalCard(const char *title, const char *body,
                                 const char *hint) noexcept {
    const int cw = 264;
    const int ch = hint ? 96 : 80;
    const int cx = (kW - cw) / 2;
    const int cy = (kH - ch) / 2;
    resetClip();
    drawRect(cx, cy, cw, ch, kColInk, kColWhite);
    fillRect(cx + 1, cy + 1, cw - 2, 20, kColInk);
    drawTextCentered(cx + 8, cy + 5, cw - 16, 12, kColWhite, -1, title ? title : "");
    drawTextCentered(cx + 10, cy + 36, cw - 20, 12, kColText, -1, body ? body : "");
    if (hint && hint[0] != '\0') {
        drawHLine(cx + 12, cx + cw - 13, cy + ch - 24, kColSurface);
        drawTextCentered(cx + 10, cy + ch - 18, cw - 20, 8, kColMuted, -1, hint);
    }
    flush();
}

int PrimeDisplay::hitTestSoftkey(int x, int y) noexcept {
    if (y < kSoftY || y >= kH || x < 0 || x >= kW) return -1;
    const int slot_w = kW / kSoftCount;
    int idx = x / slot_w;
    if (idx < 0) idx = 0;
    if (idx >= kSoftCount) idx = kSoftCount - 1;
    return idx;
}

void PrimeDisplay::flush() noexcept {
    if (dirty_x0_ > dirty_x1_ || dirty_y0_ > dirty_y1_) return;
    flint::pal::display::flush_rect(
        flint::pal::display::framebuffer(),
        static_cast<uint32_t>(dirty_x0_),
        static_cast<uint32_t>(dirty_y0_),
        static_cast<uint32_t>(dirty_x1_),
        static_cast<uint32_t>(dirty_y1_));
    dirty_x0_ = kW;
    dirty_y0_ = kH;
    dirty_x1_ = -1;
    dirty_y1_ = -1;
}

void PrimeDisplay::flushRect(int x0, int y0, int x1, int y1) noexcept {
    markDirty(x0, y0, x1, y1);
    flush();
}

}  // namespace flint::prime
