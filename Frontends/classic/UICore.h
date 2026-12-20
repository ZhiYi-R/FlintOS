/**
 * @file Core/ui/UICore.h
 * @brief Gray4bpp / Mono1bpp framebuffer renderer (with 12x12 AA and 16x16 CJK), modal, and terminal.
 */

#pragma once

#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "UI_Config.h"
#include "cjk_font.h"

#include "pal/compiler.hpp"
#include "pal/display.hpp"
extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char orp_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];

#ifdef __cplusplus

typedef struct UI_Rect {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} UI_Rect;

template <flint::pal::DisplaySpec Spec>
class UI_DisplayBase {
private:
    static_assert(Spec.format == flint::pal::PixelFormat::Mono1bpp ||
                      Spec.format == flint::pal::PixelFormat::Gray4bpp,
                  "UI_DisplayBase supports Mono1bpp and Gray4bpp");
    static constexpr bool kIsMono1 = (Spec.format == flint::pal::PixelFormat::Mono1bpp);

    uint8_t *disp_buf;
    uint8_t *ext_buf;
    bool owns_buf;
    int disp_w, disp_h, disp_stride;
    int batch_depth;
    int dirty_x0, dirty_y0, dirty_x1, dirty_y1;
    int clip_x0, clip_y0, clip_x1, clip_y1;
    void (*drawf)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

    uint8_t *acquire_buf() const {
        return (ext_buf != NULL) ? ext_buf : flint::pal::display::framebuffer();
    }

    static inline constexpr uint8_t pack_fill_byte(uint8_t c) noexcept {
        if constexpr (kIsMono1) {
            return (c >= 128U) ? 0xFFU : 0x00U;
        } else {
            const uint8_t nib = static_cast<uint8_t>(c >> 4);
            return static_cast<uint8_t>((nib << 4) | nib);
        }
    }

    static inline constexpr int calc_stride(int width) noexcept {
        if constexpr (kIsMono1) {
            return (width + 7) >> 3;
        } else {
            return (width + 1) >> 1;
        }
    }

    // newlib-nano on ARM926 copies and fills one byte at a time. Stay
    // inside the framebuffer, peel to word alignment and leave both ends
    // byte-exact. may_alias permits word views of the shared byte array.
    typedef uint32_t PixelWord __attribute__((__may_alias__));
    static void fillPacked(uint8_t *p, size_t n, uint8_t pair) {
        if (n >= 16) {
            while (reinterpret_cast<uintptr_t>(p) & 3U) { *p++ = pair; --n; }
            const PixelWord colour = pair * UINT32_C(0x01010101);
            while (n >= 16) {
                PixelWord *q = reinterpret_cast<PixelWord *>(p);
                q[0] = q[1] = q[2] = q[3] = colour;
                p += 16;
                n -= 16;
            }
        }
        if (n) memset(p, pair, n);
    }

    inline void buf_set(int x, int y, uint8_t c) {
        if (disp_buf != NULL &&
            x >= clip_x0 && y >= clip_y0 &&
            x <= clip_x1 && y <= clip_y1) {
            if constexpr (kIsMono1) {
                uint8_t &b = this->disp_buf[(x >> 3) + y * this->disp_stride];
                const uint8_t bit = static_cast<uint8_t>(0x80U >> (x & 7));
                if (c >= 128U) {
                    b = static_cast<uint8_t>(b | bit);
                } else {
                    b = static_cast<uint8_t>(b & ~bit);
                }
            } else {
                uint8_t nib = static_cast<uint8_t>(c >> 4);
                uint8_t &b = this->disp_buf[(x >> 1) + y * this->disp_stride];
                if (x & 1) {
                    b = static_cast<uint8_t>((b & 0xF0U) | nib);
                } else {
                    b = static_cast<uint8_t>((b & 0x0FU) | (nib << 4));
                }
            }
        }
    }

    inline void hline_raw(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL || y < clip_y0 || y > clip_y1) {
            return;
        }
        if (x0 > x1) {
            int t = x0; x0 = x1; x1 = t;
        }
        if (x1 < clip_x0 || x0 > clip_x1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        uint8_t *row = &disp_buf[y * disp_stride];
        if constexpr (kIsMono1) {
            const uint8_t fill = pack_fill_byte(c);
            int b0 = x0 >> 3;
            int b1 = x1 >> 3;
            const uint8_t left_mask = static_cast<uint8_t>(0xFFU >> (x0 & 7));
            const uint8_t right_mask = static_cast<uint8_t>(0xFFU << (7 - (x1 & 7)));
            if (b0 == b1) {
                const uint8_t mask = static_cast<uint8_t>(left_mask & right_mask);
                row[b0] = static_cast<uint8_t>((row[b0] & ~mask) | (fill & mask));
                return;
            }
            row[b0] = static_cast<uint8_t>((row[b0] & ~left_mask) | (fill & left_mask));
            const int mid = b1 - b0 - 1;
            if (mid > 0) {
                if (mid < 4) {
                    for (int i = b0 + 1; i < b1; ++i) row[i] = fill;
                } else {
                    fillPacked(&row[b0 + 1], static_cast<size_t>(mid), fill);
                }
            }
            row[b1] = static_cast<uint8_t>((row[b1] & ~right_mask) | (fill & right_mask));
            return;
        }
        uint8_t nib = static_cast<uint8_t>(c >> 4);
        if (x0 & 1) {
            row[x0 >> 1] = static_cast<uint8_t>((row[x0 >> 1] & 0xF0U) | nib);
            x0++;
            if (x0 > x1) return;
        }
        if ((x1 & 1) == 0) {
            row[x1 >> 1] = static_cast<uint8_t>((row[x1 >> 1] & 0x0FU) | (nib << 4));
            x1--;
            if (x0 > x1) return;
        }
        int b0 = x0 >> 1;
        int b1 = x1 >> 1;
        const uint8_t pair = static_cast<uint8_t>((nib << 4) | nib);
        if (b1 - b0 < 4) {
            while (b0 <= b1) row[b0++] = pair;
        } else {
            fillPacked(&row[b0], static_cast<size_t>(b1 - b0 + 1), pair);
        }
    }

    __attribute__((noinline))
    void vline_raw(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL || x < clip_x0 || x > clip_x1) {
            return;
        }
        if (y0 > y1) {
            int t = y0; y0 = y1; y1 = t;
        }
        if (y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        if (y0 > y1) return;
        if constexpr (kIsMono1) {
            const uint8_t bit = static_cast<uint8_t>(0x80U >> (x & 7));
            uint8_t *p = &disp_buf[(x >> 3) + y0 * disp_stride];
            for (int y = y0;; ++y) {
                if (c >= 128U) {
                    *p = static_cast<uint8_t>(*p | bit);
                } else {
                    *p = static_cast<uint8_t>(*p & ~bit);
                }
                if (y == y1) break;
                p += disp_stride;
            }
            return;
        }
        uint8_t nib = static_cast<uint8_t>(c >> 4);
        int bx = x >> 1;
        uint8_t *p = &disp_buf[bx + y0 * disp_stride];
        uint8_t mask = (x & 1) ? 0xF0 : 0x0F;
        uint8_t ink = (x & 1) ? nib : static_cast<uint8_t>(nib << 4);
        for (int y = y0;; ++y) {
            *p = static_cast<uint8_t>((*p & mask) | ink);
            if (y == y1) break;
            p += disp_stride;
        }
    }

