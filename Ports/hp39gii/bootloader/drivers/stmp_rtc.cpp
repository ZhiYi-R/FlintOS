/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_rtc.cpp
 * @brief STMP3770 RTC driver implementation.
 */

#include "stmp_rtc.hpp"
#include "stmp_board.hpp"

#include "reg_model.hpp"

namespace {
constexpr uint32_t kRtcSyncTimeoutUs = 50000u;
constexpr uint32_t kRtcBusyMask = reg::RTC_STAT_::NEW_REGS::mask | reg::RTC_STAT_::STALE_REGS::mask;

bool rtc_wait(uint32_t mask) {
    if (reg::RTC_CTRL::rd() & (reg::RTC_CTRL_::SFTRST::mask | reg::RTC_CTRL_::CLKGATE::mask)) {
        return false;
    }
    uint32_t start = portBoardGetTime_us();
    while ((reg::RTC_STAT::rd() & mask) != 0u) {
        if (static_cast<uint32_t>(portBoardGetTime_us() - start) >= kRtcSyncTimeoutUs) {
            return false;
        }
    }
    return true;
}
} // namespace

uint32_t Rtc::getSeconds() {
    (void)rtc_wait(reg::RTC_STAT_::STALE_REGS::mask);
    return reg::RTC_SECONDS::rd();
}

void Rtc::setSeconds(uint32_t s) {
    if (!rtc_wait(kRtcBusyMask)) {
        return;
    }
    reg::RTC_SECONDS::wr(s);
    (void)rtc_wait(kRtcBusyMask);
}

void Rtc::init() {
    if (!rtc_wait(kRtcBusyMask)) {
        if ((reg::RTC_CTRL::rd() & (reg::RTC_CTRL_::SFTRST::mask | reg::RTC_CTRL_::CLKGATE::mask)) ||
            (reg::RTC_STAT::rd() & reg::RTC_STAT_::NEW_REGS::mask)) {
            return;
        }
        if (reg::RTC_STAT::rd() & reg::RTC_STAT_::STALE_REGS::mask) {
            reg::RTC_CTRL::set(reg::RTC_CTRL_::FORCE_UPDATE::mask);
        }
        if (!rtc_wait(kRtcBusyMask)) {
            return;
        }
    }

    const uint32_t p0 = reg::RTC_PERSISTENT0::rd();
    uint32_t clear = p0 & reg::RTC_PERSISTENT0_::AUTO_RESTART::mask;
    if (reg::RTC_STAT::rd() & reg::RTC_STAT_::XTAL32768_PRESENT::mask) {
        if (p0 & reg::RTC_PERSISTENT0_::XTAL32_FREQ::mask) {
            reg::RTC_PERSISTENT0::clr(reg::RTC_PERSISTENT0_::XTAL32_FREQ::mask);
            if (!rtc_wait(kRtcBusyMask)) {
                return;
            }
        }
        if (!(p0 & reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask)) {
            reg::RTC_PERSISTENT0::set(reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask);
            if (!rtc_wait(kRtcBusyMask)) {
                return;
            }
        }
        if (!(p0 & reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask)) {
            reg::RTC_PERSISTENT0::set(reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask);
            if (!rtc_wait(kRtcBusyMask)) {
                return;
            }
        }
        clear |= p0 & reg::RTC_PERSISTENT0_::XTAL24MHZ_PWRUP::mask;
    }
    if (clear) {
        reg::RTC_PERSISTENT0::clr(clear);
        if (!rtc_wait(kRtcBusyMask)) {
            return;
        }
    }
    if (!(p0 & reg::RTC_PERSISTENT0_::DISABLE_PSWITCH::mask)) {
        reg::RTC_PERSISTENT0::set(reg::RTC_PERSISTENT0_::DISABLE_PSWITCH::mask);
        (void)rtc_wait(kRtcBusyMask);
    }
}

void Rtc::syncBeforePowerOff() {
    if (!rtc_wait(kRtcBusyMask)) {
        return;
    }
    if (reg::RTC_PERSISTENT0::rd() & reg::RTC_PERSISTENT0_::AUTO_RESTART::mask) {
        reg::RTC_PERSISTENT0::clr(reg::RTC_PERSISTENT0_::AUTO_RESTART::mask);
        (void)rtc_wait(kRtcBusyMask);
    }
}

// C entry points referenced from vectors.cpp, start.cpp, and stmp_power.cpp.
extern "C" uint32_t rtc_get_seconds(void) {
    return Rtc::getSeconds();
}

extern "C" void rtc_set_seconds(uint32_t s) {
    Rtc::setSeconds(s);
}

extern "C" void rtc_sync_before_poweroff(void) {
    Rtc::syncBeforePowerOff();
}
