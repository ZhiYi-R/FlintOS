/**
 * @file Ports/hp39gii/pal/pal_config.hpp
 * @brief Compile-time hardware capabilities for HP 39GII (STMP3770 / ARM926EJ-S).
 *
 * Included by Core/pal/caps.hpp after struct flint::pal::Caps is defined.
 */
#pragma once

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

namespace flint::pal::detail {

inline constexpr bool kUsbChargingEnabled = (CONFIG_ENABLE_USB_CHARGING != 0);

inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 256,
        .height        = 127,
        .format        = PixelFormat::Gray4bpp,
        .flush_x_align = 3,
        .compact       = false,
        .palette       = kDefaultGray4Palette,
        .layout        = kDefault256x127Layout,
        .contrast      = {
            .min  = 20,
            .max  = 110,
            .def  = 62,
            .step = 5,
        },
    },
    .has_zram           = true,
    .has_swap           = true,
    .has_contrast       = true,
    .has_power_save     = true,
    .has_dvfs           = true,
    .has_battery        = true,
    .has_usb_charge     = kUsbChargingEnabled,
    .has_temp_sensor    = true,
    .has_rtc_write      = true,
    .has_indicators     = true,
    .has_storage_format = true,
    .platform_name      = "HP 39GII",
    .info_subtitle_en   = "HP 39GII (based on ExistOS)",
    .info_subtitle_zh   = "HP39GII 固件 (基于ExistOS)",
};

}  // namespace flint::pal::detail
