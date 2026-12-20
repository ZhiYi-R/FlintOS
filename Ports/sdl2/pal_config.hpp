/**
 * @file Ports/sdl2/pal_config.hpp
 * @brief Compile-time platform capabilities for the desktop SDL2 port.
 *
 * Included by Core/pal/caps.hpp after struct flint::pal::Caps is defined.
 */
#pragma once

namespace flint::pal::detail {

inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 256,
        .height        = 127,
        .format        = PixelFormat::Gray4bpp,
        .flush_x_align = 1,
    },
    .platform_name    = "Desktop SDL2",
    .info_subtitle_en = "Desktop SDL2 (Core PAL)",
    .info_subtitle_zh = "桌面端 SDL2 (硬件无关层)",
};

}  // namespace flint::pal::detail