    struct TextMasks {
        PixelWord rows[2][64];
        constexpr TextMasks() : rows{} {
            for (int odd = 0; odd < 2; ++odd)
                for (int k = 1; k < 64; ++k)
                    for (int j = 0; j < 6; ++j) if (k & (32 >> j))
                        rows[odd][k] |= 15U << (((j + odd) ^ 1) * 4);
        }
    };

    FLINT_HOT_ARM
    int drawText6(int x, int y, int h, uint8_t fg, const char *s, int limit) {
        static constexpr TextMasks masks;
        const PixelWord *table = masks.rows[x & 1];
        const PixelWord ink = pack_fill_byte(fg) * UINT32_C(0x01010101);
        const unsigned shift = (x & 6) * 4, back = 31 - shift;
        const uint8_t *font = h == 8 ? VGA_Ascii_5x8 : orp_Ascii_6x12;
        const uint8_t *p = reinterpret_cast<const uint8_t *>(s);
        int n = 0;
        while (n <= limit - 2 && x + 6 * n <= clip_x1 - 23) {
            /* Stop before control bytes or UTF-8 non-ASCII lead bytes (>126). */
            if (p[0] < 32 || p[0] > 126 || p[1] < 32 || p[1] > 126) break;
            const int take = (n + 2 == limit || p[2] < 32 || p[2] > 126) ? 2 :
                             ((n + 3 == limit || p[3] < 32 || p[3] > 126) ? 3 : 4);
            static constexpr uint8_t blank[12] = {};
            auto glyph = [=](unsigned ch) { return font + (ch - 32) * h; };
            const uint8_t *a = glyph(p[0]), *b = glyph(p[1]);
            const uint8_t *c = take > 2 ? glyph(p[2]) : blank;
            const uint8_t *d = take > 3 ? glyph(p[3]) : blank;
            const int start = ((x + 6 * n) >> 3) * 4;
            uint8_t *row = disp_buf + y * disp_stride + start;
            for (int i = 0; i < h; ++i) {
                const PixelWord ma = table[a[i] >> 2], mb = table[b[i] >> 2];
                const PixelWord mc = table[c[i] >> 2], md = table[d[i] >> 2];
                const PixelWord w0 = ma | (mb << 24);
                const PixelWord w1 = (mb >> 8) | (mc << 16);
                const PixelWord w2 = (mc >> 16) | (md << 8);
                PixelWord *q = reinterpret_cast<PixelWord *>(row);
                q[0] ^= (q[0] ^ ink) & (w0 << shift);
                q[1] ^= (q[1] ^ ink) & ((w1 << shift) | ((w0 >> 1) >> back));
                q[2] ^= (q[2] ^ ink) & ((w2 << shift) | ((w1 >> 1) >> back));
                if (x & 7) q[3] ^= (q[3] ^ ink) & (((md >> 24) << shift) | ((w2 >> 1) >> back));
                if (i + 1 < h) row += disp_stride;
            }
            n += take;
            if (take != 4) break;
            p += 4;
        }
        return n;
    }

    int draw_char_cjk(int x0, int y0, uint32_t cp, uint8_t fontSize, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return 0;
        const int ascii_adv = (fontSize == 16U) ? 8 : 6;
        if (fontSize == 16U) {
            const uint8_t *g16 = cjkfont::glyph(cp);
            if (g16 == NULL) {
                draw_char_ascii(x0, y0, '?', 16, fg, bg);
                return ascii_adv;
            }
            if (x0 <= clip_x1 && y0 <= clip_y1 && x0 >= clip_x0 - 15 && y0 >= clip_y0 - 15) {
                for (int row = 0; row < 16; ++row) {
                    uint16_t bits = static_cast<uint16_t>((g16[row * 2] << 8) | g16[row * 2 + 1]);
                    for (int col = 0; col < 16; ++col) {
                        if ((bits << col) & 0x8000U) {
                            buf_set(x0 + col, y0 + row, fg);
                        } else if (bg != -1) {
                            buf_set(x0 + col, y0 + row, static_cast<uint8_t>(bg));
                        }
                    }
                }
                mark_dirty(x0, y0, x0 + 15, y0 + 15);
            }
            return 16;
        }

        const uint8_t *g12 = cjkfont::glyph12(cp);
        if (g12 == NULL) {
            draw_char_ascii(x0, y0, '?', fontSize, fg, bg);
            return ascii_adv;
        }
        if (x0 <= clip_x1 && y0 <= clip_y1 && x0 >= clip_x0 - 11 && y0 >= clip_y0 - 11) {
            const uint8_t fg_nib = static_cast<uint8_t>(fg >> 4);
            const uint8_t bg_nib_fixed = (bg != -1) ? static_cast<uint8_t>(static_cast<uint8_t>(bg) >> 4) : 0U;
            for (int row = 0; row < 12; ++row) {
                const uint8_t *grow = g12 + row * 6;
                for (int col = 0; col < 12; ++col) {
                    uint8_t packed = grow[col >> 1];
                    uint8_t a = (col & 1) ? static_cast<uint8_t>(packed & 0x0FU)
                                          : static_cast<uint8_t>(packed >> 4);
                    if constexpr (kIsMono1) {
                        if (a >= 8U) {
                            buf_set(x0 + col, y0 + row, fg);
                        } else if (bg != -1) {
                            buf_set(x0 + col, y0 + row, static_cast<uint8_t>(bg));
                        }
                    } else if (a == 0U) {
                        if (bg != -1) {
                            buf_set(x0 + col, y0 + row, static_cast<uint8_t>(bg));
                        }
                    } else if (a == 15U) {
                        buf_set(x0 + col, y0 + row, fg);
                    } else {
                        uint8_t base_nib = (bg != -1)
                            ? bg_nib_fixed
                            : static_cast<uint8_t>(pixelAt(x0 + col, y0 + row) >> 4);
                        uint8_t out_nib = static_cast<uint8_t>(
                            (static_cast<unsigned>(base_nib) * (15U - a) +
                             static_cast<unsigned>(fg_nib) * a + 7U) / 15U);
                        buf_set(x0 + col, y0 + row, static_cast<uint8_t>(out_nib * 17U));
                    }
                }
            }
            mark_dirty(x0, y0, x0 + 11, y0 + 11);
        }
        return 12;
    }

    void textSpan(int x, int y, int adv, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s, int byteLimit) {
        int i = 0;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        if constexpr (!kIsMono1) {
            if (bg == -1 && (fontSize == 8 || fontSize == 12) && x >= clip_x0 && x <= clip_x1 - 23 &&
                y >= clip_y0 && y <= clip_y1 - fontSize + 1 && !(disp_w & 7) &&
                !(reinterpret_cast<uintptr_t>(disp_buf) & 3U) &&
                byteLimit >= 2 && s[0] && s[1]) {
                i = drawText6(x, y, fontSize, fg, s, byteLimit);
                if (i) mark_dirty(x, y, x + 6 * i - 1, y + fontSize - 1);
                x += 6 * i;
            }
        }
#endif
        const char *p = s + i;
        const char *end = (byteLimit == INT32_MAX) ? NULL : (s + byteLimit);
        while ((end == NULL || p < end) && *p != '\0' && x <= clip_x1) {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (ch < 0x80U) {
                draw_char_ascii(x, y, ch > 0x7EU ? '?' : static_cast<char>(ch), fontSize, fg, bg);
                x += adv;
                ++p;
            } else {
                const char *prev = p;
                uint32_t cp = cjkfont::utf8_next(p);
                if (end != NULL && p > end) {
                    (void)prev;
                    break;
                }
                x += draw_char_cjk(x, y, cp, fontSize, fg, bg);
            }
        }
    }

