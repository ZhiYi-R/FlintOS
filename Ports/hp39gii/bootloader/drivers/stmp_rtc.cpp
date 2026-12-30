/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_rtc.cpp
 * @brief STMP3770 RTC driver implementation.
 *
 * Boot bring-up is a non-blocking phase machine advanced by Rtc::service()
 * from the Main Thread: each call performs one state-machine step while IRQs
 * are masked (it may check several registers), and never polls the analog
 * domain.
 * getSeconds() reports UINT32_MAX while the seconds shadow is busy so
 * callers never publish a torn or stale time.
 */

#include "stmp_rtc.hpp"
#include "stmp_board.hpp"

#include "reg_model.hpp"

namespace {

constexpr uint32_t kRtcCopyUs = 10000u;      // master->shadow copy budget
constexpr uint32_t kRtcWriteUs = 50000u;     // persistent write budget
constexpr uint32_t kRtcStaleRetryUs = 10000u;// stale-only retry inside WaitIdle
constexpr uint32_t kRtcXtalSettleUs = 260000u;// 32.768 kHz crystal startup
constexpr uint32_t kRtcPollEscape = 4000000u;// independent escape if DIGCTL stalls
constexpr uint32_t kRtcClockLostUs = 3500000u;// seconds stuck this long -> not running

constexpr uint32_t kBlocked = reg::RTC_CTRL_::SFTRST::mask |
                              reg::RTC_CTRL_::CLKGATE::mask |
                              reg::RTC_CTRL_::SUPPRESS_COPY2ANALOG::mask;
constexpr uint32_t kNew = reg::RTC_STAT_::NEW_REGS::mask;
constexpr uint32_t kStale = reg::RTC_STAT_::STALE_REGS::mask;
constexpr uint32_t kBusy = kNew | kStale;
constexpr uint32_t kSecBusy = (0x80u << reg::RTC_STAT_::NEW_REGS::pos) |
                              (0x80u << reg::RTC_STAT_::STALE_REGS::pos);
// Wake/policy bits cleared for a clean power-off: normal PSWITCH wake
// threshold (DISABLE_PSWITCH deliberately cleared, never set), no auto
// restart, no 24 MHz standby draw, no alarm wake sources.
constexpr uint32_t kOffPolicy = reg::RTC_PERSISTENT0_::AUTO_RESTART::mask |
                                reg::RTC_PERSISTENT0_::DISABLE_PSWITCH::mask |
                                reg::RTC_PERSISTENT0_::XTAL24MHZ_PWRUP::mask |
                                reg::RTC_PERSISTENT0_::ALARM_EN::mask |
                                reg::RTC_PERSISTENT0_::ALARM_WAKE_EN::mask |
                                reg::RTC_PERSISTENT0_::ALARM_WAKE::mask;
// VerifyMux readback: mux+pwrup set, no policy/frequency bits pending.
constexpr uint32_t kMuxVerifyMask =
    kOffPolicy | reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask |
    reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask |
    reg::RTC_PERSISTENT0_::XTAL32_FREQ::mask;
constexpr uint32_t kMuxVerifyWant =
    reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask |
    reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask;

enum class Phase : uint8_t {
    Idle,
    WaitIdle,
    WaitCopy,
    WaitClear,
    WaitXtal,
    SettleXtal,
    WaitMux,
    VerifyMux,
};

Phase phase = Phase::Idle;
uint32_t phase_us = 0u;
uint32_t boot_clear = 0u;
bool owned = false;
bool clock_running = false;
bool boot_failed = false;
bool boot_suspect = false;
uint32_t last_sec = UINT32_MAX;
uint32_t last_progress_us = 0u;

uint32_t __attribute__((target("arm"), noinline)) rtc_irq_save() {
    uint32_t cpsr;
    uint32_t tmp;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(tmp)
        :
        : "memory"
    );
    return cpsr;
}

void __attribute__((target("arm"), noinline)) rtc_irq_restore(uint32_t saved_cpsr) {
    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0x80\n\t"
        "and %1, %1, #0x80\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(saved_cpsr)
        :
        : "memory"
    );
}

