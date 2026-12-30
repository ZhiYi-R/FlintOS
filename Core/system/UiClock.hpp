/**
 * @file Core/system/UiClock.hpp
 * @brief Display clock that falls back to a monotonic session clock when the
 *        RTC read is invalid or stalls, so UI time never freezes or jumps.
 */
#pragma once

#include <stdint.h>

#include "pal/os.hpp"
#include "pal/power.hpp"

namespace flint::sys {

struct DisplayClock {
    uint32_t seconds = 0u;  // seconds-of-day to display (0..86399)
    bool session = false;   // true while running on the fallback session clock
};

class UiClock {
public:
    DisplayClock sample(uint32_t now, uint32_t raw) {
        if (!initialized_) {
            initialized_ = true;
            last_change_ = now;
            anchor_ms_ = now;
            anchor_sec_ = (now / 1000u) % 86400u;
        }
        if (raw != UINT32_MAX && raw != raw_) {
            if (raw_ != UINT32_MAX) {
                advanced_ = true;
            }
            raw_ = raw;
            last_change_ = now;
            if (advanced_) {
                anchor_ms_ = now;
                anchor_sec_ = raw % 86400u;
            }
            fallback_ = false;
        } else if (raw == UINT32_MAX || now - last_change_ >= 3500u) {
            if (!fallback_ && !advanced_) {
                // A single frozen boot sample cannot establish wall time;
                // fall back to monotonic session uptime instead.
                anchor_ms_ = now;
                anchor_sec_ = (now / 1000u) % 86400u;
            }
            fallback_ = true;
        }
        if (!fallback_) {
            return {raw_ % 86400u, false};
        }
        const uint32_t elapsed = (now - anchor_ms_) / 1000u;
        anchor_ms_ += elapsed * 1000u;
        anchor_sec_ = (anchor_sec_ + elapsed) % 86400u;
        return {anchor_sec_, true};
    }

    // Re-anchor the session clock after a user clock edit so the displayed
    // time continues from the chosen wall time without touching the RTC.
    void set_session(uint32_t now, uint32_t sec) {
        anchor_ms_ = now;
        anchor_sec_ = sec % 86400u;
        advanced_ = true;
    }

private:
    uint32_t raw_ = UINT32_MAX;
    uint32_t last_change_ = 0u;
    uint32_t anchor_ms_ = 0u;
    uint32_t anchor_sec_ = 0u;
    bool initialized_ = false;
    bool advanced_ = false;
    bool fallback_ = false;
};

inline UiClock &ui_clock() {
    static UiClock clock;
    return clock;
}

// Single-sample convenience for UI tasks: reads OS ticks and the PAL RTC once.
inline DisplayClock sample_ui_clock() {
    const uint32_t now = flint::pal::os::ticks_ms();
    return ui_clock().sample(now, flint::pal::power::rtc_get_sec());
}

}  // namespace flint::sys