    inline void flush_rect(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || drawf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < 0 || x0 >= disp_w || y1 < 0 || y0 >= disp_h) {
            return;
        }
        if (x0 < 0) x0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= disp_h) y1 = disp_h - 1;
        if constexpr (Spec.flush_x_align > 1U) {
            constexpr int kAlign = static_cast<int>(Spec.flush_x_align);
            x0 = (x0 / kAlign) * kAlign;
        }
        this->drawf(this->disp_buf, static_cast<uint32_t>(x0), static_cast<uint32_t>(y0),
                    static_cast<uint32_t>(x1), static_cast<uint32_t>(y1));
    }

public:
    UI_DisplayBase(int display_width, int display_height,
                   void (*drawf_cb)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1),
                   uint8_t *external_buf = NULL)
        : disp_buf(NULL), ext_buf(external_buf), owns_buf(false),
          disp_w(display_width), disp_h(display_height),
          disp_stride(calc_stride(display_width)),
          batch_depth(0),
          dirty_x0(display_width), dirty_y0(display_height),
          dirty_x1(-1), dirty_y1(-1),
          clip_x0(0), clip_y0(0),
          clip_x1(display_width > 0 ? display_width - 1 : 0),
          clip_y1(display_height > 0 ? display_height - 1 : 0),
          drawf(drawf_cb) {
        if (display_width > 0 && display_height > 0) {
            this->disp_buf = acquire_buf();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_fill_byte(Spec.palette.white),
                       static_cast<size_t>(this->disp_stride) * static_cast<size_t>(display_height));
            }
        }
    }

    int width() const { return disp_w; }
    int height() const { return disp_h; }
    bool hasBuffer() const { return disp_buf != NULL; }

    static bool hasNonAscii(const char *s) {
        if (s == NULL) return false;
        while (*s != '\0') {
            if (static_cast<unsigned char>(*s) >= 0x80U) return true;
            ++s;
        }
        return false;
    }

    void setClip(int x0, int y0, int x1, int y1) {
        if (disp_w <= 0 || disp_h <= 0) return;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y1 >= disp_h) y1 = disp_h - 1;
        clip_x0 = x0;
        clip_y0 = y0;
        clip_x1 = x1;
        clip_y1 = y1;
    }

    void resetClip() {
        clip_x0 = 0;
        clip_y0 = 0;
        clip_x1 = (disp_w > 0) ? (disp_w - 1) : 0;
        clip_y1 = (disp_h > 0) ? (disp_h - 1) : 0;
    }

    void beginFrame() {
        if (batch_depth == 0) {
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
        }
        batch_depth++;
    }

    void endFrame() {
        if (batch_depth <= 0) {
            batch_depth = 0;
            return;
        }
        batch_depth--;
        if (batch_depth == 0 && dirty_x0 <= dirty_x1 && dirty_y0 <= dirty_y1) {
            int x0 = dirty_x0;
            int y0 = dirty_y0;
            int x1 = dirty_x1;
            int y1 = dirty_y1;
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < clip_x0 || x0 > clip_x1 || y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        if (x0 > x1 || y0 > y1) return;
        if (batch_depth > 0) {
            if (x0 < dirty_x0) dirty_x0 = x0;
            if (x1 > dirty_x1) dirty_x1 = x1;
            if (y0 < dirty_y0) dirty_y0 = y0;
            if (y1 > dirty_y1) dirty_y1 = y1;
        } else {
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int y0, int y1) {
        mark_dirty(clip_x0, y0, clip_x1, y1);
    }

    void emergencyBuffer() {
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf != NULL) {
            return;
        }
        disp_buf = acquire_buf();
        owns_buf = false;
    }

    void releaseBuffer() {
        if (disp_buf != NULL && owns_buf) {
            free(disp_buf);
        }
        disp_buf = NULL;
        owns_buf = false;
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
    }

    void restoreBuffer() {
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf == NULL && disp_w > 0 && disp_h > 0) {
            this->disp_buf = acquire_buf();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_fill_byte(Spec.palette.white),
                       static_cast<size_t>(this->disp_stride) * static_cast<size_t>(disp_h));
            }
        }
    }

    void clear(uint8_t c = Spec.palette.white) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) return;
        fillPacked(disp_buf, static_cast<size_t>(disp_stride) * disp_h, pack_fill_byte(c));
        mark_dirty(0, 0, disp_w - 1, disp_h - 1);
    }

    bool moveScanlines(int src, int dst, int rows) {
        if (!disp_buf || rows <= 0 || rows > disp_h || disp_stride <= 0 ||
            clip_x0 != 0 || clip_x1 != disp_w - 1 ||
            src < clip_y0 || dst < clip_y0 || src > clip_y1 - rows + 1 || dst > clip_y1 - rows + 1)
            return false;
        if (src == dst) return true;
        uint8_t *to = disp_buf + static_cast<size_t>(dst) * disp_stride;
        const uint8_t *from = disp_buf + static_cast<size_t>(src) * disp_stride;
        const size_t bytes = static_cast<size_t>(rows) * disp_stride;
        if ((disp_stride & 15) == 0 && (reinterpret_cast<uintptr_t>(disp_buf) & 3U) == 0) {
            const int offset = dst < src ? 16 : -16;
            if (offset < 0) { from += bytes - 16; to += bytes - 16; }
            for (size_t left = bytes; ; left -= 16) {
                const PixelWord *r = reinterpret_cast<const PixelWord *>(from);
                PixelWord *w = reinterpret_cast<PixelWord *>(to);
                w[0] = r[0]; w[1] = r[1]; w[2] = r[2]; w[3] = r[3];
                if (left == 16) break;
                to += offset;
                from += offset;
            }
        } else {
            memmove(to, from, bytes);
        }
        mark_dirty(dst, dst + rows - 1);
        return true;
    }

    uint8_t pixelAt(int x, int y) const {
        if (!disp_buf || static_cast<unsigned>(x) >= static_cast<unsigned>(disp_w) ||
            static_cast<unsigned>(y) >= static_cast<unsigned>(disp_h))
            return Spec.palette.white;
        if constexpr (kIsMono1) {
            const uint8_t byte = disp_buf[y * disp_stride + (x >> 3)];
            return (byte & (0x80U >> (x & 7))) ? 255U : 0U;
        } else {
            const uint8_t pair = disp_buf[y * disp_stride + (x >> 1)];
            return static_cast<uint8_t>(((x & 1) ? (pair & 15U) : (pair >> 4)) * 17U);
        }
    }

    void draw_point(uint32_t x, uint32_t y, uint8_t c) {
        if (disp_buf == NULL) return;
        buf_set(static_cast<int>(x), static_cast<int>(y), c);
        mark_dirty(static_cast<int>(x), static_cast<int>(y), static_cast<int>(x), static_cast<int>(y));
    }

    void draw_hline(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL) return;
        hline_raw(x0, x1, y, c);
        mark_dirty(x0, y, x1, y);
    }

    void draw_vline(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL) return;
        vline_raw(x, y0, y1, c);
        mark_dirty(x, y0, x, y1);
    }

