/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_clkctrl.cpp
 * @brief STMP3770 clock-control driver implementation (up to 320 MHz + 3-tier DVFS/brownout).
 */

#include <limits.h>
#include "stmp_clkctrl.hpp"
#include "stmp_board.hpp"
#include "stmp_power.hpp"
#include "reg_model.hpp"
#include "debug.h"
#include "SystemConfig.h"

namespace {
constexpr uint32_t kClkPllLockTimeoutUs = 5000u;
constexpr uint32_t kClkBusyTimeoutIters = 100000u;
constexpr uint32_t kClkIsrBusyTimeoutIters = 2000u;

constexpr uint32_t kCpuDivMin = 1u;
constexpr uint32_t kCpuDivMax = 1023u;
constexpr uint32_t kHclkDivMin = 1u;
constexpr uint32_t kHclkDivMax = 31u;
constexpr uint32_t kCpuFracMin = 18u;
constexpr uint32_t kCpuFracMax = 35u;

uint32_t g_slowdown_depth = 0u;
volatile uint8_t g_boot_div_floor = 2u;
volatile uint8_t g_power_div_floor = 1u;
volatile uint8_t g_brownout_div_floor = 1u;
volatile uint8_t g_shutdown_div_floor = 1u;
volatile uint8_t g_display_div_floor = 1u;
uint32_t g_target_cpu_div = CPU_DIVIDE_NORMAL;

uint32_t __attribute__((target("arm"), noinline)) clkctrl_irq_save() {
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

void __attribute__((target("arm"), noinline)) clkctrl_irq_restore(uint32_t saved_cpsr) {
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

uint32_t clkctrl_min_div_locked() {
    uint32_t floor = kCpuDivMin;
    uint32_t b = g_boot_div_floor;
    uint32_t p = g_power_div_floor;
    uint32_t bo = g_brownout_div_floor;
    uint32_t sd = g_shutdown_div_floor;
    uint32_t dp = g_display_div_floor;

    if (b > floor) floor = b;
    if (p > floor) floor = p;
    if (bo > floor) floor = bo;
    if (sd > floor) floor = sd;
    if (dp > floor) floor = dp;
    if (floor > kCpuDivMax) floor = kCpuDivMax;
    return floor;
}

bool clkctrl_cpu_ref_ready(uint32_t mask, uint32_t timeout_iters) {
    uint32_t timeout = timeout_iters;
    while (((reg::CLKCTRL_CPU::rd() & mask) != 0u) && (--timeout > 0u)) {
        ;
    }
    return (reg::CLKCTRL_CPU::rd() & mask) == 0u;
}

void setCPUDivider_hw(uint32_t div, uint32_t timeout_iters, bool abort_if_busy) {
    uint32_t timeout = timeout_iters;
    while (reg::CLKCTRL_CPU::B().BUSY_REF_CPU && (--timeout > 0u)) {
        ;
    }
    if (abort_if_busy && (reg::CLKCTRL_CPU::B().BUSY_REF_CPU != 0u)) {
        return;
    }

    // Set new 1-bits first so DIV_CPU never drops to 0 or transiently overclocks.
    reg::CLKCTRL_CPU::set(reg::CLKCTRL_CPU_::DIV_CPU::val(div));
    timeout = timeout_iters;
    while (reg::CLKCTRL_CPU::B().BUSY_REF_CPU && (--timeout > 0u)) {
        ;
    }

    uint32_t clr_bits = reg::CLKCTRL_CPU::B().DIV_CPU ^ div;
    if (clr_bits != 0u) {
        reg::CLKCTRL_CPU::clr(reg::CLKCTRL_CPU_::DIV_CPU::val(clr_bits));
        timeout = timeout_iters;
        while (reg::CLKCTRL_CPU::B().BUSY_REF_CPU && (--timeout > 0u)) {
            ;
        }
    }
}

void setCPUDivider_locked(uint32_t div) {
    if (div < kCpuDivMin || div > kCpuDivMax) {
        return;
    }
    uint32_t floor = clkctrl_min_div_locked();
    if (div < floor) {
        div = floor;
    }
    if (reg::CLKCTRL_CPU::B().DIV_CPU == div) {
        return;
    }
    setCPUDivider_hw(div, kClkBusyTimeoutIters, false);
}

void setCPUDivider_isr_fast(uint32_t div) {
    if (div < kCpuDivMin || div > kCpuDivMax) {
        return;
    }
    if (reg::CLKCTRL_CPU::B().DIV_CPU >= div) {
        return;
    }
    setCPUDivider_hw(div, kClkIsrBusyTimeoutIters, true);
}
} // namespace

int g_slowdown_enable = 0;

// Defined here so SystemConfig.h stays out of stmp_clkctrl.hpp (avoids VERSION macro clash).
uint8_t Clk::min_cpu_frac_sd = CPU_DIVIDE_IDLE_INITIAL;

static void clkctrl_reapply_div_locked(uint8_t min_frac_sd) {
    uint32_t want = g_target_cpu_div;
    if ((g_slowdown_enable != 0) && (g_slowdown_depth > 0u)) {
        want = min_frac_sd;
    }
    setCPUDivider_locked(want);
}

inline void Clk::PLLEnable(bool enable) {
    if (enable) {
        reg::CLKCTRL_PLLCTRL0::set(reg::CLKCTRL_PLLCTRL0_::POWER::mask);
        uint32_t start = portBoardGetTime_us();
        while (reg::CLKCTRL_PLLCTRL1::B().LOCK == 0u) {
            if (static_cast<uint32_t>(portBoardGetTime_us() - start) >= kClkPllLockTimeoutUs) {
                break;
            }
        }
    } else {
        reg::CLKCTRL_PLLCTRL0::clr(reg::CLKCTRL_PLLCTRL0_::POWER::mask);
    }
}

void Clk::setHCLKDivider(uint32_t div) {
    if (div < kHclkDivMin || div > kHclkDivMax) {
        return;
    }

    uint32_t irq_state = clkctrl_irq_save();
    if (reg::CLKCTRL_HBUS::B().DIV != div) {
        uint32_t timeout = kClkBusyTimeoutIters;
        while (reg::CLKCTRL_HBUS::B().BUSY && (--timeout > 0u)) {
            ;
        }

        reg::CLKCTRL_HBUS::set(reg::CLKCTRL_HBUS_::DIV::val(div));
        timeout = kClkBusyTimeoutIters;
        while (reg::CLKCTRL_HBUS::B().BUSY && (--timeout > 0u)) {
            ;
        }

        uint32_t clr_bits = reg::CLKCTRL_HBUS::B().DIV ^ div;
        if (clr_bits != 0u) {
            reg::CLKCTRL_HBUS::clr(reg::CLKCTRL_HBUS_::DIV::val(clr_bits));
            timeout = kClkBusyTimeoutIters;
            while (reg::CLKCTRL_HBUS::B().BUSY && (--timeout > 0u)) {
                ;
            }
        }
    }
    clkctrl_irq_restore(irq_state);
}

void Clk::setSlowMinFrac(uint8_t frac) {
    if (frac > 14u || frac < 2u) {
        return;
    }
    uint32_t irq_state = clkctrl_irq_save();
    min_cpu_frac_sd = frac;
    clkctrl_irq_restore(irq_state);
}

bool Clk::isSlowdownEnabled() {
    return (g_slowdown_enable != 0);
}

int Clk::getSlowMode() {
    return g_slowdown_enable;
}

void Clk::enterSlow() {
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_enable != 0) {
        if (g_slowdown_depth < UINT32_MAX) {
            g_slowdown_depth++;
        }
        if (g_slowdown_depth == 1u) {
            setCPUDivider_locked(min_cpu_frac_sd);
        }
    }
    clkctrl_irq_restore(irq_state);
}

void Clk::exitSlow() {
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_enable == 0) {
        g_slowdown_depth = 0u;
        clkctrl_irq_restore(irq_state);
        return;
    }