bool blocked() {
    return (reg::RTC_CTRL::rd() & kBlocked) != 0u;
}

// Bounded wait for STAT bits to clear. IRQs stay enabled; DIGCTL elapsed
// plus an independent poll cap bound the wait even if the clock stalls.
bool wait_stat(uint32_t mask, uint32_t budget_us) {
    const uint32_t start = portBoardGetTime_us();
    uint32_t polls = kRtcPollEscape;
    for (;;) {
        if (blocked()) {
            return false;
        }
        if ((reg::RTC_STAT::rd() & mask) == 0u) {
            return true;
        }
        if (--polls == 0u ||
            static_cast<uint32_t>(portBoardGetTime_us() - start) >= budget_us) {
            return false;
        }
    }
}

// Ask the master, not the shadow we just wrote. FORCE_UPDATE reloads all
// registers, so never issue it with a pending NEW write.
bool refresh_copy() {
    if (!wait_stat(kBusy, kRtcCopyUs) && (reg::RTC_STAT::rd() & kNew) &&
        !wait_stat(kBusy, kRtcWriteUs)) {
        return false;
    }
    if (blocked() || (reg::RTC_STAT::rd() & kNew)) {
        return false;
    }
    reg::RTC_CTRL::set(reg::RTC_CTRL_::FORCE_UPDATE::mask);
    return wait_stat(kBusy, kRtcCopyUs);
}

void enter_phase(Phase p, uint32_t now) {
    phase = p;
    phase_us = now;
}

