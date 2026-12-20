/**
 * @file Ports/sdl2/pal_config.hpp
 * @brief Compile-time platform capabilities for the desktop SDL2 port.
 *
 * Included by Core/pal/caps.hpp after struct flint::pal::Caps is defined.
 */
#pragma once

namespace flint::pal::detail {

#if defined(FLINT_SDL2_COMPACT) && FLINT_SDL2_COMPACT
inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 131,
        .height        = 64,
        .format        = PixelFormat::Mono1bpp,
        .flush_x_align = 1,
        .compact       = true,
        .palette       = kDefaultMono1Palette,
        .layout        = {
            .topbar_y      = 0,
            .topbar_h      = 8,
            .content_y     = 8,
            .content_h     = 46,
            .softkey_y     = 54,
            .softkey_h     = 10,
            .softkey_count = 6,
        },
        .contrast      = {
            .min  = 0,
            .max  = 63,
            .def  = 32,
            .step = 2,
        },
    },
    .platform_name    = "SDL2 Compact 131x64",
    .info_subtitle_en = "SDL2 Compact 131x64 1bpp",
    .info_subtitle_zh = "桌面 131x64 单色模式",
};
#elif defined(FLINT_SDL2_PRIME) && FLINT_SDL2_PRIME
inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 320,
        .height        = 240,
        .format        = PixelFormat::Rgb565,
        .flush_x_align = 1,
        .compact       = false,
        .palette       = kDefaultGray4Palette,
        .layout        = {
            .topbar_y      = 0,
            .topbar_h      = 22,
            .content_y     = 22,
            .content_h     = 190,
            .softkey_y     = 212,
            .softkey_h     = 28,
            .softkey_count = 6,
        },
        .contrast      = {
            .min  = 0,
            .max  = 100,
            .def  = 75,
            .step = 5,
        },
    },
    .has_contrast     = true,
    .has_touch        = true,
    .platform_name    = "HP Prime (SDL2)",
    .info_subtitle_en = "HP Prime 320x240 RGB565 SDL2",
    .info_subtitle_zh = "HP Prime 320x240 彩屏模拟",
};
#else
inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 256,
        .height        = 127,
        .format        = PixelFormat::Gray4bpp,
        .flush_x_align = 1,
        .contrast      = {
            .min  = 0,
            .max  = 100,
            .def  = 50,
            .step = 5,
        },
    },
    .platform_name    = "Desktop SDL2",
    .info_subtitle_en = "Desktop SDL2",
    .info_subtitle_zh = "桌面端 SDL2",
};
#endif

}  // namespace flint::pal::detail