    if (g_slowdown_depth > 0u) {
        g_slowdown_depth--;
    }

    if (g_slowdown_depth == 0u) {
        setCPUDivider_locked(g_target_cpu_div);
    }
    clkctrl_irq_restore(irq_state);
}

void Clk::exitSlowFromIsr() {
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_depth != 0u) {
        g_slowdown_depth = 0u;
        uint32_t floor = clkctrl_min_div_locked();
        uint32_t want = (g_target_cpu_div < floor) ? floor : g_target_cpu_div;
        if (reg::CLKCTRL_CPU::B().DIV_CPU != want) {
            setCPUDivider_hw(want, kClkIsrBusyTimeoutIters, true);
        }
    }
    clkctrl_irq_restore(irq_state);
}

void Clk::slowEnable(int mode) {
    uint32_t irq_state = clkctrl_irq_save();
    g_slowdown_enable = mode;
    if (g_slowdown_enable == 0) {
        g_slowdown_depth = 0u;
    }
    if (g_slowdown_depth == 0u) {
        setCPUDivider_locked(g_target_cpu_div);
    }
    clkctrl_irq_restore(irq_state);
}

void Clk::setCPUDivider(uint32_t div) {
    if (div < kCpuDivMin || div > kCpuDivMax) {
        return;
    }
    uint32_t irq_state = clkctrl_irq_save();
    g_target_cpu_div = div;
    setCPUDivider_locked(div);
    clkctrl_irq_restore(irq_state);
}

