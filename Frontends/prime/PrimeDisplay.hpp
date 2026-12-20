/**
 * @file Frontends/prime/PrimeDisplay.hpp
 * @brief 320x240 RGB565 touch framebuffer renderer for HP Prime frontend.
 */
#pragma once

#include <stdint.h>

#include "pal/caps.hpp"
#include "pal/display.hpp"

namespace flint::prime {

inline constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) noexcept {
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Authentic HP 39GII neutral ink-on-paper palette (RGB565).
inline constexpr uint16_t kColWhite   = rgb565(255, 255, 255);  // #FFFFFF page background
inline constexpr uint16_t kColAltRow  = rgb565(245, 245, 245);  // #F5F5F5 alternating row
inline constexpr uint16_t kColSurface = rgb565(234, 234, 234);  // #EAEAEA unselected tiles/softkeys
inline constexpr uint16_t kColGrid    = rgb565(228, 228, 228);  // #E4E4E4 plot gridlines
inline constexpr uint16_t kColPillBg  = rgb565(220, 220, 220);  // #DCDCDC subtle status ink
inline constexpr uint16_t kColBorder  = rgb565(172, 172, 172);  // #ACACAC crisp 1px borders/dividers
inline constexpr uint16_t kColMuted   = rgb565(108, 108, 108);  // #6C6C6C secondary text/hints
inline constexpr uint16_t kColFocusBg = rgb565(34, 34, 34);     // #222222 focused row fill
inline constexpr uint16_t kColText    = rgb565(38, 38, 38);     // #262626 body text
inline constexpr uint16_t kColInk     = rgb565(20, 20, 20);     // #141414 topbar/active tab
inline constexpr uint16_t kColBlack   = rgb565(0, 0, 0);        // #000000

// Purposeful scientific & status accents only where color carries meaning.
inline constexpr uint16_t kColDanger  = rgb565(192, 36, 36);    // low battery / error text
inline constexpr uint16_t kColShift   = rgb565(212, 140, 20);   // classic HP amber SH indicator

inline constexpr uint16_t kColCurve[4] = {
    rgb565(0, 92, 184),    // f1: Cobalt Blue
    rgb565(192, 36, 36),   // f2: Crimson Red
    rgb565(24, 128, 56),   // f3: Forest Green
    rgb565(136, 56, 152),  // f4: Plum Purple
};

inline constexpr int kW         = static_cast<int>(flint::pal::display::kWidth);
inline constexpr int kH         = static_cast<int>(flint::pal::display::kHeight);
inline constexpr int kTopY      = flint::pal::display::kSpec.layout.topbar_y;
inline constexpr int kTopH      = flint::pal::display::kSpec.layout.topbar_h;
inline constexpr int kContentY  = flint::pal::display::kSpec.layout.content_y;
inline constexpr int kContentH  = flint::pal::display::kSpec.layout.content_h;
inline constexpr int kSoftY     = flint::pal::display::kSpec.layout.softkey_y;
inline constexpr int kSoftH     = flint::pal::display::kSpec.layout.softkey_h;
inline constexpr int kSoftCount = flint::pal::display::kSpec.layout.softkey_count;

inline constexpr bool hasNonAscii(const char *s) noexcept {
    if (!s) return false;
    while (*s) {
        if (static_cast<unsigned char>(*s) >= 0x80U) return true;
        ++s;
    }
    return false;
}

class PrimeDisplay {
    static_assert(flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565,
                  "PrimeDisplay requires Rgb565 PAL display format");
public:
    PrimeDisplay() noexcept;

    bool hasBuffer() const noexcept { return buf() != nullptr; }
    void setClip(int x0, int y0, int x1, int y1) noexcept;
    void resetClip() noexcept;

    void clear(uint16_t color) noexcept;
    void fillRect(int x, int y, int w, int h, uint16_t color) noexcept;
    void drawPoint(int x, int y, uint16_t color) noexcept;
    void drawHLine(int x0, int x1, int y, uint16_t color) noexcept;
    void drawVLine(int x, int y0, int y1, uint16_t color) noexcept;
    void drawLine(int x0, int y0, int x1, int y1, uint16_t color) noexcept;
    void drawRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept;
    void drawRoundRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept;

    void drawCharAscii(int x, int y, char ch, uint8_t font_size,
                       uint16_t fg, int32_t bg = -1) noexcept;
    void drawMathGlyph(int x, int y, const uint8_t *bits, int w, int h, uint16_t fg) noexcept;
    void drawTextRaw(int x, int y, uint8_t font_size,
                     uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextCentered(int x, int y, int w, uint8_t font_size,
                          uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextClipped(int x, int y, int max_w, uint8_t font_size,
                         uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextRight(int right_x, int y, uint8_t font_size,
                       uint16_t fg, int32_t bg, const char *s) noexcept;
    int measureTextPx(const char *s, uint8_t font_size) const noexcept;

    void drawScrollbar(int x, int y, int h, uint32_t total, uint32_t vis, uint32_t pos) noexcept;
    uint16_t pixelAt(int x, int y) const noexcept;
    void drawProgressBar(int x, int y, int w, int h, uint32_t pct) noexcept;
    void drawToggle(int x, int y, bool on, bool focused) noexcept;
    void drawEmblem4bpp(int x, int y, int w, int h, const uint8_t *packed4bpp) noexcept;
    void drawSoftkeyBar(const char *const labels[6], int active_idx = -1,
                        bool dim_others = false) noexcept;
    void drawModalCard(const char *title, const char *body,
                       const char *hint = nullptr) noexcept;

    static int hitTestSoftkey(int x, int y) noexcept;
    void flush() noexcept;
    void flushRect(int x0, int y0, int x1, int y1) noexcept;

private:
    uint16_t *buf() const noexcept {
        return reinterpret_cast<uint16_t *>(flint::pal::display::framebuffer());
    }
    void putPixelRaw(uint16_t *fb, int x, int y, uint16_t color) const noexcept;
    void blendPixelRaw(uint16_t *fb, int x, int y, uint16_t color, uint8_t alpha4) const noexcept;
    void markDirty(int x0, int y0, int x1, int y1) noexcept;

    int clip_x0_ = 0;
    int clip_y0_ = 0;
    int clip_x1_ = kW - 1;
    int clip_y1_ = kH - 1;
    int dirty_x0_ = kW;
    int dirty_y0_ = kH;
    int dirty_x1_ = -1;
    int dirty_y1_ = -1;
};

}  // namespace flint::prime
