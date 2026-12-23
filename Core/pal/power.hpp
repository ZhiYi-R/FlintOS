/**
 * @file Core/pal/power.hpp
 * @brief Platform power, clocks, DVFS policy/hints, RTC, thermal, and lifecycle abstraction
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint {
namespace pal {
namespace power {

enum class PowerPolicy : uint8_t {
    Max  = 0,  // Highest hardware-safe level
    Auto = 1,  // Dynamic on-demand frequency scaling
    Eco  = 2,  // Minimum sustained power level
};

inline constexpr PowerPolicy policy_from_config_char(char mode) {
    return (mode == 'S') ? PowerPolicy::Auto
                         : ((mode == 'L') ? PowerPolicy::Eco : PowerPolicy::Max);
}

enum class PerfHint : uint8_t {
    Idle = 0,
    Interactive = 1,
    Compute = 2,
};

struct PerfStatus {
    uint8_t level;      // 1..N current speed level (0 if unsupported)
    uint8_t max_level;  // 1..N current safe ceiling
    uint8_t busy_pct;   // 0..100 recent CPU busy %
};

struct BatteryStatus {
    uint32_t mv;          // 0 if unavailable / external-only
    bool external_power;  // true on USB / AC adapter
    bool low_battery;     // true when on battery below board's safe threshold
};

BatteryStatus battery_status();
uint32_t cpu_freq_mhz();
int32_t core_temp_c();

uint32_t rtc_get_sec();
void rtc_set_sec(uint32_t sec);

void set_power_policy(PowerPolicy policy);
void set_usb_charge(bool enable);

void perf_hint_acquire(PerfHint hint);
void perf_hint_release(PerfHint hint);
void perf_pulse_interactive();
PerfStatus perf_status();
// Optional port-owned diagnostic string (e.g. PMIC rail/BO counters); returns 0 if none.
size_t format_perf_detail(char *buf, size_t buf_size);

// Header stays C++11-compatible because CalcEngine.cpp / CasStubs.cpp include Giac headers under -std=c++11.
class ScopedPerfBoost {
public:
    explicit ScopedPerfBoost(PerfHint hint) : hint_(hint) {
        perf_hint_acquire(hint_);
    }
    ~ScopedPerfBoost() {
        perf_hint_release(hint_);
    }
    ScopedPerfBoost(const ScopedPerfBoost &) = delete;
    ScopedPerfBoost &operator=(const ScopedPerfBoost &) = delete;

private:
    PerfHint hint_;
};

void reboot();
// Returns false when the hardware refused/failed to cut power (caller may retry).
bool power_off();
bool standby();
bool should_quit();

}  // namespace power
}  // namespace pal
}  // namespace flint