private:
    void line_raw(int x0, int y0, int x1, int y1, uint8_t c) {
        int dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
        int dy = (y1 >= y0) ? (y1 - y0) : (y0 - y1);
        int sx = (x0 < x1) ? 1 : -1;
        int sy = (y0 < y1) ? 1 : -1;
        int err = dx - dy;

        for (;;) {
            buf_set(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dx) {
                err += dx;
                y0 += sy;
            }
        }
    }

public:
    void draw_line(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, uint8_t c) {
        if (disp_buf == NULL) return;
        line_raw(static_cast<int>(ux0), static_cast<int>(uy0),
                 static_cast<int>(ux1), static_cast<int>(uy1), c);
        mark_dirty(static_cast<int>(ux0), static_cast<int>(uy0),
                   static_cast<int>(ux1), static_cast<int>(uy1));
    }

    class RasterBatch {
        UI_DisplayBase &d;
    public:
        explicit RasterBatch(UI_DisplayBase &display) : d(display) {
            d.beginFrame();
            d.mark_dirty(d.clip_x0, d.clip_y0, d.clip_x1, d.clip_y1);
        }
        RasterBatch(const RasterBatch &) = delete;
        RasterBatch &operator=(const RasterBatch &) = delete;
        ~RasterBatch() { d.endFrame(); }

        FLINT_HOT_ARM_NODIST
        void span(int x0, int x1, int y, uint8_t c) {
            if (!d.disp_buf || y < d.clip_y0 || y > d.clip_y1) return;
            if constexpr (kIsMono1) {
                d.hline_raw(x0, x1, y, c);
                return;
            }
            if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
            if (x0 < d.clip_x0) x0 = d.clip_x0;
            if (x1 > d.clip_x1) x1 = d.clip_x1;
            if (x0 > x1) return;
            uint8_t *row = d.disp_buf + y * d.disp_stride;
            const uint8_t pair = pack_fill_byte(c);
            const unsigned keepL = x0 & 1 ? 0xf0 : 0;
            const unsigned keepR = x1 & 1 ? 0 : 0x0f;
            uint8_t *p = row + (x0 >> 1), *end = row + (x1 >> 1);
            if (p == end) {
                const unsigned keep = keepL | keepR;
                *p = static_cast<uint8_t>((*p & keep) | (pair & ~keep));
                return;
            }
            *p = static_cast<uint8_t>((*p & keepL) | (pair & ~keepL));
            while (++p < end) *p = pair;
            *end = static_cast<uint8_t>((*end & keepR) | (pair & ~keepR));
        }

        FLINT_HOT_ARM
        void edge(int x0, int y0, int x1, int y1, uint8_t c) {
            if (!d.disp_buf) return;
            if constexpr (kIsMono1) {
                d.line_raw(x0, y0, x1, y1, c);
                return;
            }
            if (x0 < d.clip_x0 || x0 > d.clip_x1 || x1 < d.clip_x0 || x1 > d.clip_x1 ||
                y0 < d.clip_y0 || y0 > d.clip_y1 || y1 < d.clip_y0 || y1 > d.clip_y1) {
                d.line_raw(x0, y0, x1, y1, c);
                return;
            }
            const int dx = x0 < x1 ? x1 - x0 : x0 - x1;
            const int dy = y0 < y1 ? y1 - y0 : y0 - y1;
            const int sx = x0 < x1 ? 1 : -1;
            const int sy = y0 < y1 ? d.disp_stride : -d.disp_stride;
            const uint8_t pair = pack_fill_byte(c);
            uint8_t *row = d.disp_buf + y0 * d.disp_stride;
            if (dx >= dy) {
                int err = dx / 2;
                for (int left = dx; ; --left) {
                    const unsigned keep = x0 & 1 ? 0xf0 : 0x0f;
                    uint8_t &b = row[x0 >> 1];
                    b = static_cast<uint8_t>((b & keep) | (pair & ~keep));
                    if (!left) break;
                    x0 += sx;
                    err -= dy;
                    if (err < 0) { err += dx; row += sy; }
                }
            } else {
                int err = dy / 2;
                for (int left = dy; ; --left) {
                    const unsigned keep = x0 & 1 ? 0xf0 : 0x0f;
                    uint8_t &b = row[x0 >> 1];
                    b = static_cast<uint8_t>((b & keep) | (pair & ~keep));
                    if (!left) break;
                    row += sy;
                    err -= dx;
                    if (err < 0) { err += dy; x0 += sx; }
                }
            }
        }
    };

    void draw_box(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL) return;
        int x0 = static_cast<int>(ux0), y0 = static_cast<int>(uy0);
        int x1 = static_cast<int>(ux1), y1 = static_cast<int>(uy1);
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }

        int cx0 = (x0 < clip_x0) ? clip_x0 : x0;
        int cy0 = (y0 < clip_y0) ? clip_y0 : y0;
        int cx1 = (x1 > clip_x1) ? clip_x1 : x1;
        int cy1 = (y1 > clip_y1) ? clip_y1 : y1;
        if (cx0 > cx1 || cy0 > cy1) return;

        if (fillColor != -1) {
            for (int y = cy0; y <= cy1; y++) {
                hline_raw(cx0, cx1, y, static_cast<uint8_t>(fillColor));
            }
        }
        if (borderColor != -1) {
            hline_raw(x0, x1, y0, static_cast<uint8_t>(borderColor));
            hline_raw(x0, x1, y1, static_cast<uint8_t>(borderColor));
            vline_raw(x0, y0, y1, static_cast<uint8_t>(borderColor));
            vline_raw(x1, y0, y1, static_cast<uint8_t>(borderColor));
        }
        mark_dirty(cx0, cy0, cx1, cy1);
    }

    void draw_rect(int x, int y, int w, int h, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL || w <= 0 || h <= 0) return;
        draw_box(static_cast<uint32_t>(x), static_cast<uint32_t>(y),
                 static_cast<uint32_t>(x + w - 1), static_cast<uint32_t>(y + h - 1),
                 borderColor, fillColor);
    }

    FLINT_HOT_ARM_NODIST
    void fillBand(int x, int y, int w, int h, uint8_t c) {
        if (!disp_buf || w <= 0 || h <= 0) return;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        if constexpr (!kIsMono1) {
            if (w >= 16 && x >= clip_x0 && y >= clip_y0 && w <= clip_x1 - x + 1 && h <= clip_y1 - y + 1 &&
                !(disp_w & 7) && !(reinterpret_cast<uintptr_t>(disp_buf) & 3U)) {
                uint8_t *row = disp_buf + y * disp_stride;
                const uint8_t pair = pack_fill_byte(c);
                if (x == 0 && w == disp_w) {
                    fillPacked(row, static_cast<size_t>(h) * disp_stride, pair);
                } else {
                    static constexpr PixelWord prefix[9] = {
                        0, 0xf0, 0xff, 0xf0ff, 0xffff, 0xf0ffff, 0xffffff, 0xf0ffffff, 0xffffffff};
                    const PixelWord ink = pair * UINT32_C(0x01010101);
                    const PixelWord a = ~prefix[x & 7], b = prefix[((x + w - 1) & 7) + 1];
                    const int first = x >> 3, last = ((x + w - 1) >> 3) - first;
                    for (int j = 0; j < h; ++j) {
                        PixelWord *p = reinterpret_cast<PixelWord *>(row) + first;
                        p[0] ^= (p[0] ^ ink) & a;
                        int i = 1;
                        for (; i + 7 < last; i += 8) {
                            p[i] = p[i + 1] = p[i + 2] = p[i + 3] = ink;
                            p[i + 4] = p[i + 5] = p[i + 6] = p[i + 7] = ink;
                        }
                        for (; i < last; ++i) p[i] = ink;
                        p[last] ^= (p[last] ^ ink) & b;
                        if (j + 1 < h) row += disp_stride;
                    }
                }
                mark_dirty(x, y, x + w - 1, y + h - 1);
                return;
            }
        }
#endif
        draw_rect(x, y, w, h, -1, c);
    }

    void draw_round_rect(int x, int y, int w, int h, int16_t border, int16_t fill) {
        if (disp_buf == NULL || w <= 0 || h <= 0) return;
        if (w < 3 || h < 3) {
            draw_rect(x, y, w, h, border, fill);
            return;
        }
        int x0 = x;
        int y0 = y;
        int x1 = x + w - 1;
        int y1 = y + h - 1;

        if (fill != -1) {
            hline_raw(x0 + 1, x1 - 1, y0, static_cast<uint8_t>(fill));
            for (int yy = y0 + 1; yy <= y1 - 1; yy++) {
                hline_raw(x0, x1, yy, static_cast<uint8_t>(fill));
            }
            hline_raw(x0 + 1, x1 - 1, y1, static_cast<uint8_t>(fill));
        }
        if (border != -1) {
            hline_raw(x0 + 1, x1 - 1, y0, static_cast<uint8_t>(border));
            hline_raw(x0 + 1, x1 - 1, y1, static_cast<uint8_t>(border));
            vline_raw(x0, y0 + 1, y1 - 1, static_cast<uint8_t>(border));
            vline_raw(x1, y0 + 1, y1 - 1, static_cast<uint8_t>(border));
        }
        mark_dirty(x0, y0, x1, y1);
    }

    void draw_progress_bar(int x, int y, int w, int h, uint32_t pct) {
        if (disp_buf == NULL || w < 4 || h < 3) return;
        if (pct > 100U) pct = 100U;
        beginFrame();
        draw_round_rect(x, y, w, h, Spec.palette.border, Spec.palette.surface);
        int pad = (h >= 6) ? 2 : 1;
        int iw = w - pad * 2;
        int ih = h - pad * 2;
        if (iw > 0 && ih > 0 && pct > 0U) {
            int fw = static_cast<int>((static_cast<uint32_t>(iw) * pct) / 100U);
            if (fw == 0) fw = 1;
            draw_rect(x + pad, y + pad, fw, ih, -1, Spec.palette.focus_bg);
        }
        endFrame();
    }

    void draw_toggle(int x, int y, bool on, bool focused) {
        if (disp_buf == NULL) return;
        const int w = 22;
        const int h = 11;
        beginFrame();
        uint8_t track_fill, track_border, knob_col;
        if (focused) {
            if (on) {
                track_fill = Spec.palette.white;
                track_border = Spec.palette.white;
                knob_col = Spec.palette.ink;
            } else {
                track_fill = Spec.palette.ink;
                if constexpr (kIsMono1) {
                    track_border = Spec.palette.white;
                    knob_col = Spec.palette.white;
                } else {
                    track_border = Spec.palette.border;
                    knob_col = Spec.palette.border;
                }
            }
        } else {
            if (on) {
                track_fill = Spec.palette.ink;
                track_border = Spec.palette.ink;
                knob_col = Spec.palette.white;
            } else {
                track_fill = Spec.palette.surface;
                track_border = Spec.palette.muted;
                knob_col = Spec.palette.muted;
            }
        }
        draw_round_rect(x, y, w, h, track_border, track_fill);
        int kx = on ? (x + w - 9) : (x + 2);
        draw_round_rect(kx, y + 2, 7, 7, -1, knob_col);
        endFrame();
    }

    void draw_scrollbar(int x, int y, int h, uint32_t total, uint32_t visible, uint32_t offset) {
        if (disp_buf == NULL || h < 6 || visible == 0U || total <= visible) {
            return;
        }
        beginFrame();
        if constexpr (kIsMono1) {
            for (int yy = y; yy <= y + h - 1; yy += 2) {
                buf_set(x + 1, yy, Spec.palette.border);
            }
        } else {
            vline_raw(x + 1, y, y + h - 1, Spec.palette.pill_bg);
        }
        int thumb_h = static_cast<int>((static_cast<uint64_t>(h) * static_cast<uint64_t>(visible)) / static_cast<uint64_t>(total));
        if (thumb_h < 6) thumb_h = 6;
        if (thumb_h > h) thumb_h = h;
        uint32_t max_off = total - visible;
        if (offset > max_off) offset = max_off;
        int thumb_y = y;
        if (max_off > 0U && h > thumb_h) {
            thumb_y = y + static_cast<int>((static_cast<uint64_t>(h - thumb_h) * static_cast<uint64_t>(offset)) / static_cast<uint64_t>(max_off));
        }
        draw_rect(x, thumb_y, 3, thumb_h, -1, Spec.palette.muted);
        mark_dirty(x, y, x + 2, y + h - 1);
        endFrame();
    }

    void draw_bmp(const char *src, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h) {
        if (disp_buf == NULL || src == NULL || w == 0U || h == 0U) return;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                buf_set(static_cast<int>(x0 + x), static_cast<int>(y0 + y), static_cast<uint8_t>(src[x + y * w]));
            }
        }
        mark_dirty(static_cast<int>(x0), static_cast<int>(y0),
                   static_cast<int>(x0 + w - 1U), static_cast<int>(y0 + h - 1U));
    }

    FLINT_HOT_ARM
    bool updateLabel8(int x, int y, const char *before, const char *after) {
        if constexpr (kIsMono1) {
            (void)x; (void)y; (void)before; (void)after;
            return false;
        } else {
        if (!disp_buf || !before || !after || (x & 1) || x < clip_x0 || x > clip_x1 ||
            y < clip_y0 || y > clip_y1 - 7) return false;
        size_t start = 0;
        while (before[start] && before[start] == after[start]) ++start;
        const size_t was = start + strlen(before + start), now = start + strlen(after + start);
        const size_t n = was > now ? was : now;
        if (n > static_cast<size_t>((clip_x1 - x + 1) / 6)) return false;
        constexpr unsigned ink = Spec.palette.ink >> 4, bg = Spec.palette.white >> 4;
        static const uint8_t pairs[4] = {bg * 17, bg * 16 + ink, ink * 16 + bg, ink * 17};
        int first = -1, last = 0;
        for (size_t i = start; i < n; ++i) {
            if (i < was && i < now && before[i] == after[i]) continue;
            const int left = x + static_cast<int>(i) * 6;
            if (first < 0) first = left;
            last = left + 5;
            unsigned ch = i < now ? static_cast<unsigned char>(after[i]) : 0;
            if (ch > 126) ch = '?';
            static constexpr uint8_t empty[8] = {};
            const uint8_t *glyph = ch < 32 ? empty : VGA_Ascii_5x8 + (ch - 32) * 8;
            uint8_t *row = disp_buf + y * disp_stride + (left >> 1);
            auto expand = [](uint8_t *p, unsigned b) {
                p[0] = pairs[b >> 6]; p[1] = pairs[(b >> 4) & 3]; p[2] = pairs[(b >> 2) & 3];
            };
            for (int j = 0; j < 8; j += 2) {
                expand(row, glyph[j]);
                expand(row + disp_stride, glyph[j + 1]);
                if (j < 6) row += 2 * disp_stride;
            }
        }
        if (first >= 0) mark_dirty(first, y, last, y + 7);
        return true;
        }
    }

    FLINT_HOT_ARM
    bool drawEditorCell(int x, int y, char ch, bool caret, int mark = 0) {
        if constexpr (kIsMono1) {
            (void)x; (void)y; (void)ch; (void)caret; (void)mark;
            return false;
        } else {
        if (!disp_buf || x < clip_x0 || x > clip_x1 - 5 || y < clip_y0 || y > clip_y1 - 11)
            return false;
        constexpr unsigned ink = Spec.palette.ink >> 4, bg = Spec.palette.white >> 4;
        static const uint8_t palette[3][4] = {
            {bg * 17, bg * 16 + ink, ink * 16 + bg, ink * 17},
            {11 * 17, 11 * 16 + ink, ink * 16 + 11, ink * 17},
            {ink * 17, ink * 16 + bg, bg * 16 + ink, bg * 17}
        };
        const uint8_t *pairs = palette[mark == 1 ? 1 : mark == 2 ? 2 : 0];
        const unsigned index = static_cast<unsigned char>(ch);
        const uint8_t *glyph = orp_Ascii_6x12 + ((index >= 32 && index <= 126) ? index - 32 : 0) * 12;
        const unsigned bar = caret ? 0xc0 : 0;
        uint8_t *row = disp_buf + y * disp_stride + (x >> 1);
        for (int i = 0; i < 12; ++i) {
            const unsigned bits = (mark == 1 && i == 11) ? 0xfc : (glyph[i] | bar);
            if (x & 1) {
                row[0] = (row[0] & 0xf0) | (pairs[bits >> 7] & 15);
                row[1] = pairs[(bits >> 5) & 3];
                row[2] = pairs[(bits >> 3) & 3];
                row[3] = (row[3] & 15) | (pairs[(bits >> 1) & 2] & 0xf0);
            } else {
                row[0] = pairs[bits >> 6];
                row[1] = pairs[(bits >> 4) & 3];
                row[2] = pairs[(bits >> 2) & 3];
            }
            if (i < 11) row += disp_stride;
        }
        mark_dirty(x, y, x + 5, y + 11);
        return true;
        }
    }

    void draw_math_glyph(int x, int y, const uint8_t *rows, int w, int h, uint8_t fg) {
        if (!disp_buf || !rows || w < 1 || w > 7 || h < 1 || h > 10 ||
            x > clip_x1 || y > clip_y1 || x < clip_x0 - 6 || y < clip_y0 - 9) return;
        const int l = x < clip_x0 ? clip_x0 : x;
        const int t = y < clip_y0 ? clip_y0 : y;
        const int r = x + w - 1 > clip_x1 ? clip_x1 : x + w - 1;
        const int b = y + h - 1 > clip_y1 ? clip_y1 : y + h - 1;
        if (l > r || t > b) return;
        if constexpr (kIsMono1) {
            for (int j = t; j <= b; ++j) {
                const uint8_t bits = rows[j - y];
                for (int col = l; col <= r; ++col) {
                    if ((bits << (col - x)) & 0x80U) {
                        buf_set(col, j, fg);
                    }
                }
            }
            mark_dirty(l, t, r, b);
            return;
        }
        const unsigned odd = l & 1, skip = l - x;
        const uint8_t visible = static_cast<uint8_t>(0xffU << (7 - (r - l)));
        const uint8_t ink = pack_fill_byte(fg);
        static const uint8_t masks[4] = {0, 15, 240, 255};
        for (int j = t; j <= b; ++j) {
            uint8_t bits = static_cast<uint8_t>(((rows[j - y] << skip) & visible) >> odd);
            if (!bits) continue;
            uint8_t *line = disp_buf + j * disp_stride + (l >> 1);
            for (int i = 0; bits; ++i, bits = static_cast<uint8_t>(bits << 2))
                line[i] ^= (line[i] ^ ink) & masks[bits >> 6];
        }
        mark_dirty(l, t, r, b);
    }

    void draw_char_ascii(int x0, int y0, char ch, uint8_t fontSize, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return;
        unsigned char uch = static_cast<unsigned char>(ch);
        if (uch < 0x20U || uch > 0x7EU) {
            return;
        }

        int font_w = (fontSize == 16U) ? 8 : 6;
        int font_h = 0;
        const unsigned char *pCh = NULL;

        switch (fontSize) {
        case 8:
            font_h = 8;
            pCh = VGA_Ascii_5x8 + (uch - 0x20U) * 8U;
            break;
        case 12:
            font_h = 12;
            pCh = orp_Ascii_6x12 + (uch - 0x20U) * 12U;
            break;
        case 16:
            font_h = 16;
            pCh = VGA_Ascii_8x16 + (uch - 0x20U) * 16U;
            break;
        default:
            return;
        }

        if (x0 > clip_x1 || y0 > clip_y1 || x0 < clip_x0 - font_w + 1 || y0 < clip_y0 - font_h + 1)
            return;

        const int odd = x0 & 1;
        if (!kIsMono1 && (bg == -1 || !odd) && x0 >= clip_x0 && y0 >= clip_y0 &&
            x0 <= clip_x1 - font_w + 1 && y0 <= clip_y1 - font_h + 1) {
            static const uint8_t masks[4] = {0, 15, 240, 255};
            const int pairs = font_w / 2 + odd;
            const uint8_t ink = pack_fill_byte(fg);
            if (font_w == 6 && bg == -1) {
                for (int i = 0; i < font_h; ++i) {
                    unsigned bits = (pCh[i] & 0xfcU) >> odd;
                    if (!bits) continue;
                    uint8_t *line = disp_buf + (y0 + i) * disp_stride + (x0 >> 1);
                    line[0] ^= (line[0] ^ ink) & masks[bits >> 6];
                    line[1] ^= (line[1] ^ ink) & masks[(bits >> 4) & 3];
                    line[2] ^= (line[2] ^ ink) & masks[(bits >> 2) & 3];
                    if (odd) line[3] ^= (line[3] ^ ink) & masks[bits & 3];
                }
                mark_dirty(x0, y0, x0 + 5, y0 + font_h - 1);
                return;
            }
            const uint8_t paper = pack_fill_byte(static_cast<uint8_t>(bg));
            const unsigned mask = font_w == 6 ? 0xfc : 0xff;
            for (int y = 0; y < font_h; ++y) {
                uint8_t *line = disp_buf + (y0 + y) * disp_stride + (x0 >> 1);
                unsigned bits = (pCh[y] & mask) << (2 - odd);
                for (int i = 0; i < pairs; ++i, bits <<= 2) {
                    uint8_t m = masks[(bits >> 8) & 3U];
                    uint8_t base = bg == -1 ? line[i] : paper;
                    line[i] = static_cast<uint8_t>((ink & m) | (base & ~m));
                }
            }
        } else {
            for (int y = 0; y < font_h; y++) {
                unsigned char bits = pCh[y];
                for (int x = 0; x < font_w; x++) {
                    if ((bits << x) & 0x80U) {
                        buf_set(x0 + x, y0 + y, fg);
                    } else if (bg != -1) {
                        buf_set(x0 + x, y0 + y, static_cast<uint8_t>(bg));
                    }
                }
            }
        }
        mark_dirty(x0, y0, x0 + font_w - 1, y0 + font_h - 1);
    }

    int measure_text_px(const char *s, uint8_t fontSize) const {
        if (s == NULL) return 0;
        const int ascii_adv = (fontSize == 16U) ? 8 : 6;
        const int cjk_adv = (fontSize == 16U) ? 16 : 12;
        int px = 0;
        const char *p = s;
        while (*p != '\0') {
            if (static_cast<unsigned char>(*p) < 0x80U) {
                px += ascii_adv;
                ++p;
            } else {
                uint32_t cp = cjkfont::utf8_next(p);
                px += (cjkfont::glyph_index(cp) >= 0) ? cjk_adv : ascii_adv;
            }
        }
        return px;
    }

    void draw_text_raw(int x, int y, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL) return;
        const int adv = (fontSize == 16U) ? 8 : 6;
        beginFrame();
        textSpan(x, y, adv, fontSize, fg, bg, s, INT32_MAX);
        endFrame();
    }

    void draw_text_clipped(int x, int y, int max_w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || max_w <= 0) return;
        if (measure_text_px(s, fontSize) <= max_w) {
            draw_text_raw(x, y, fontSize, fg, bg, s);
            return;
        }
        const int ascii_adv = (fontSize == 16U) ? 8 : 6;
        const int cjk_adv = (fontSize == 16U) ? 16 : 12;
        const int ell_w = 3 * ascii_adv;
        const bool ellipsis = (max_w >= ell_w);
        const int budget = ellipsis ? (max_w - ell_w) : max_w;

        int used_px = 0;
        const char *p = s;
        while (*p != '\0') {
            const char *next = p;
            int w;
            if (static_cast<unsigned char>(*p) < 0x80U) {
                w = ascii_adv;
                ++next;
            } else {
                uint32_t cp = cjkfont::utf8_next(next);
                w = (cjkfont::glyph_index(cp) >= 0) ? cjk_adv : ascii_adv;
            }
            if (used_px + w > budget) break;
            used_px += w;
            p = next;
        }
        const int cut_bytes = static_cast<int>(p - s);

        beginFrame();
        if (x <= clip_x1) {
            if (cut_bytes > 0) {
                textSpan(x, y, ascii_adv, fontSize, fg, bg, s, cut_bytes);
            }
            if (ellipsis && x <= clip_x1 - used_px) {
                textSpan(x + used_px, y, ascii_adv, fontSize, fg, bg, "...", 3);
            }
        }
        endFrame();
    }

    void draw_text_centered(int x, int y, int w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || w <= 0) return;
        int tw = measure_text_px(s, fontSize);
        if (tw <= w) {
            draw_text_raw(x + (w - tw) / 2, y, fontSize, fg, bg, s);
        } else {
            draw_text_clipped(x, y, w, fontSize, fg, bg, s);
        }
    }

    int draw_printf(uint32_t x0, uint32_t y0, uint8_t fontSize, uint8_t fg, int16_t bg, const char *format, ...) {
        if (disp_buf == NULL || format == NULL) return 0;

        char buffer[256];
        va_list aptr;
        va_start(aptr, format);
        int ret = vsnprintf(buffer, sizeof(buffer), format, aptr);
        va_end(aptr);
        if (ret <= 0) return ret;

        size_t len = static_cast<size_t>(ret);
        if (len >= sizeof(buffer)) {
            len = sizeof(buffer) - 1U;
        }
        buffer[len] = '\0';

        draw_text_raw(static_cast<int>(x0), static_cast<int>(y0), fontSize, fg, bg, buffer);
        return ret;
    }

    ~UI_DisplayBase() {
        releaseBuffer();
    }
};