// One non-blocking step of the boot bring-up. Caller holds the IRQ mask and
// owned == false. Never waits on the analog domain.
void boot_step(uint32_t now) {
    if (phase == Phase::Idle) {
        return;
    }

    if (phase == Phase::WaitIdle) {
        const uint32_t ctrl = reg::RTC_CTRL::rd();
        const uint32_t stat = reg::RTC_STAT::rd();
        if ((ctrl & kBlocked) == 0u && (stat & kNew) == 0u) {
            // No pending write: refresh once the shadow is clean, or after a
            // bounded stale-only wait. Never force over NEW or the gate.
            if ((stat & kStale) == 0u || now - phase_us >= kRtcStaleRetryUs) {
                reg::RTC_CTRL::set(reg::RTC_CTRL_::FORCE_UPDATE::mask);
                enter_phase(Phase::WaitCopy, now);
            }
        } else if (now - phase_us >= kRtcWriteUs) {
            boot_failed = true;
            phase = Phase::Idle;
        }
        return;
    }

    const bool usable = !blocked() && (reg::RTC_STAT::rd() & kBusy) == 0u;
    if (!usable) {
        // A late copy may complete during panel/FTL init: WaitCopy and the
        // crystal settle have no deadline; write phases bail after 50 ms.
        if (phase != Phase::WaitCopy && phase != Phase::SettleXtal &&
            now - phase_us >= kRtcWriteUs) {
            boot_failed = true;
            phase = Phase::Idle;
        }
        return;
    }

    const uint32_t p = reg::RTC_PERSISTENT0::rd();
    switch (phase) {
    case Phase::WaitCopy: {
        if ((p & kOffPolicy) != 0u) {
            boot_suspect = true;
        }
        if (reg::RTC_CTRL::rd() & reg::RTC_CTRL_::WATCHDOGEN::mask) {
            reg::RTC_CTRL::clr(reg::RTC_CTRL_::WATCHDOGEN::mask);
        }
        const bool has_32k =
            (reg::RTC_STAT::rd() & reg::RTC_STAT_::XTAL32768_PRESENT::mask) != 0u;
        boot_clear = kOffPolicy;
        if (has_32k) {
            boot_clear |= reg::RTC_PERSISTENT0_::XTAL32_FREQ::mask |
                          reg::RTC_PERSISTENT0_::LOWERBIAS::mask;
            if (!(p & reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask)) {
                boot_clear |= reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask;
            }
        }
        if ((p & boot_clear) != 0u) {
            reg::RTC_PERSISTENT0::clr(boot_clear);
        }
        enter_phase(Phase::WaitClear, now);
        break;
    }
    case Phase::WaitClear:
        if ((p & boot_clear) != 0u) {
            // Clear readback still shows bits; the deadline only bounds a
            // write that never lands, never a still-pending success.
            if (now - phase_us >= kRtcWriteUs) {
                boot_failed = true;
                phase = Phase::Idle;
            }
            break;
        }
        if ((reg::RTC_STAT::rd() & reg::RTC_STAT_::XTAL32768_PRESENT::mask) == 0u) {
            phase = Phase::Idle; // no 32.768 kHz crystal: 24 MHz while awake
            break;
        }
        if ((p & (reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask |
                  reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask)) ==
            (reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask |
             reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask)) {
            phase = Phase::Idle; // already on 32 kHz with mux selected
            break;
        }
        if ((p & reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask) == 0u) {
            reg::RTC_PERSISTENT0::set(reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask);
            enter_phase(Phase::WaitXtal, now);
        } else {
            enter_phase(Phase::SettleXtal, now);
        }
        break;
    case Phase::WaitXtal:
        if ((p & reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask) != 0u) {
            enter_phase(Phase::SettleXtal, now);
        } else if (now - phase_us >= kRtcWriteUs) {
            boot_failed = true;
            phase = Phase::Idle;
        }
        break;
    case Phase::SettleXtal:
        if (now - phase_us < kRtcXtalSettleUs) {
            break;
        }
        if ((p & reg::RTC_PERSISTENT0_::XTAL32KHZ_PWRUP::mask) == 0u) {
            phase = Phase::Idle;
            break;
        }
        reg::RTC_PERSISTENT0::set(reg::RTC_PERSISTENT0_::CLOCKSOURCE::mask);
        enter_phase(Phase::WaitMux, now);
        break;
    case Phase::WaitMux:
        // Ready always issues the readback refresh; the busy gate above is
        // the only deadline on a still-running copy.
        reg::RTC_CTRL::set(reg::RTC_CTRL_::FORCE_UPDATE::mask);
        enter_phase(Phase::VerifyMux, now);
        break;
    case Phase::VerifyMux:
        // Verify the mux actually landed: 32 kHz source+pwrup set and no
        // policy/frequency bits pending. Never re-write on each poll.
        if ((p & kMuxVerifyMask) == kMuxVerifyWant) {
            phase = Phase::Idle;
        } else if (now - phase_us >= kRtcWriteUs) {
            boot_failed = true;
            phase = Phase::Idle;
        }
        break;
    default:
        phase = Phase::Idle;
        break;
    }
}

} // namespace

void Rtc::init() {
    phase = Phase::WaitIdle;
    phase_us = portBoardGetTime_us();
    boot_clear = 0u;
    owned = false;
    clock_running = false;
    boot_failed = false;
    boot_suspect = (!blocked() && (reg::RTC_STAT::rd() & kBusy) == 0u &&
                    (reg::RTC_PERSISTENT0::rd() & kOffPolicy) != 0u);
    last_sec = UINT32_MAX;
    last_progress_us = 0u;
    service();
}

void Rtc::service() {
    const uint32_t now = portBoardGetTime_us();
    const uint32_t irq = rtc_irq_save();
    if (!owned) {
        boot_step(now);
        // Track real seconds progress for the shutdown fallback. A stuck or
        // unreadable counter downgrades clock_running; a fresh change proves it.
        const uint32_t sec = getSeconds();
        if (sec == UINT32_MAX) {
            clock_running = false;
            last_sec = UINT32_MAX;
        } else if (sec != last_sec) {
            clock_running = (last_sec != UINT32_MAX);
            last_sec = sec;
            last_progress_us = now;
        } else if (now - last_progress_us >= kRtcClockLostUs) {
            clock_running = false;
        }
    }
    rtc_irq_restore(irq);
}