static void clkctrl_update_floor(volatile uint8_t *slot, uint32_t min_div, uint8_t min_frac_sd) {
    if (min_div < kCpuDivMin) {
        min_div = kCpuDivMin;
    } else if (min_div > 255u) {
        min_div = 255u;
    }
    uint32_t irq_state = clkctrl_irq_save();
    *slot = static_cast<uint8_t>(min_div);
    clkctrl_reapply_div_locked(min_frac_sd);
    clkctrl_irq_restore(irq_state);
}

void Clk::setBootFloor(uint32_t min_div) {
    clkctrl_update_floor(&g_boot_div_floor, min_div, min_cpu_frac_sd);
}

void Clk::setPowerFloor(uint32_t min_div) {
    clkctrl_update_floor(&g_power_div_floor, min_div, min_cpu_frac_sd);
}

void Clk::setShutdownFloor(uint32_t min_div) {
    clkctrl_update_floor(&g_shutdown_div_floor, min_div, min_cpu_frac_sd);
}

void Clk::setDisplayFloor(uint32_t min_div) {
    clkctrl_update_floor(&g_display_div_floor, min_div, min_cpu_frac_sd);
}

void Clk::setBrownoutFloorIsr(uint32_t min_div) {
    if (min_div < kCpuDivMin) {
        min_div = kCpuDivMin;
    } else if (min_div > 4u) {
        min_div = 4u;
    }
    if (min_div > g_brownout_div_floor) {
        g_brownout_div_floor = min_div;
    }
    uint32_t floor = clkctrl_min_div_locked();
    setCPUDivider_isr_fast(floor);
}

void Clk::brownoutThrottleIsr() {
    uint32_t cur = g_brownout_div_floor;
    uint32_t next = (cur < 3u) ? 3u : 4u;
    g_brownout_div_floor = next;
    uint32_t floor = clkctrl_min_div_locked();
    setCPUDivider_isr_fast(floor);
}

void Clk::clearBrownoutFloor() {
    uint32_t irq_state = clkctrl_irq_save();
    g_brownout_div_floor = kCpuDivMin;
    clkctrl_reapply_div_locked(min_cpu_frac_sd);
    clkctrl_irq_restore(irq_state);
}

uint32_t Clk::getEffectiveFloor() {
    return clkctrl_min_div_locked();
}

bool Clk::setCPUFracDivider(uint32_t div) {
    if (div < kCpuFracMin || div > kCpuFracMax) {
        return false;
    }

    uint32_t irq_state = clkctrl_irq_save();
    bool ok = false;

    volatile uint8_t *const cpu_frac_reg =
        reinterpret_cast<volatile uint8_t *>(reg::CLKCTRL_FRAC::address);
    const uint8_t cur = *cpu_frac_reg;
    const bool bypass = (reg::CLKCTRL_CLKSEQ::B().BYPASS_CPU != 0u);

    if (!clkctrl_cpu_ref_ready(reg::CLKCTRL_CPU_::BUSY_REF_XTAL::mask |
                                   reg::CLKCTRL_CPU_::BUSY_REF_CPU::mask,
                               kClkBusyTimeoutIters)) {
        goto out;
    }

    // Fast path: PLL frac already matches and CPU clock is not gated. A CPU left
    // on XTAL bypass still goes through staging so it lands back on the PLL.
    if (!bypass && (cur & 0x3Fu) == div && (cur & 0x80u) == 0u) {
        ok = true;
        goto out;
    }

    {
        reg::CLKCTRL_CLKSEQ::set(reg::CLKCTRL_CLKSEQ_::BYPASS_CPU::mask);
        if (!clkctrl_cpu_ref_ready(reg::CLKCTRL_CPU_::BUSY_REF_XTAL::mask,
                                   kClkBusyTimeoutIters)) {
            goto out;
        }

        const uint8_t prev = *cpu_frac_reg;
        // Byte write hits only CPUFRAC[5:0] and clears CLKGATECPU; it never
        // passes through an invalid divider or disturbs IO/PIX frac fields.
        *cpu_frac_reg = static_cast<uint8_t>(div & 0x3Fu);

        // CPU_STABLE toggles once the fractional phase divider output stabilizes.
        uint32_t polls = kClkBusyTimeoutIters;
        while (((*cpu_frac_reg ^ prev) & 0x40u) == 0u) {
            if (--polls == 0u) {
                goto out; // Stay on XTAL, never select an unverified PLL clock.
            }
        }
        if ((*cpu_frac_reg & 0x3Fu) != div) {
            goto out;
        }

        if (reg::CLKCTRL_PLLCTRL1::B().LOCK == 0u) {
            goto out; // PLL not locked: stay on the XTAL bypass.
        }
        reg::CLKCTRL_CLKSEQ::clr(reg::CLKCTRL_CLKSEQ_::BYPASS_CPU::mask);
        ok = clkctrl_cpu_ref_ready(reg::CLKCTRL_CPU_::BUSY_REF_CPU::mask,
                                   kClkBusyTimeoutIters);
        if (!ok) {
            // Failed switch: put the CPU back on the XTAL bypass explicitly.
            reg::CLKCTRL_CLKSEQ::set(reg::CLKCTRL_CLKSEQ_::BYPASS_CPU::mask);
        }
    }

out:
    clkctrl_irq_restore(irq_state);
    return ok;
}