class UI_Display : public UI_DisplayBase<flint::pal::display::kSpec> {
public:
    using Base = UI_DisplayBase<flint::pal::display::kSpec>;
    using Base::Base;
};

class UI_Modal {
public:
    static void drawCard(UI_Display *disp, const char *title, const char *line1, const char *hint) {
        if (disp == NULL || !disp->hasBuffer()) return;
        const int dw = disp->width();
        const int dh = disp->height();
        const bool compact = (dh < 100);
        const int mw = (dw >= 256) ? 224 : ((dw > 12) ? (dw - 12) : dw);
        const int mh = (dh >= 127) ? 72 : ((dh > 12) ? (dh - 12) : dh);
        const int mx = (dw - mw) / 2;
        const int my = (dh >= 127) ? 26 : ((dh - mh) / 2);
        const int hdr_h = compact ? 11 : 16;

        disp->beginFrame();
        if (!compact) {
            disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        }
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, hdr_h, -1, UI_COL_INK);
        if (title != NULL) {
            const bool zt = UI_Display::hasNonAscii(title);
            const uint8_t tf = (compact && !zt) ? 8 : 12;
            disp->setClip(mx + 4, my + 1, mx + mw - 5, my + hdr_h);
            disp->draw_text_clipped(mx + 6, my + 2, mw - 12, tf, UI_COL_WHITE, -1, title);
            disp->resetClip();
        }
        if (line1 != NULL) {
            const bool zl = UI_Display::hasNonAscii(line1);
            const uint8_t lf = (compact && !zl) ? 8 : 12;
            const int body_y0 = my + hdr_h + 2;
            const int body_y1 = (hint != NULL) ? (my + mh - (compact ? 14 : 20)) : (my + mh - 3);
            const int ly = compact ? (body_y0 + ((body_y1 - body_y0 - lf) > 0 ? (body_y1 - body_y0 - lf) / 2 : 0))
                                   : (my + 28);
            disp->setClip(mx + 4, body_y0, mx + mw - 5, body_y1);
            disp->draw_text_centered(mx + 6, ly, mw - 12, lf, UI_COL_TEXT, -1, line1);
            disp->resetClip();
        }
        if (hint != NULL) {
            const int div_y = compact ? (my + mh - 12) : (my + 51);
            disp->draw_hline(mx + 6, mx + mw - 7, div_y,
                             (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp)
                                 ? UI_COL_BORDER : UI_COL_PILL_BG);
            disp->setClip(mx + 4, div_y + 1, mx + mw - 5, my + mh - 2);
            if (UI_Display::hasNonAscii(hint) && !compact) {
                disp->draw_text_centered(mx + 4, my + 54, mw - 8, 12, UI_COL_MUTED, -1, hint);
            } else {
                disp->draw_text_centered(mx + 4, compact ? (div_y + 2) : (my + 56),
                                         mw - 8, 8, UI_COL_MUTED, -1, hint);
            }
            disp->resetClip();
        }
        disp->endFrame();
    }
};

