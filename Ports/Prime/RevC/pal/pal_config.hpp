/**
 * @file Ports/Prime/RevC/pal/pal_config.hpp
 * @brief Compile-time platform capabilities for HP Prime Rev.C (S3C2416, 320x240 RGB565).
 */
#pragma once

namespace flint::pal::detail {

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
            .topbar_h      = 20,
            .content_y     = 20,
            .content_h     = 198,
            .softkey_y     = 218,
            .softkey_h     = 22,
            .softkey_count = 6,
        },
        .contrast      = {
            .min  = 0,
            .max  = 100,
            .def  = 75,
            .step = 5,
        },
    },
    .has_zram           = false,
    .has_swap           = false,
    .has_contrast       = true,
    .has_power_save     = true,
    .has_dvfs           = true,
    .has_battery        = true,
    .has_usb_charge     = false,
    .has_temp_sensor    = false,
    .has_rtc_write      = true,
    .has_indicators     = false,
    .has_storage_format = false,
    .has_touch          = true,
    .platform_name      = "HP Prime Rev.C",
    .info_subtitle_en   = "HP Prime Rev.C (S3C2416 320x240)",
    .info_subtitle_zh   = "HP Prime Rev.C 彩屏触控版",
};

}  // namespace flint::pal::detail