void Clk::setCPU_HFreqDomain(bool enable) {
    uint32_t irq_state = clkctrl_irq_save();
    uint32_t timeout = kClkBusyTimeoutIters;

    if (enable) {
        reg::CLKCTRL_CLKSEQ::clr(reg::CLKCTRL_CLKSEQ_::BYPASS_CPU::mask);
        while (reg::CLKCTRL_CPU::B().BUSY_REF_CPU && (--timeout > 0u)) {
            ;
        }
    } else {
        reg::CLKCTRL_CLKSEQ::set(reg::CLKCTRL_CLKSEQ_::BYPASS_CPU::mask);
        while (reg::CLKCTRL_CPU::B().BUSY_REF_XTAL && (--timeout > 0u)) {
            ;
        }
    }

    clkctrl_irq_restore(irq_state);
}

inline void Clk::enableUSBClock(bool enable) {
    if (enable) {
        reg::CLKCTRL_PLLCTRL0::set(reg::CLKCTRL_PLLCTRL0_::EN_USB_CLKS::mask);
    } else {
        reg::CLKCTRL_PLLCTRL0::clr(reg::CLKCTRL_PLLCTRL0_::EN_USB_CLKS::mask);
    }
}

void Clk::init() {
    // Boot strictly inside STMP3770 datasheet specs: CPUFRAC=33 (261.82 MHz ref),
    // HBUS_DIV=2, DIV_CPU floor=2 -> 131 MHz / 65 MHz HCLK at boot until Power::completeBoot().
    g_boot_div_floor = 2u;
    g_power_div_floor = 2u;
    g_brownout_div_floor = 1u;
    g_shutdown_div_floor = 1u;
    g_display_div_floor = 1u;
    g_target_cpu_div = CPU_DIVIDE_NORMAL;

    PLLEnable(true);
    // Byte write to CLKCTRL_FRAC_CLR low byte clears only CLKGATECPU (bit 7).
    *reinterpret_cast<volatile uint8_t *>(reg::CLKCTRL_FRAC_CLR::address) = 0x80u;

    setCPUDivider(5u);
    setHCLKDivider(4u);

    setCPU_HFreqDomain(true);

    setHCLKDivider(2u);
    setCPUFracDivider(33u);

    // Keep DIV_CPU >= 2 during boot (131 MHz) until
    // LCD charge pump + FTL + System init complete and Power::completeBoot() runs.
    setCPUDivider(CPU_DIVIDE_NORMAL);

    enableUSBClock(true);

    // STMP3770 datasheet p. 83: set INTERRUPT_WAIT once at init so ARM926 WFI
    // gates CPU clock cleanly without non-atomic RMW races on CLKCTRL_CPU.
    reg::CLKCTRL_CPU::set(reg::CLKCTRL_CPU_::INTERRUPT_WAIT::mask);
}

void Clk::getCoreFreqDIV(uint32_t *CPU_DIV, uint32_t *CPU_Frac, uint32_t *HCLK_DIV) {
    if (CPU_DIV != nullptr) {
        *CPU_DIV = reg::CLKCTRL_CPU::B().DIV_CPU;
    }
    if (CPU_Frac != nullptr) {
        *CPU_Frac = reg::CLKCTRL_FRAC::B().CPUFRAC;
    }
    if (HCLK_DIV != nullptr) {
        *HCLK_DIV = reg::CLKCTRL_HBUS::B().DIV;
    }
}
