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

// Paper & Ink Swiss palette calibrated directly onto RGB565 lattice (neutral ink, zero tint cast).
inline constexpr uint16_t kColWhite        = rgb565_raw(31, 63, 31);  // #FFFFFF elevated card / modal / softkey
inline constexpr uint16_t kColPaper        = rgb565_raw(30, 61, 29);  // #F7F7EF warm paper page background
inline constexpr uint16_t kColAltRow       = rgb565_raw(29, 59, 28);  // #EFEFE6 subtle warm tint / zebra
inline constexpr uint16_t kColSurface      = rgb565_raw(29, 59, 28);  // #EFEFE6 quiet surface / pill
inline constexpr uint16_t kColPressed      = rgb565_raw(27, 55, 26);  // #DEDFD6 touch pressed fill
inline constexpr uint16_t kColGrid         = rgb565_raw(28, 57, 27);  // #E6E7DE fine plot gridlines
inline constexpr uint16_t kColPillBg       = rgb565_raw(28, 57, 27);  // #E6E7DE neutral chip fill
inline constexpr uint16_t kColBorder       = rgb565_raw(26, 53, 25);  // #D6D7CE warm hairline rule
inline constexpr uint16_t kColBorderStrong = rgb565_raw(20, 41, 19);  // #A5A69C input / modal border
inline constexpr uint16_t kColMuted        = rgb565_raw(13, 26, 13);  // #6B696B secondary text
inline constexpr uint16_t kColText         = rgb565_raw(4, 8, 4);     // #212021 body ink
inline constexpr uint16_t kColInk          = rgb565_raw(3, 6, 3);     // #191819 heading / active ink
inline constexpr uint16_t kColBlack        = rgb565_raw(0, 0, 0);     // #000000

// Single Swiss accent: Cobalt Blue (#1F5FD6 family)
inline constexpr uint16_t kColAccent       = rgb565(31, 95, 214);     // #195DD6 cobalt primary
inline constexpr uint16_t kColAccentSoft   = rgb565(228, 238, 253);   // #E6EFFF light cobalt wash
inline constexpr uint16_t kColAccentBorder = rgb565(138, 174, 236);   // #8CAEED soft cobalt border
inline constexpr uint16_t kColAccentDark   = rgb565(22, 70, 168);     // #1045AD pressed cobalt
inline constexpr uint16_t kColFocusBg      = kColAccentSoft;          // focused row wash

// Semantic accents
inline constexpr uint16_t kColDanger       = rgb565(212, 48, 42);     // #D63029 destructive / error / low batt
inline constexpr uint16_t kColDangerSoft   = rgb565(252, 232, 230);   // #FFEAE6 soft danger wash
inline constexpr uint16_t kColDangerDark   = rgb565(168, 32, 28);     // #AD2018 pressed danger
inline constexpr uint16_t kColShift        = rgb565(220, 140, 20);    // #DE8C10 HP amber SH badge
inline constexpr uint16_t kColSuccess      = rgb565(24, 138, 68);     // #188A44 healthy / active

// Scientific curves (matches Paper & Ink plot direction)
inline constexpr uint16_t kColCurve[4] = {
    rgb565(31, 95, 214),   // f1: Cobalt Blue
    rgb565(217, 74, 43),   // f2: Vermilion
    rgb565(24, 133, 71),   // f3: Forest Emerald
    rgb565(126, 63, 160),  // f4: Deep Plum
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