uint32_t Rtc::getSeconds() {
    if (blocked() || (reg::RTC_STAT::rd() & kSecBusy) != 0u) {
        return UINT32_MAX;
    }
    const uint32_t sec = reg::RTC_SECONDS::rd();
    return (!blocked() && (reg::RTC_STAT::rd() & kSecBusy) == 0u) ? sec : UINT32_MAX;
}

void Rtc::setSeconds(uint32_t s) {
    const uint32_t irq = rtc_irq_save();
    if (!owned && !blocked() && (reg::RTC_STAT::rd() & kBusy) == 0u &&
        s != UINT32_MAX) {
        reg::RTC_SECONDS::wr(s);
        // Invalidate the progress probe: the new base must prove itself.
        clock_running = false;
        last_sec = UINT32_MAX;
    }
    rtc_irq_restore(irq);
}

void Rtc::preparePowerOff(bool user) {
    uint32_t irq = rtc_irq_save();
    if (owned) {
        rtc_irq_restore(irq);
        return;
    }
    owned = true;
    // Leave phase untouched: owned already bars boot_step, and a vetoed
    // ON/USB shutdown must not permanently cancel RTC initialization.
    rtc_irq_restore(irq);

    const uint32_t ctrl = reg::RTC_CTRL::rd();
    if ((ctrl & kBlocked) == 0u) {
        constexpr uint32_t kCtrlClr = reg::RTC_CTRL_::WATCHDOGEN::mask |
                                      reg::RTC_CTRL_::ALARM_IRQ_EN::mask |
                                      reg::RTC_CTRL_::ALARM_IRQ::mask |
                                      reg::RTC_CTRL_::ONEMSEC_IRQ_EN::mask |
                                      reg::RTC_CTRL_::ONEMSEC_IRQ::mask;
        if ((ctrl & kCtrlClr) != 0u) {
            reg::RTC_CTRL::clr(ctrl & kCtrlClr);
        }
        const uint32_t stat = reg::RTC_STAT::rd();
        // A failed boot transaction already timed out; do not force a copy
        // over pending NEW_REGS or wait through the same deadline again.
        if (boot_failed && (stat & kNew) != 0u) {
            irq = rtc_irq_save();
            owned = false;
            rtc_irq_restore(irq);
            return;
        }
        const uint32_t budget = user ? kRtcWriteUs : kRtcCopyUs;
        const bool suspect = boot_suspect &&
                             ((reg::RTC_PERSISTENT0::rd() & kOffPolicy) == 0u);
        // A suspect, starting, failed, or busy RTC gets one analog refresh on
        // the user path; the emergency path keeps its short copy deadline.
        const bool ok =
            (user && (suspect || boot_failed || phase != Phase::Idle ||
                      !clock_running || (stat & kBusy) != 0u))
                ? refresh_copy()
                : ((stat & kBusy) == 0u || wait_stat(kBusy, budget));
        if (ok) {
            // Clear wake/policy bits and verify against the analog domain,
            // retrying once after a refresh. Never write over pending NEW.
            for (unsigned retry = 0;
                 retry < 2u && !blocked() &&
                 (reg::RTC_STAT::rd() & kBusy) == 0u &&
                 (reg::RTC_PERSISTENT0::rd() & kOffPolicy) != 0u;
                 ++retry) {
                reg::RTC_PERSISTENT0::clr(kOffPolicy);
                if (!wait_stat(kBusy, budget) || !user || !refresh_copy()) {
                    break;
                }
            }
        } else if (user && !blocked() && (reg::RTC_STAT::rd() & kNew) == 0u) {
            // Stale-only fallback: clear policy without a forced copy and
            // wait for the pending NEW to land.
            reg::RTC_PERSISTENT0::clr(kOffPolicy);
            (void)wait_stat(kNew, budget);
        }
    }

    irq = rtc_irq_save();
    owned = false;
    rtc_irq_restore(irq);
}

// C entry points referenced from vectors.cpp.
extern "C" uint32_t rtc_get_seconds(void) {
    return Rtc::getSeconds();
}

extern "C" void rtc_set_seconds(uint32_t s) {
    Rtc::setSeconds(s);
}