static constexpr int SH_FONTS = 8;
static constexpr int SH_DISPX = 2;
static constexpr int SH_DISPY = UI_CONTENT_Y + 1;
static constexpr int SH_DISPW = LCD_PIX_W - 4;
static constexpr int SH_DISPH = ((UI_CONTENT_H - 2) / SH_FONTS) * SH_FONTS;
static constexpr int SH_CONSH = SH_DISPH / SH_FONTS; /* 12 on 256x127 */
static constexpr int SH_CONSW = SH_DISPW / 6;        /* 42 on 256x127 */
static_assert(SH_CONSH >= 1 && SH_CONSW >= 1, "SimpShell needs at least 1x1 cell");

struct SimpShell {
    typedef void (*CmdCallback)(SimpShell *sh, const char *cmd);

    struct ShellDispLine {
        char col[SH_CONSW];
    } lin[SH_CONSH];

    uint32_t cx, cy;
    bool cursorBlink;
    bool cursor_displaying;
    bool needs_full_refresh;
    UI_Display *uidisp;
    CmdCallback cmd_cb;
    char cmd_buf[80];
    size_t cmd_len;

    SimpShell(UI_Display *a_uidisp, CmdCallback cb = NULL)
        : cx(0), cy(0), cursorBlink(true), cursor_displaying(false),
          needs_full_refresh(false),
          uidisp(a_uidisp), cmd_cb(cb), cmd_len(0) {
        memset(lin, 0, sizeof(lin));
        memset(cmd_buf, 0, sizeof(cmd_buf));
    }

