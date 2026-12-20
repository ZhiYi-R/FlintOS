/**
 * @file Core/input/InputHelpers.hpp
 * @brief Hardware-agnostic sticky modifier and key-repeat state machines.
 */
#pragma once

#include <stdint.h>

namespace flint::input {

enum class ShiftMode : uint8_t {
    None = 0,
    Primary,
    Secondary,
};

enum class AlphaMode : uint8_t {
    None = 0,
    Upper,
    Lower,
};

class StickyModifier {
public:
    constexpr StickyModifier() noexcept = default;

    constexpr ShiftMode shift() const noexcept { return shift_; }
    constexpr AlphaMode alpha() const noexcept { return alpha_; }

    constexpr bool has_shift() const noexcept { return shift_ != ShiftMode::None; }
    constexpr bool has_alpha() const noexcept { return alpha_ != AlphaMode::None; }
    constexpr bool any() const noexcept { return has_shift() || has_alpha(); }

    constexpr void toggle_primary_shift() noexcept {
        shift_ = (shift_ == ShiftMode::Primary) ? ShiftMode::None : ShiftMode::Primary;
    }

    constexpr void toggle_secondary_shift() noexcept {
        shift_ = (shift_ == ShiftMode::Secondary) ? ShiftMode::None : ShiftMode::Secondary;
    }

    constexpr void cycle_alpha() noexcept {
        if (alpha_ == AlphaMode::None) {
            alpha_ = AlphaMode::Lower;
        } else if (alpha_ == AlphaMode::Lower) {
            alpha_ = AlphaMode::Upper;
        } else {
            alpha_ = AlphaMode::None;
        }
    }

    constexpr void toggle_lower_alpha() noexcept {
        shift_ = ShiftMode::None;
        alpha_ = (alpha_ == AlphaMode::Lower) ? AlphaMode::None : AlphaMode::Lower;
    }

    constexpr bool clear_alpha() noexcept {
        if (alpha_ == AlphaMode::None) {
            return false;
        }
        alpha_ = AlphaMode::None;
        return true;
    }

    constexpr bool consume_shift() noexcept {
        if (shift_ == ShiftMode::None) {
            return false;
        }
        shift_ = ShiftMode::None;
        return true;
    }

    constexpr bool clear_all() noexcept {
        if (!any()) {
            return false;
        }
        shift_ = ShiftMode::None;
        alpha_ = AlphaMode::None;
        return true;
    }

private:
    ShiftMode shift_ = ShiftMode::None;
    AlphaMode alpha_ = AlphaMode::None;
};

template <typename CodeT, CodeT kInvalidCode>
class KeyRepeater {
public:
    constexpr explicit KeyRepeater(uint32_t delay_ms = 260U,
                                   uint32_t rate_ms = 55U) noexcept
        : delay_ms_(delay_ms), rate_ms_(rate_ms) {}

    constexpr void press(CodeT code, uint32_t now_ms) noexcept {
        held_ = code;
        next_ms_ = now_ms + delay_ms_;
    }

    constexpr void release(CodeT code) noexcept {
        if (held_ == code) {
            held_ = kInvalidCode;
        }
    }

    constexpr void cancel() noexcept {
        held_ = kInvalidCode;
    }

    constexpr bool active() const noexcept {
        return held_ != kInvalidCode;
    }

    constexpr CodeT held() const noexcept {
        return held_;
    }

    constexpr bool poll(uint32_t now_ms, bool still_down) noexcept {
        if (!active()) {
            return false;
        }
        if (!still_down) {
            cancel();
            return false;
        }
        if (static_cast<int32_t>(now_ms - next_ms_) >= 0) {
            next_ms_ = now_ms + rate_ms_;
            return true;
        }
        return false;
    }

private:
    uint32_t delay_ms_;
    uint32_t rate_ms_;
    uint32_t next_ms_ = 0U;
    CodeT held_ = kInvalidCode;
};

}  // namespace flint::input
