/**
 * @file Core/pal/caps.hpp
 * @brief Compile-time platform capability and display descriptor.
 */
#pragma once

#include <stdint.h>

namespace flint::pal {

enum class PixelFormat : uint8_t {
    Mono1bpp = 1,
    Gray4bpp = 4,
    Rgb565   = 16,
};

struct Palette {
    uint8_t white    = 255;
    uint8_t alt_row  = 238;
    uint8_t surface  = 221;
    uint8_t pill_bg  = 204;
    uint8_t border   = 170;
    uint8_t muted    = 102;
    uint8_t focus_bg = 34;
    uint8_t text     = 17;
    uint8_t ink      = 17;
    uint8_t black    = 0;
};

inline constexpr Palette kDefaultGray4Palette{};
inline constexpr Palette kDefaultMono1Palette{
    .white    = 255,
    .alt_row  = 255,
    .surface  = 255,
    .pill_bg  = 255,
    .border   = 0,
    .muted    = 0,
    .focus_bg = 0,
    .text     = 0,
    .ink      = 0,
    .black    = 0,
};

struct Layout {
    int topbar_y      = 0;
    int topbar_h      = 14;
    int content_y     = 14;
    int content_h     = 98;
    int softkey_y     = 112;
    int softkey_h     = 15;
    int softkey_count = 6;
};

inline constexpr Layout kDefault256x127Layout{};

struct ContrastSpec {
    int min = 0;
    int max = 100;
    int def = 50;
    int step = 5;

    constexpr bool valid() const noexcept {
        return min <= max && def >= min && def <= max && step > 0;
    }

    constexpr int clamp(int v) const noexcept {
        return (v < min) ? min : ((v > max) ? max : v);
    }
};

struct DisplaySpec {
    uint16_t width = 256;
    uint16_t height = 127;
    PixelFormat format = PixelFormat::Gray4bpp;
    uint8_t flush_x_align = 1;
    bool compact = false;
    Palette palette = kDefaultGray4Palette;
    Layout layout = kDefault256x127Layout;
    ContrastSpec contrast{};

    constexpr uint8_t bpp() const noexcept {
        return static_cast<uint8_t>(format);
    }

    constexpr uint32_t stride_bytes() const noexcept {
        if (format == PixelFormat::Rgb565) {
            return static_cast<uint32_t>(width) * 2U;
        }
        return (format == PixelFormat::Mono1bpp)
                   ? ((static_cast<uint32_t>(width) + 7U) / 8U)
                   : ((static_cast<uint32_t>(width) + 1U) / 2U);
    }

    constexpr uint32_t framebuffer_bytes() const noexcept {
        return stride_bytes() * static_cast<uint32_t>(height);
    }

    constexpr bool valid() const noexcept {
        if (width == 0U || height == 0U || flush_x_align == 0U) {
            return false;
        }
        if (format != PixelFormat::Mono1bpp &&
            format != PixelFormat::Gray4bpp &&
            format != PixelFormat::Rgb565) {
            return false;
        }
        if (format == PixelFormat::Gray4bpp && (width % 2U) != 0U) {
            return false;
        }
        if (!contrast.valid()) {
            return false;
        }
        return layout.topbar_y == 0 &&
               layout.topbar_h > 0 &&
               layout.content_y == layout.topbar_h &&
               layout.content_h > 0 &&
               layout.softkey_y == layout.content_y + layout.content_h &&
               layout.softkey_h > 0 &&
               layout.softkey_y + layout.softkey_h == static_cast<int>(height) &&
               layout.softkey_count > 0;
    }
};

struct Caps {
    DisplaySpec display{};
    bool has_zram = false;
    bool has_swap = false;
    bool has_contrast = false;
    bool has_power_save = false;
    bool has_dvfs = false;
    bool has_battery = false;
    bool has_usb_charge = false;
    bool has_temp_sensor = false;
    bool has_rtc_write = false;
    bool has_indicators = false;
    bool has_storage_format = false;
    bool has_touch = false;
    const char *platform_name = "Unknown";
    const char *info_subtitle_en = "FlintOS";
    const char *info_subtitle_zh = "FlintOS";
};

}  // namespace flint::pal

#include "pal_config.hpp"

namespace flint::pal {

inline constexpr Caps kCaps = detail::kPlatformCaps;

static_assert(kCaps.display.valid(), "Platform DisplaySpec must be valid");

consteval const Caps &caps() noexcept {
    return kCaps;
}

}  // namespace flint::pal