    void hideCursor() {
        if (!cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            cursor_displaying = false;
            return;
        }
        cursor_displaying = false;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->beginFrame();
        uidisp->draw_vline(static_cast<int>(px), static_cast<int>(py), static_cast<int>(py + 7U), UI_COL_WHITE);
        if (lin[cy].col[cx] != '\0') {
            uidisp->draw_char_ascii(static_cast<int>(px), static_cast<int>(py), lin[cy].col[cx], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
        }
        uidisp->endFrame();
    }

    void showCursor() {
        if (!cursorBlink || cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            return;
        }
        cursor_displaying = true;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->draw_vline(static_cast<int>(px), static_cast<int>(py), static_cast<int>(py + 7U), UI_COL_INK);
    }

    void toggleCursor() {
        if (cursor_displaying) {
            hideCursor();
        } else {
            showCursor();
        }
    }

    void refresh() {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uidisp->beginFrame();
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
        for (int i = 0; i < SH_CONSH; i++) {
            for (int j = 0; j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(SH_DISPX + 6 * j, SH_DISPY + 8 * i,
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void refresh(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uint32_t ry0 = (y0 < SH_CONSH) ? y0 : (SH_CONSH - 1U);
        uint32_t ry1 = (y1 <= SH_CONSH) ? y1 : SH_CONSH;
        if (ry1 <= ry0) ry1 = ry0 + 1U;
        uint32_t rx0 = (x0 < SH_CONSW) ? x0 : 0U;
        uint32_t rx1 = (x1 <= SH_CONSW) ? x1 : SH_CONSW;
        if (rx1 <= rx0) rx1 = rx0 + 1U;

        uidisp->beginFrame();
        uidisp->draw_box(SH_DISPX + 6U * rx0, SH_DISPY + 8U * ry0,
                         SH_DISPX + 6U * rx1 - 1U, SH_DISPY + 8U * ry1 - 1U,
                         -1, UI_COL_WHITE);
        for (uint32_t i = ry0; i < ry1 && i < SH_CONSH; i++) {
            for (uint32_t j = rx0; j < rx1 && j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(static_cast<int>(SH_DISPX + 6U * j), static_cast<int>(SH_DISPY + 8U * i),
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void clear() {
        cx = 0;
        cy = 0;
        cursor_displaying = false;
        needs_full_refresh = true;
        memset(lin, 0, sizeof(lin));
    }

    void setCursorBlink(bool target) {
        cursorBlink = target;
        if (!target) {
            hideCursor();
        }
    }

    void scrollNoRedraw(uint32_t y) {
        if (y == 0U) {
            if (cy >= SH_CONSH) {
                y = 1U;
            } else {
                return;
            }
        }
        if (y > SH_CONSH) y = SH_CONSH;
        uint32_t i = 0;
        for (; i + y < SH_CONSH; i++) {
            lin[i] = lin[i + y];
        }
        cy = (i < SH_CONSH) ? i : (SH_CONSH - 1U);
        for (; i < SH_CONSH; i++) {
            memset(&lin[i], 0, sizeof(lin[i]));
        }
    }

    void putRaw(char c, bool &scrolled) {
        if (cy >= SH_CONSH) {
            scrollNoRedraw(0);
            scrolled = true;
        }
        if (cx < SH_CONSW && cy < SH_CONSH) {
            lin[cy].col[cx] = c;
        }
        cx++;
        if (cx >= SH_CONSW) {
            cx = 0;
            cy++;
            if (cy >= SH_CONSH) {
                scrollNoRedraw(0);
                scrolled = true;
            }
        }
    }

    void puts(const char *s) {
        if (s == NULL) return;
        if (uidisp != NULL) uidisp->beginFrame();
        hideCursor();
        uint32_t min_y = cy;
        const uint32_t start_y = cy;
        bool scrolled = false;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\r') {
                continue;
            } else if (ch == '\n') {
                cy++;
                cx = 0;
                if (cy >= SH_CONSH) {
                    scrollNoRedraw(0);
                    scrolled = true;
                }
                min_y = 0;
            } else if (ch == '\b') {
                if (cx > 0U) {
                    cx--;
                } else if (cy > 0U) {
                    cy--;
                    cx = SH_CONSW - 1U;
                    if (cy < min_y) min_y = cy;
                }
                if (cy < SH_CONSH && cx < SH_CONSW) {
                    lin[cy].col[cx] = 0;
                }
            } else {
                unsigned char uc = static_cast<unsigned char>(ch);
                if (uc < 0x20U || uc > 0x7EU) {
                    ch = '.';
                }
                putRaw(ch, scrolled);
            }
        }
        if (scrolled || needs_full_refresh) {
            needs_full_refresh = false;
            refresh();
        } else {
            refresh(0, min_y, SH_CONSW, (cy > start_y ? cy : start_y) + 1U);
        }
        if (uidisp != NULL) uidisp->endFrame();
    }

    void printf(const char *fmt, ...) {
        if (fmt == NULL) return;
        char buf[160];
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n > 0) {
            puts(buf);
        }
    }

    void prompt() {
        cmd_len = 0;
        cmd_buf[0] = '\0';
        puts("> ");
    }

    void clearInput() {
        if (!cmd_len) return;
        memset(cmd_buf, '\b', cmd_len);
        cmd_buf[cmd_len] = '\0';
        puts(cmd_buf);
        cmd_len = 0;
        cmd_buf[0] = '\0';
    }

    void handleInput(const char *s) {
        if (s == NULL) return;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\n') {
                puts("\n");
                char line[sizeof(cmd_buf)];
                memcpy(line, cmd_buf, cmd_len);
                line[cmd_len] = '\0';
                cmd_len = 0;
                cmd_buf[0] = '\0';
                if (cmd_cb != NULL) {
                    cmd_cb(this, line);
                }
                prompt();
            } else if (ch == '\b') {
                if (cmd_len > 0U) {
                    cmd_len--;
                    cmd_buf[cmd_len] = '\0';
                    puts("\b");
                }
            } else if (static_cast<unsigned char>(ch) >= 0x20U && static_cast<unsigned char>(ch) <= 0x7EU) {
                if (cmd_len + 1U < sizeof(cmd_buf)) {
                    size_t start = cmd_len;
                    cmd_buf[cmd_len++] = ch;
                    while (cmd_len + 1U < sizeof(cmd_buf) &&
                           static_cast<unsigned char>(*s) >= 0x20U && static_cast<unsigned char>(*s) <= 0x7EU) {
                        cmd_buf[cmd_len++] = *s++;
                    }
                    cmd_buf[cmd_len] = '\0';
                    puts(cmd_buf + start);
                }
            }
        }
    }
};

#endif
