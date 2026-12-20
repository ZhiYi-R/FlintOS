/**
 * @file Core/pal/display.hpp
 * @brief Format-agnostic platform display spec, framebuffer, flush, and semantic indicator state
 */
#pragma once

#include <stdint.h>

#include "caps.hpp"

namespace flint::pal::display {

consteval const DisplaySpec &spec() noexcept {
    return caps().display;
}

inline constexpr DisplaySpec kSpec = spec();
inline constexpr uint16_t kWidth = kSpec.width;
inline constexpr uint16_t kHeight = kSpec.height;
inline constexpr PixelFormat kFormat = kSpec.format;
inline constexpr uint32_t kStride = kSpec.stride_bytes();
inline constexpr uint32_t kFramebufferBytes = kSpec.framebuffer_bytes();
inline constexpr uint8_t kFlushXAlign = kSpec.flush_x_align;
inline constexpr bool kCompact = kSpec.compact;

enum class ShiftState : uint8_t {
    None = 0,
    Primary,
    Secondary,
};

enum class AlphaState : uint8_t {
    None = 0,
    Upper,
    Lower,
};

struct IndicatorState {
    ShiftState shift = ShiftState::None;
    AlphaState alpha = AlphaState::None;
    bool busy = false;
    bool tx = false;
    bool rx = false;

    constexpr bool operator==(const IndicatorState &) const noexcept = default;
};

uint8_t *framebuffer();
void flush_rect(const uint8_t *fb,
                uint32_t x0, uint32_t y0,
                uint32_t x1, uint32_t y1);
void set_contrast(uint32_t contrast);
void set_grayscale(bool enabled);
void set_indicators(IndicatorState state);

}  // namespace flint::pal::display

/* Typed compatibility aliases for existing UI/Calc call sites. */
inline constexpr int LCD_PIX_W = static_cast<int>(flint::pal::display::kWidth);
inline constexpr int LCD_PIX_H = static_cast<int>(flint::pal::display::kHeight);
