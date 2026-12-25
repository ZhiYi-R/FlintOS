/**
 * @file Frontends/prime/PrimeDisplay.hpp
 * @brief 320x240 RGB565 Paper & Ink touch renderer for HP Prime frontend.
 */
#pragma once

#include <stdint.h>

#include "pal/caps.hpp"
#include "pal/display.hpp"

namespace flint::prime {

inline constexpr uint16_t rgb565_raw(uint8_t r5, uint8_t g6, uint8_t b5) noexcept {
    return static_cast<uint16_t>(((r5 & 0x1FU) << 11) | ((g6 & 0x3FU) << 5) | (b5 & 0x1FU));
}

inline constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) noexcept {
    return rgb565_raw(static_cast<uint8_t>(r >> 3),
                      static_cast<uint8_t>(g >> 2),
                      static_cast<uint8_t>(b >> 3));
}

inline constexpr uint16_t scaleRgb565(uint16_t c, uint32_t scale256) noexcept {
    if (scale256 >= 256U) return c;
    if (scale256 == 0U) return 0x0000U;
    const uint32_t r = (((c >> 11) & 0x1FU) * scale256 + 128U) >> 8;
    const uint32_t g = (((c >> 5) & 0x3FU) * scale256 + 128U) >> 8;
    const uint32_t b = ((c & 0x1FU) * scale256 + 128U) >> 8;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

// coss ui inspired sharp monochrome Zinc neutral palette (solid RGB565, zero transparency, zero tint cast).
inline constexpr uint16_t kColWhite        = rgb565_raw(31, 63, 31);  // #FFFFFF primary elevated surface / card / modal / topbar
inline constexpr uint16_t kColPaper        = rgb565(244, 244, 245);   // #F4F4F5 Zinc-100 quiet page canvas
inline constexpr uint16_t kColAltRow       = rgb565(250, 250, 250);   // #FAFAFA ultra-subtle zebra tint
inline constexpr uint16_t kColSurface      = rgb565(244, 244, 245);   // #F4F4F5 quiet inset / keycap / header fill
inline constexpr uint16_t kColPressed      = rgb565(212, 212, 216);   // #D4D4D8 Zinc-300 solid tactile pressed fill
inline constexpr uint16_t kColGrid         = rgb565(228, 228, 231);   // #E4E4E7 Zinc-200 fine divider / plot gridlines
inline constexpr uint16_t kColPillBg       = rgb565(228, 228, 231);   // #E4E4E7 Zinc-200 neutral chip fill
inline constexpr uint16_t kColBorder       = rgb565(212, 212, 216);   // #D4D4D8 Zinc-300 crisp 1px structural border
inline constexpr uint16_t kColBorderStrong = rgb565(96, 96, 106);     // #60606A crisp strong border for real TFT LCD
inline constexpr uint16_t kColMuted        = rgb565(82, 82, 91);      // #52525B Zinc-600 high-legibility secondary ink for 12px CJK on TFT
inline constexpr uint16_t kColText         = rgb565(28, 28, 32);      // #1C1C20 deep body ink for crisp CJK readability
inline constexpr uint16_t kColInk          = rgb565(16, 16, 20);      // #101014 near-black heading & coss ui monochrome primary
inline constexpr uint16_t kColBlack        = rgb565_raw(0, 0, 0);     // #000000

// coss ui monochrome focus & active tokens (disciplined neutral hierarchy, no loud colored buttons)
inline constexpr uint16_t kColAccent       = kColInk;                 // #18181B monochrome primary CTA / active ink
inline constexpr uint16_t kColAccentSoft   = rgb565(228, 228, 231);   // #E4E4E7 Zinc-200 crisp solid selection wash
inline constexpr uint16_t kColAccentBorder = kColInk;                 // #18181B crisp 1px focus outline
inline constexpr uint16_t kColAccentDark   = rgb565(9, 9, 11);        // #09090B pressed monochrome primary
inline constexpr uint16_t kColFocusBg      = kColAccentSoft;          // focused row solid fill

// Minimal semantic accents (strictly functional: destructive/error/low-batt & USB charge only)
inline constexpr uint16_t kColDanger       = rgb565(220, 38, 38);     // #DC2626 destructive / error / low batt
inline constexpr uint16_t kColDangerSoft   = rgb565(254, 226, 226);   // #FEE2E2 solid soft danger wash
inline constexpr uint16_t kColDangerDark   = rgb565(185, 28, 28);     // #B91C1C pressed danger
inline constexpr uint16_t kColShift        = rgb565(39, 39, 42);      // #27272A clean monochrome SH badge
inline constexpr uint16_t kColSuccess      = rgb565(22, 163, 74);     // #16A34A external USB power icon fill

// Scientific plot curves (kept distinct only for multi-curve mathematical plots)
inline constexpr uint16_t kColCurve[4] = {
    rgb565(37, 99, 235),   // f1: Cobalt Blue
    rgb565(220, 38, 38),   // f2: Crimson Red
    rgb565(22, 163, 74),   // f3: Emerald Green
    rgb565(124, 58, 237),  // f4: Violet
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

inline constexpr uint32_t batteryPercentFromMv(uint32_t mv) noexcept {
    if (mv <= 3300U) return 0U;
    if (mv >= 4150U) return 100U;
    return ((mv - 3300U) * 100U) / 850U;
}

enum class IconId : uint8_t {
    Folder = 0,
    File,
    Terminal,
    System,
    Settings,
    Info,
    ChevronRight,
    CloseX,
    Check,
    ArrowLeft,
    ArrowRight,
};

enum class ButtonStyle : uint8_t {
    Secondary = 0,
    Primary,
    Danger,
};

struct ConfirmDialogLayout {
    int x, y, w, h;
    int cancel_x, cancel_y, cancel_w, cancel_h;
    int ok_x, ok_y, ok_w, ok_h;

    enum Hit : uint8_t {
        None = 0,
        Cancel,
        Confirm,
        Outside,
    };

    static constexpr ConfirmDialogLayout make() noexcept {
        constexpr int cw = 268;
        constexpr int ch = 124;
        const int cx = (kW - cw) / 2;
        const int cy = kContentY + (kContentH - ch) / 2;
        return ConfirmDialogLayout{
            cx, cy, cw, ch,
            cx + 14, cy + 82, 114, 30,
            cx + 140, cy + 82, 114, 30,
        };
    }

    constexpr Hit hitTest(int tx, int ty) const noexcept {
        if (tx >= cancel_x && tx < cancel_x + cancel_w &&
            ty >= cancel_y && ty < cancel_y + cancel_h) {
            return Cancel;
        }
        if (tx >= ok_x && tx < ok_x + ok_w &&
            ty >= ok_y && ty < ok_y + ok_h) {
            return Confirm;
        }
        if (tx < x || tx >= x + w || ty < y || ty >= y + h) {
            return Outside;
        }
        return None;
    }
};

struct TouchTracker {
    bool active = false;
    bool dragging = false;
    int start_x = 0;
    int start_y = 0;
    int last_x = 0;
    int last_y = 0;
    int pressed_softkey = -1;
    int pressed_item = -1;
    int drag_accum_y = 0;

    void reset() noexcept {
        active = false;
        dragging = false;
        start_x = 0;
        start_y = 0;
        last_x = 0;
        last_y = 0;
        pressed_softkey = -1;
        pressed_item = -1;
        drag_accum_y = 0;
    }
};

class PrimeDisplay {
    static_assert(flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565,
                  "PrimeDisplay requires Rgb565 PAL display format");
public:
    PrimeDisplay() noexcept;

    bool hasBuffer() const noexcept { return buf() != nullptr; }
    void setClip(int x0, int y0, int x1, int y1) noexcept;
    void resetClip() noexcept;
    void getClip(int &x0, int &y0, int &x1, int &y1) const noexcept {
        x0 = clip_x0_;
        y0 = clip_y0_;
        x1 = clip_x1_;
        y1 = clip_y1_;
    }

    void clear(uint16_t color) noexcept;
    void fillRect(int x, int y, int w, int h, uint16_t color) noexcept;
    void dimRect(int x, int y, int w, int h, uint16_t tint, uint8_t alpha4) noexcept;
    void drawPoint(int x, int y, uint16_t color) noexcept;
    void drawHLine(int x0, int x1, int y, uint16_t color) noexcept;
    void drawVLine(int x, int y0, int y1, uint16_t color) noexcept;
    void drawLine(int x0, int y0, int x1, int y1, uint16_t color) noexcept;
    void drawLineThick(int x0, int y0, int x1, int y1, uint16_t color) noexcept;
    void drawRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept;
    void drawRoundRect(int x, int y, int w, int h, int32_t border, int32_t fill) noexcept;
    void drawRoundRectR(int x, int y, int w, int h, int radius, int32_t border, int32_t fill) noexcept;
    void drawRoundRectThick(int x, int y, int w, int h, int radius, uint16_t border, int32_t fill) noexcept;

    void drawCharAscii(int x, int y, char ch, uint8_t font_size,
                       uint16_t fg, int32_t bg = -1) noexcept;
    void drawMathGlyph(int x, int y, const uint8_t *bits, int w, int h, uint16_t fg) noexcept;
    void drawTextRaw(int x, int y, uint8_t font_size,
                     uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextBold(int x, int y, uint8_t font_size, uint16_t fg, const char *s) noexcept;
    void drawTextCentered(int x, int y, int w, uint8_t font_size,
                          uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextCenteredBold(int x, int y, int w, uint8_t font_size,
                              uint16_t fg, const char *s) noexcept;
    void drawTextClipped(int x, int y, int max_w, uint8_t font_size,
                         uint16_t fg, int32_t bg, const char *s) noexcept;
    void drawTextClippedBold(int x, int y, int max_w, uint8_t font_size,
                             uint16_t fg, const char *s) noexcept;
    void drawTextRight(int right_x, int y, uint8_t font_size,
                       uint16_t fg, int32_t bg, const char *s) noexcept;
    int measureTextPx(const char *s, uint8_t font_size) const noexcept;
    int measureKeycapPx(const char *label) const noexcept;

    void drawPill(int x, int y, int w, int h, uint16_t bg, int32_t border,
                  uint16_t fg, uint8_t font_size, const char *text, bool bold = false) noexcept;
    int drawKeycap(int x, int y, const char *label) noexcept;
    void drawBatteryIcon(int x, int y, uint32_t pct, bool external_power, bool low_battery) noexcept;
    void drawIcon16(int x, int y, IconId id, uint16_t color) noexcept;
    void drawButton(int x, int y, int w, int h, const char *label,
                    ButtonStyle style, bool pressed = false) noexcept;
    void drawConfirmDialog(const char *title, const char *body, const char *sub,
                           const char *cancel_lbl, const char *ok_lbl,
                           bool danger, int pressed_btn = 0) noexcept;
    void drawToast(const char *msg) noexcept;

    void drawScrollbar(int x, int y, int h, uint32_t total, uint32_t vis, uint32_t pos) noexcept;
    uint16_t pixelAt(int x, int y) const noexcept;
    void drawProgressBar(int x, int y, int w, int h, uint32_t pct) noexcept;
    void drawToggle(int x, int y, bool on, bool focused) noexcept;
    void drawEmblem4bpp(int x, int y, int w, int h, const uint8_t *packed4bpp) noexcept;
    void drawIndexedRgb565(int x, int y, int w, int h,
                           const uint16_t *palette, uint16_t pal_len,
                           const uint8_t *pixels, uint32_t scale256 = 256U) noexcept;
    void drawSoftkeyBar(const char *const labels[6], int active_idx = -1,
                        bool dim_others = false, int pressed_idx = -1,
                        int danger_idx = -1) noexcept;
    void drawModalCard(const char *title, const char *body,
                       const char *hint = nullptr,
                       bool flush_now = true,
                       bool content_only = false) noexcept;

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
