/**
 * @file Frontends/prime/PrimeDisplay.cpp
 * @brief 320x240 RGB565 Paper & Ink renderer with rounded primitives, icons, keycaps, and touch softkeys.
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

inline uint8_t boostCjkAlpha(uint8_t a4) noexcept {
    // Mild contrast lift for downsampled 12x12 CJK strokes on physical RGB565 TFT LCDs.
    static constexpr uint8_t kLut[16] = {
        0, 2, 4, 6, 8, 10, 11, 12, 13, 14, 15, 15, 15, 15, 15, 15
    };
    return kLut[a4 & 0x0FU];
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

void PrimeDisplay::dimRect(int x, int y, int w, int h, uint16_t tint, uint8_t alpha4) noexcept {
    // Solid-color coss ui design: avoid translucent screen dimming on 320x240 LCD.
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)tint;
    (void)alpha4;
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

void PrimeDisplay::drawLineThick(int x0, int y0, int x1, int y1, uint16_t color) noexcept {
    drawLine(x0, y0, x1, y1, color);
    if (abs(x1 - x0) >= abs(y1 - y0)) {
        drawLine(x0, y0 + 1, x1, y1 + 1, color);
    } else {
        drawLine(x0 + 1, y0, x1 + 1, y1, color);
    }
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

void PrimeDisplay::drawRoundRectR(int x, int y, int w, int h, int radius,
                                  int32_t border, int32_t fill) noexcept {
    // Sharp 0px architectural corners for razor-clean 320x240 RGB565 rendering.
    (void)radius;
    drawRect(x, y, w, h, border, fill);
}

void PrimeDisplay::drawRoundRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept {
    drawRect(x, y, w, h, border, fill);
}

void PrimeDisplay::drawRoundRectThick(int x, int y, int w, int h, int radius,
                                      uint16_t border, int32_t fill) noexcept {
    (void)radius;
    if (w <= 4 || h <= 4) {
        drawRect(x, y, w, h, border, fill);
        return;
    }
    if (fill >= 0) {
        fillRect(x, y, w, h, static_cast<uint16_t>(fill));
    }
    drawRect(x, y, w, h, border, -1);
    drawRect(x + 1, y + 1, w - 2, h - 2, border, -1);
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
                    const uint8_t a0 = boostCjkAlpha(static_cast<uint8_t>(byte >> 4));
                    const uint8_t a1 = boostCjkAlpha(static_cast<uint8_t>(byte & 0x0FU));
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

void PrimeDisplay::drawTextBold(int x, int y, uint8_t font_size, uint16_t fg, const char *s) noexcept {
    // Avoid synthetic +1px double-strike on bitmap fonts, which glues 6x12 letters and smears 16x16 CJK.
    drawTextRaw(x, y, font_size, fg, -1, s);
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

int PrimeDisplay::measureKeycapPx(const char *label) const noexcept {
    if (!label || !label[0]) return 0;
    return measureTextPx(label, 8U) + 8;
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

void PrimeDisplay::drawTextCenteredBold(int x, int y, int w, uint8_t font_size,
                                        uint16_t fg, const char *s) noexcept {
    if (!s || w <= 0) return;
    const int tw = measureTextPx(s, font_size);
    const int tx = x + (w - tw) / 2;
    const int old_x0 = clip_x0_;
    const int old_x1 = clip_x1_;
    if (x > clip_x0_) clip_x0_ = x;
    if (x + w - 1 < clip_x1_) clip_x1_ = x + w - 1;
    drawTextBold((tx < x) ? x : tx, y, font_size, fg, s);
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

void PrimeDisplay::drawTextClippedBold(int x, int y, int max_w, uint8_t font_size,
                                       uint16_t fg, const char *s) noexcept {
    if (!s || max_w <= 0) return;
    const int old_x1 = clip_x1_;
    if (x + max_w - 1 < clip_x1_) clip_x1_ = x + max_w - 1;
    drawTextBold(x, y, font_size, fg, s);
    clip_x1_ = old_x1;
}

void PrimeDisplay::drawTextRight(int right_x, int y, uint8_t font_size,
                                 uint16_t fg, int32_t bg, const char *s) noexcept {
    if (!s) return;
    const int tw = measureTextPx(s, font_size);
    drawTextRaw(right_x - tw, y, font_size, fg, bg, s);
}

void PrimeDisplay::drawPill(int x, int y, int w, int h, uint16_t bg, int32_t border,
                            uint16_t fg, uint8_t font_size, const char *text, bool bold) noexcept {
    drawRect(x, y, w, h, border, bg);
    if (text && text[0] != '\0') {
        const int gh = glyphHeight(font_size);
        const int ty = y + (h - gh) / 2 + ((gh == 12 && !hasNonAscii(text)) ? 1 : 0);
        if (bold) drawTextCenteredBold(x + 2, ty, w - 4, font_size, fg, text);
        else drawTextCentered(x + 2, ty, w - 4, font_size, fg, -1, text);
    }
}

int PrimeDisplay::drawKeycap(int x, int y, const char *label) noexcept {
    if (!label || !label[0]) return 0;
    const int w = measureKeycapPx(label);
    constexpr int h = 14;
    drawRect(x, y, w, h, kColBorder, kColSurface);
    drawHLine(x, x + w - 1, y + h - 1, kColBorderStrong);
    drawTextCentered(x + 2, y + 3, w - 4, 8U, kColInk, -1, label);
    return w;
}

void PrimeDisplay::drawBatteryIcon(int x, int y, uint32_t pct,
                                   bool external_power, bool low_battery) noexcept {
    if (pct > 100U) pct = 100U;
    const uint16_t outline = low_battery ? kColDanger : kColInk;
    drawRect(x, y, 16, 10, outline, kColWhite);
    fillRect(x + 16, y + 3, 2, 4, outline);
    if (external_power) {
        fillRect(x + 2, y + 2, 12, 6, kColSuccess);
        drawHLine(x + 7, x + 9, y + 3, kColWhite);
        drawHLine(x + 6, x + 9, y + 4, kColWhite);
        drawHLine(x + 7, x + 10, y + 5, kColWhite);
        drawHLine(x + 7, x + 8, y + 6, kColWhite);
    } else {
        const uint32_t fill_pct = (pct < 8U && pct > 0U) ? 8U : pct;
        const int fw = static_cast<int>((12U * fill_pct + 50U) / 100U);
        if (fw > 0) {
            const uint16_t col = low_battery ? kColDanger : kColInk;
            fillRect(x + 2, y + 2, fw, 6, col);
        }
    }
}

void PrimeDisplay::drawIcon16(int x, int y, IconId id, uint16_t color) noexcept {
    switch (id) {
    case IconId::Folder:
        drawRoundRectR(x + 1, y + 2, 6, 4, 1, -1, color);
        drawRoundRectR(x + 1, y + 4, 14, 10, 2, color, -1);
        drawHLine(x + 2, x + 13, y + 5, color);
        drawVLine(x + 2, y + 5, y + 12, color);
        drawVLine(x + 13, y + 5, y + 12, color);
        drawHLine(x + 2, x + 13, y + 12, color);
        break;
    case IconId::File:
        drawHLine(x + 3, x + 9, y + 1, color);
        drawHLine(x + 3, x + 12, y + 14, color);
        drawVLine(x + 3, y + 1, y + 14, color);
        drawVLine(x + 12, y + 4, y + 14, color);
        drawLine(x + 9, y + 1, x + 12, y + 4, color);
        drawHLine(x + 9, x + 12, y + 4, color);
        drawVLine(x + 9, y + 1, y + 4, color);
        drawHLine(x + 5, x + 10, y + 7, color);
        drawHLine(x + 5, x + 10, y + 10, color);
        break;
    case IconId::Terminal:
        drawRoundRectR(x + 1, y + 2, 14, 12, 2, color, -1);
        drawLine(x + 4, y + 5, x + 7, y + 8, color);
        drawLine(x + 7, y + 8, x + 4, y + 11, color);
        drawLine(x + 5, y + 5, x + 8, y + 8, color);
        drawLine(x + 8, y + 8, x + 5, y + 11, color);
        drawHLine(x + 8, x + 12, y + 11, color);
        break;
    case IconId::System:
        drawRoundRectR(x + 1, y + 2, 14, 12, 2, color, -1);
        fillRect(x + 4, y + 8, 2, 4, color);
        fillRect(x + 7, y + 5, 2, 7, color);
        fillRect(x + 10, y + 7, 2, 5, color);
        break;
    case IconId::Settings:
        drawHLine(x + 2, x + 13, y + 4, color);
        drawHLine(x + 2, x + 13, y + 5, color);
        fillRect(x + 4, y + 2, 4, 6, color);
        drawHLine(x + 2, x + 13, y + 10, color);
        drawHLine(x + 2, x + 13, y + 11, color);
        fillRect(x + 9, y + 8, 4, 6, color);
        break;
    case IconId::Info:
        drawRoundRectR(x + 1, y + 1, 14, 14, 6, color, -1);
        fillRect(x + 7, y + 4, 2, 2, color);
        fillRect(x + 7, y + 7, 2, 5, color);
        break;
    case IconId::ChevronRight:
        drawLine(x + 6, y + 4, x + 10, y + 8, color);
        drawLine(x + 10, y + 8, x + 6, y + 12, color);
        drawLine(x + 7, y + 4, x + 11, y + 8, color);
        drawLine(x + 11, y + 8, x + 7, y + 12, color);
        break;
    case IconId::CloseX:
        drawLine(x + 4, y + 4, x + 11, y + 11, color);
        drawLine(x + 5, y + 4, x + 11, y + 10, color);
        drawLine(x + 11, y + 4, x + 4, y + 11, color);
        drawLine(x + 10, y + 4, x + 4, y + 10, color);
        break;
    case IconId::Check:
        drawLine(x + 3, y + 8, x + 6, y + 11, color);
        drawLine(x + 3, y + 9, x + 6, y + 12, color);
        drawLine(x + 6, y + 11, x + 12, y + 5, color);
        drawLine(x + 6, y + 12, x + 12, y + 6, color);
        break;
    case IconId::ArrowLeft:
        drawLine(x + 10, y + 4, x + 6, y + 8, color);
        drawLine(x + 6, y + 8, x + 10, y + 12, color);
        drawLine(x + 9, y + 4, x + 5, y + 8, color);
        drawLine(x + 5, y + 8, x + 9, y + 12, color);
        break;
    case IconId::ArrowRight:
        drawLine(x + 6, y + 4, x + 10, y + 8, color);
        drawLine(x + 10, y + 8, x + 6, y + 12, color);
        drawLine(x + 7, y + 4, x + 11, y + 8, color);
        drawLine(x + 11, y + 8, x + 7, y + 12, color);
        break;
    }
}

void PrimeDisplay::drawButton(int x, int y, int w, int h, const char *label,
                              ButtonStyle style, bool pressed) noexcept {
    uint16_t fill = kColWhite;
    uint16_t border = kColBorder;
    uint16_t fg = kColInk;
    bool bold = false;
    switch (style) {
    case ButtonStyle::Primary:
        fill = pressed ? kColAccentDark : kColInk;
        border = fill;
        fg = kColWhite;
        bold = true;
        break;
    case ButtonStyle::Danger:
        fill = pressed ? kColDangerSoft : kColWhite;
        border = kColDanger;
        fg = kColDanger;
        bold = true;
        break;
    case ButtonStyle::Secondary:
    default:
        fill = pressed ? kColPressed : kColWhite;
        border = kColBorder;
        fg = kColInk;
        break;
    }
    drawRect(x, y, w, h, border, fill);
    if (label && label[0] != '\0') {
        const int ty = y + (h - 12) / 2 + (hasNonAscii(label) ? 0 : 1);
        if (bold) drawTextCenteredBold(x + 4, ty, w - 8, 12U, fg, label);
        else drawTextCentered(x + 4, ty, w - 8, 12U, fg, -1, label);
    }
}

void PrimeDisplay::drawConfirmDialog(const char *title, const char *body, const char *sub,
                                     const char *cancel_lbl, const char *ok_lbl,
                                     bool danger, int pressed_btn) noexcept {
    const ConfirmDialogLayout dl = ConfirmDialogLayout::make();
    resetClip();
    // Solid 2px hard architectural offset shadow (zero transparency)
    fillRect(dl.x + 2, dl.y + dl.h, dl.w, 2, kColBorder);
    fillRect(dl.x + dl.w, dl.y + 2, 2, dl.h, kColBorder);
    // Crisp flat card with neutral header band, zero indicator strip
    drawRect(dl.x, dl.y, dl.w, dl.h, danger ? kColDanger : kColInk, kColWhite);
    fillRect(dl.x + 1, dl.y + 1, dl.w - 2, 26, kColSurface);
    drawHLine(dl.x + 1, dl.x + dl.w - 2, dl.y + 27, kColBorder);
    drawTextClippedBold(dl.x + 12, dl.y + 8, dl.w - 24, 12U, danger ? kColDanger : kColInk, title ? title : "");

    if (body && body[0] != '\0') {
        drawTextCentered(dl.x + 12, dl.y + 39, dl.w - 24, 12U, kColInk, -1, body);
    }
    if (sub && sub[0] != '\0') {
        drawTextCentered(dl.x + 12, dl.y + 57, dl.w - 24, 12U, kColMuted, -1, sub);
    }

    drawButton(dl.cancel_x, dl.cancel_y, dl.cancel_w, dl.cancel_h,
               cancel_lbl ? cancel_lbl : "Cancel", ButtonStyle::Secondary, pressed_btn == 1);
    drawButton(dl.ok_x, dl.ok_y, dl.ok_w, dl.ok_h,
               ok_lbl ? ok_lbl : "OK", danger ? ButtonStyle::Danger : ButtonStyle::Primary,
               pressed_btn == 2);
}

void PrimeDisplay::drawToast(const char *msg) noexcept {
    if (!msg || msg[0] == '\0') return;
    resetClip();
    const int tw = measureTextPx(msg, 12U) + 20;
    const int cw = (tw < 96) ? 96 : ((tw > 304) ? 304 : tw);
    const int ch = 22;
    const int cx = (kW - cw) / 2;
    const int cy = kContentY + 6;
    drawRect(cx, cy, cw, ch, kColInk, kColInk);
    drawTextCentered(cx + 6, cy + 5, cw - 12, 12U, kColWhite, -1, msg);
}

void PrimeDisplay::drawScrollbar(int x, int y, int h, uint32_t total, uint32_t vis,
                                 uint32_t pos) noexcept {
    if (h <= 4 || total <= vis || vis == 0U) return;
    fillRect(x, y, 2, h, kColGrid);
    uint32_t thumb = static_cast<uint32_t>(h) * vis / total;
    if (thumb < 12U) thumb = 12U;
    if (thumb > static_cast<uint32_t>(h)) thumb = static_cast<uint32_t>(h);
    const uint32_t max_pos = total - vis;
    if (pos > max_pos) pos = max_pos;
    const uint32_t off = (max_pos > 0U) ? (pos * (static_cast<uint32_t>(h) - thumb) / max_pos) : 0U;
    fillRect(x, y + static_cast<int>(off), 2, static_cast<int>(thumb), kColBorderStrong);
}

uint16_t PrimeDisplay::pixelAt(int x, int y) const noexcept {
    uint16_t *fb = buf();
    if (!fb || x < 0 || x >= kW || y < 0 || y >= kH) return kColPaper;
    return fb[y * kW + x];
}

void PrimeDisplay::drawProgressBar(int x, int y, int w, int h, uint32_t pct) noexcept {
    if (w < 6 || h < 4) return;
    if (pct > 100U) pct = 100U;
    drawRect(x, y, w, h, kColBorder, kColSurface);
    const int inner_w = w - 2;
    const int fill_w = static_cast<int>((static_cast<uint32_t>(inner_w) * pct + 50U) / 100U);
    if (fill_w > 0) {
        const uint16_t col = (pct >= 85U) ? kColDanger : kColInk;
        fillRect(x + 1, y + 1, fill_w, h - 2, col);
    }
}

void PrimeDisplay::drawToggle(int x, int y, bool on, bool focused) noexcept {
    constexpr int w = 28;
    constexpr int h = 14;
    if (on) {
        drawRect(x, y, w, h, kColInk, kColInk);
        fillRect(x + w - 12, y + 2, 10, 10, kColWhite);
    } else {
        drawRect(x, y, w, h, focused ? kColInk : kColBorderStrong, kColPillBg);
        drawRect(x + 2, y + 2, 10, 10, kColBorderStrong, kColWhite);
    }
}

void PrimeDisplay::drawEmblem4bpp(int x, int y, int w, int h, const uint8_t *packed4bpp) noexcept {
    uint16_t *fb = buf();
    if (!fb || !packed4bpp || w <= 0 || h <= 0) return;
    const int stride = (w + 1) / 2;
    for (int row = 0; row < h; ++row) {
        const uint8_t *src = packed4bpp + row * stride;
        for (int col = 0; col < w; ++col) {
            const uint8_t byte = src[col >> 1];
            const uint8_t nib = (col & 1) ? static_cast<uint8_t>(byte & 0x0FU)
                                          : static_cast<uint8_t>(byte >> 4);
            if (nib != 0x0FU) {
                blendPixelRaw(fb, x + col, y + row, kColInk, static_cast<uint8_t>(15U - nib));
            }
        }
    }
    markDirty(x, y, x + w - 1, y + h - 1);
}

void PrimeDisplay::drawIndexedRgb565(int x, int y, int w, int h,
                                     const uint16_t *palette, uint16_t pal_len,
                                     const uint8_t *pixels, uint32_t scale256) noexcept {
    uint16_t *fb = buf();
    if (!fb || !palette || !pixels || w <= 0 || h <= 0 || pal_len == 0U || pal_len > 256U) return;
    uint16_t scaled[256];
    for (uint16_t i = 0U; i < pal_len; ++i) {
        scaled[i] = scaleRgb565(palette[i], scale256);
    }
    for (int row = 0; row < h; ++row) {
        const uint8_t *src = pixels + row * w;
        for (int col = 0; col < w; ++col) {
            const uint8_t idx = src[col];
            putPixelRaw(fb, x + col, y + row, scaled[(idx < pal_len) ? idx : 0U]);
        }
    }
    markDirty(x, y, x + w - 1, y + h - 1);
}

void PrimeDisplay::drawSoftkeyBar(const char *const labels[6], int active_idx,
                                  bool dim_others, int pressed_idx, int danger_idx) noexcept {
    resetClip();
    drawHLine(0, kW - 1, kSoftY, kColBorder);
    for (int i = 0; i < kSoftCount; ++i) {
        const int x0 = (i * kW) / kSoftCount;
        const int x1 = ((i + 1) * kW) / kSoftCount - 1;
        const int w = x1 - x0 + 1;
        const char *lbl = (labels && labels[i]) ? labels[i] : "";
        const bool is_empty = (lbl[0] == '\0');
        const bool is_active = (!is_empty && i == active_idx);
        const bool is_pressed = (!is_empty && i == pressed_idx);
        const bool is_danger = (!is_empty && i == danger_idx);

        // Clean solid flat cells, zero top indicator strip, coss ui monochrome active fill
        uint16_t bg = is_empty ? kColPaper : kColWhite;
        uint16_t fg = dim_others ? kColMuted : kColInk;
        if (is_danger) {
            bg = (is_pressed || is_active) ? kColDangerSoft : kColWhite;
            fg = kColDanger;
        } else if (is_active) {
            bg = is_pressed ? kColAccentDark : kColInk;
            fg = kColWhite;
        } else if (is_pressed) {
            bg = kColPressed;
            fg = kColInk;
        }
        fillRect(x0, kSoftY + 1, w, kSoftH - 1, bg);

        if (i + 1 < kSoftCount) {
            drawVLine(x1, kSoftY + 1, kH - 1, kColGrid);
        }

        if (!is_empty) {
            const int ty = kSoftY + (kSoftH - 12) / 2 + (hasNonAscii(lbl) ? 0 : 1);
            if (is_active || is_danger) {
                drawTextCenteredBold(x0 + 1, ty, w - 2, 12U, fg, lbl);
            } else {
                drawTextCentered(x0 + 1, ty, w - 2, 12U, fg, -1, lbl);
            }
        }
    }
}

void PrimeDisplay::drawModalCard(const char *title, const char *body,
                                 const char *hint, bool flush_now,
                                 bool content_only) noexcept {
    const int cw = 268;
    const int ch = hint ? 112 : 90;
    const int cx = (kW - cw) / 2;
    const int cy = content_only ? (kContentY + (kContentH - ch) / 2) : ((kH - ch) / 2);
    resetClip();
    // Solid 2px hard offset shadow, zero transparency, zero top colored bar
    fillRect(cx + 2, cy + ch, cw, 2, kColBorder);
    fillRect(cx + cw, cy + 2, 2, ch, kColBorder);
    drawRect(cx, cy, cw, ch, kColInk, kColWhite);
    fillRect(cx + 1, cy + 1, cw - 2, 28, kColSurface);
    drawHLine(cx + 1, cx + cw - 2, cy + 29, kColBorder);
    drawTextCenteredBold(cx + 12, cy + 8, cw - 24, 16U, kColInk, title ? title : "");
    drawTextCentered(cx + 12, cy + 44, cw - 24, 12U, kColText, -1, body ? body : "");
    if (hint && hint[0] != '\0') {
        drawHLine(cx + 12, cx + cw - 13, cy + ch - 28, kColGrid);
        drawTextCentered(cx + 10, cy + ch - 20, cw - 20, 12U, kColMuted, -1, hint);
    }
    if (flush_now) flush();
}

int PrimeDisplay::hitTestSoftkey(int x, int y) noexcept {
    if (y < kSoftY || y >= kH || x < 0 || x >= kW) return -1;
    int idx = (x * kSoftCount) / kW;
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
