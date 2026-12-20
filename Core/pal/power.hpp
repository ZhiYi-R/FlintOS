/**
 * @file Core/pal/power.hpp
 * @brief Platform power, clocks, DVFS hints, RTC, thermal, and lifecycle abstraction
 */
#pragma once

#include <stdint.h>

namespace flint {
namespace pal {
namespace power {

enum class PerfHint : uint8_t {
    Idle = 0,
    Interactive = 1,
    Compute = 2,
};

struct PerfStatus {
    uint8_t tier;      // 1..3 (P1/P2/P3), 0 if unsupported
    uint8_t max_tier;  // 1..3 safe ceiling
    uint8_t busy_pct;  // 0..100
    uint8_t bo_count;  // Brownout clamp count (saturating at 15)
    uint16_t vddd_mv;  // Target VDDD in mV
};

uint32_t battery_mv();
uint32_t cpu_freq_mhz();
int32_t core_temp_c();

uint32_t rtc_get_sec();
void rtc_set_sec(uint32_t sec);

void set_power_save(char mode);
void set_usb_charge(bool enable);

void perf_hint_acquire(PerfHint hint);
void perf_hint_release(PerfHint hint);
void perf_pulse_interactive();
PerfStatus perf_status();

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
void power_off();
bool should_quit();

}  // namespace power
}  // namespace pal
}  // namespace flint
