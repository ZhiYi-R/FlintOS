/**
 * @file Tests/host/system_pal/pal_config.hpp
 * @brief Full-capability PAL descriptor for headless SystemState unit tests.
 */
#pragma once

namespace flint::pal::detail {

inline constexpr Caps kPlatformCaps{
    .display = {
        .width         = 256,
        .height        = 127,
        .format        = PixelFormat::Gray4bpp,
        .flush_x_align = 1,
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
    .has_usb_charge     = false,
    .has_temp_sensor    = true,
    .has_rtc_write      = true,
    .has_indicators     = true,
    .has_storage_format = true,
    .platform_name      = "SysStateTest",
    .info_subtitle_en   = "SystemState headless test",
    .info_subtitle_zh   = "SystemState test",
};

}  // namespace flint::pal::detail
