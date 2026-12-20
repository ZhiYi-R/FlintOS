/**
 * @file Ports/host/pal_config.hpp
 * @brief Compile-time platform capabilities for native host unit tests.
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
        .contrast      = {
            .min  = 0,
            .max  = 100,
            .def  = 50,
            .step = 5,
        },
    },
    .platform_name    = "HostTest",
    .info_subtitle_en = "Host unit-test platform",
    .info_subtitle_zh = "主机测试平台",
};

}  // namespace flint::pal::detail
