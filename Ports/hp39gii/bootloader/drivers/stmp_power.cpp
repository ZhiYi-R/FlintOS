/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_power.cpp
 * @brief STMP3770 power, adaptive DVFS, brownout protection, and charger implementation.
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "reg_model.hpp"
#include "reg_values.hpp"
#include "FTL_up.hpp"
#include "mtd_up.hpp"
#include "stmp_power.hpp"
#include "stmp_board.hpp"
#include "stmp_clkctrl.hpp"
#include "stmp_lradc.hpp"
#include "stmp_rtc.hpp"
#include "display_up.hpp"
#include "hid_bridge.hpp"
#include "keyboard_up.h"
#include "mmu.h"
#include "interrupt_up.h"
#include "tusb.h"
#include "hw_irq.h"
#include "debug.h"
#include "SystemConfig.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

extern bool g_chargeEnable;
extern TaskHandle_t pMainThread;
extern TaskHandle_t pSysTask;
extern TaskHandle_t pLLAPITask;
extern TaskHandle_t pLLIRQTask;
extern volatile uint32_t g_vm_status;
extern volatile bool g_vm_in_pagefault;
extern volatile bool g_llapi_fin;
void VMSuspend();
void VMResume();

namespace {
using flint::power::GovernorInput;
using flint::power::GovernorMode;
using flint::power::kOppTable;
using flint::power::opp_for;
using flint::power::PerfTier;
using flint::power::select_vddd_supply_mode;
using flint::power::SupplyMode;
using flint::power::target_vddd_for;
using flint::power::TurboGovernor;

constexpr uint32_t kPowerDcfuncvMax = 0x3FFu;
constexpr uint32_t kPowerVdddLowMv = 1200u;   // TRG=16 (131 MHz battery cruise, Table 4)
constexpr uint32_t kPowerVdddMidMv = 1300u;   // TRG=20 (262 MHz interactive & USB floor, Table 3/4)
constexpr uint32_t kPowerVdddHighMv = 1450u;  // TRG=26 (320 MHz turbo, Table 2 AbsMax!)
constexpr uint32_t kPowerVdddMaxMv = 1450u;   // Strict STMP3770 Table 2 AbsMax
constexpr uint32_t kPowerVdddBoOffset = 4u;   // 4 * 25 mV = 100 mV brownout offset
constexpr uint32_t kPowerBattBoLvl = 6u;      // 0.79 + 6 * 0.02 = 0.91 V (above Mode 1 ~0.90 V dropout)
constexpr uint32_t kPowerDcOkTimeoutUs = 500u;
constexpr uint32_t kPowerVddaTargetMv = 1800u;
constexpr uint32_t kPowerVddioTargetMv = 3300u;

constexpr uint32_t kPowerVddaTrgVal = (kPowerVddaTargetMv - 1500u) / 25u;
constexpr uint32_t kPowerVddioTrgVal = (kPowerVddioTargetMv - 2800u) / 25u;

constexpr uint32_t kPowerBattPresentMinMv = 400u;
constexpr uint32_t kPowerBattBootCutoffMv = 860u;   // dead-battery clean power-off threshold
constexpr uint32_t kPowerBattCriticalMv = 900u;
constexpr uint32_t kPowerBattBoShutdownMv = 1000u;
constexpr uint32_t kPowerBattHighEsrSagMv = 64u;    // loaded sag vs boot OCV -> weak pack
constexpr uint8_t  kPowerBoCooldownTicks = 50u; // 50 * 100 ms = 5 s

#if CONFIG_ENABLE_USB_CHARGING
constexpr uint32_t kPowerChargeCurrentSafe = 0x08u;     // 100 mA conservative
constexpr uint32_t kPowerChargeStopIlimitSafe = 0x02u;  // 20 mA cutoff
constexpr uint32_t kPowerChargeBattMinMv = 600u;
constexpr uint32_t kPowerChargeBattMaxMv = 1450u;
#endif

constexpr uint32_t kPowerCtrlAllEnirqMask =
    reg::POWER_CTRL_::ENIRQ_VDD5V_GT_VDDIO::mask |
    reg::POWER_CTRL_::ENIRQ_VBUS_VALID::mask |
    reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask |
    reg::POWER_CTRL_::ENIRQ_VDDA_BO::mask |
    reg::POWER_CTRL_::ENIRQ_VDDIO_BO::mask |
    reg::POWER_CTRL_::ENIRQBATT_BO::mask |
    reg::POWER_CTRL_::ENIRQ_DC_OK::mask |
    reg::POWER_CTRL_::ENIRQ_LINREG_OK::mask |
    reg::POWER_CTRL_::ENIRQ_PSWITCH::mask;

constexpr uint32_t kPowerCtrlAllIrqMask =
    reg::POWER_CTRL_::VDD5V_GT_VDDIO_IRQ::mask |
    reg::POWER_CTRL_::VBUSVALID_IRQ::mask |
    reg::POWER_CTRL_::VDDD_BO_IRQ::mask |
    reg::POWER_CTRL_::VDDA_BO_IRQ::mask |
    reg::POWER_CTRL_::VDDIO_BO_IRQ::mask |
    reg::POWER_CTRL_::BATT_BO_IRQ::mask |
    reg::POWER_CTRL_::DC_OK_IRQ::mask |
    reg::POWER_CTRL_::LINREG_OK_IRQ::mask |
    reg::POWER_CTRL_::PSWITCH_IRQ::mask;

constexpr uint32_t kUsbPhyPwdMask =
    reg::USBPHY_PWD_::RXPWDRX::mask |
    reg::USBPHY_PWD_::RXPWDDIFF::mask |
    reg::USBPHY_PWD_::RXPWD1PT1::mask |
    reg::USBPHY_PWD_::RXPWDENV::mask |
    reg::USBPHY_PWD_::TXPWDV2I::mask |
    reg::USBPHY_PWD_::TXPWDIBIAS::mask |
    reg::USBPHY_PWD_::TXPWDFS::mask;

// ISR-safe power event counters (never call INFO/printf from ISR context).
volatile uint32_t g_pwr_vdd5v_irq_cnt = 0;
volatile uint32_t g_pwr_vdd5v_droop_irq_cnt = 0;
volatile uint32_t g_pwr_vdda_bo_irq_cnt = 0;
volatile uint32_t g_pwr_vddd_bo_irq_cnt = 0;
volatile uint32_t g_pwr_vddio_bo_irq_cnt = 0;
volatile uint32_t g_pwr_batt_bo_irq_cnt = 0;
volatile uint32_t g_pwr_misc_irq_cnt = 0;

// Turbo DVFS governor and brownout recovery state.
TurboGovernor g_governor(GovernorMode::Max, PerfTier::P1_Cruise, SupplyMode::BattBoost);
PowerPerfLevel_t g_pwr_profile = PWR_PERF_LOW;
SupplyMode g_pwr_supply_mode = SupplyMode::BattBoost;
uint32_t g_pwr_vddd_target_mv = kPowerVdddMidMv;
uint32_t g_latest_batt_mv = 0u;
int32_t g_last_core_temp_c = 25;
volatile uint8_t g_last_busy_pct = 0u;
volatile uint32_t g_compute_refs = 0u;
volatile uint8_t g_interactive_pulse = 0u;
volatile uint8_t g_mode_dirty = 0u;
volatile uint8_t g_bo_clamped_cnt = 0u;
volatile uint32_t g_pwr_bo_seq = 0u;
uint32_t g_pwr_bo_seen_seq = 0u;
volatile uint8_t g_pwr_5v_change_pending = 0u;
uint8_t g_pwr_bo_cooldown_100ms = 0u;
uint8_t g_pwr_bo_recent_events = 0u;
uint8_t g_pwr_crit_bo_streak = 0u;
uint8_t g_pwr_using_5v_rail = 0u;
volatile bool g_in_standby = false;
volatile bool g_standby_abort = false;
volatile bool g_shutting_down = false;
uint32_t g_boot_ocv_mv = 0u;
bool g_boot_high_esr = false;
PerfTier g_boot_battery_cap = PerfTier::P3_Turbo;
bool g_boot_complete = false;
volatile bool g_system_first_frame = false;

uint32_t __attribute__((target("arm"), noinline)) power_irq_save() {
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

void __attribute__((target("arm"), noinline)) power_irq_restore(uint32_t saved_cpsr) {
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

uint32_t __attribute__((target("arm"), noinline)) power_read_cpsr() {
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}

uint32_t __attribute__((target("arm"), noinline)) power_disable_irqs() {
    uint32_t cpsr;
    uint32_t masked;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "mov %1, %0\n\t"
        "orr %1, %1, #0xC0\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(masked)
        :
        : "memory"
    );
    return cpsr;
}

void __attribute__((target("arm"), noinline)) power_restore_irq_fiq(uint32_t saved_cpsr) {
    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0xC0\n\t"
        "and %1, %1, #0xC0\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(saved_cpsr)
        :
        : "memory"
    );
}

bool power_in_safe_storage_task(TaskHandle_t *out_task = nullptr) {
    uint32_t cpsr = power_read_cpsr();
    uint32_t mode = cpsr & 0x1Fu;
    bool irq_enabled = ((cpsr & 0x80u) == 0u);
    if ((mode != 0x1Fu && mode != 0x10u) || !irq_enabled ||
        xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
        return false;
    }
    TaskHandle_t cur = xTaskGetCurrentTaskHandle();
    if (cur == nullptr) {
        return false;
    }
    const char *name = pcTaskGetName(nullptr);
    if (name == nullptr ||
        strcmp(name, "FTL Svc") == 0 ||
        strcmp(name, "MTD Svc") == 0) {
        return false;
    }
    if (out_task != nullptr) {
        *out_task = cur;
    }
    return true;
}

// Returns true only when FTL::sync() actually ran and succeeded in a safe
// task context. Standby ignores the result; the user power-off path requires it.
bool power_safe_ftl_sync() {
    if (power_in_safe_storage_task() && Ftl::isInited()) {
        return Ftl::sync() == 0;
    }
    return false;
}

void power_safe_lcd_sleep(bool sleep) {
    uint32_t cpsr = power_read_cpsr();
    uint32_t mode = cpsr & 0x1Fu;
    bool irq_enabled = ((cpsr & 0x80u) == 0u);

    if ((mode == 0x1Fu || mode == 0x10u) &&
        irq_enabled &&
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
        (xTaskGetCurrentTaskHandle() != nullptr)) {
        const char *name = pcTaskGetName(nullptr);
        if (name != nullptr && strcmp(name, "Display Svc") != 0) {
            Display::setSleep(sleep, true);
        }
    }
}

bool power_raw_has_usb() {
    return (reg::POWER_STS::rd() &
            (reg::POWER_STS_::VBUSVALID::mask |
             reg::POWER_STS_::VBUSVALID_STATUS::mask |
             reg::POWER_STS_::VDD5V_GT_VDDIO::mask)) != 0u;
}

bool power_has_valid_5v() {
    return (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) &&
           (reg::POWER_STS::B().VDD5V_FAULT == 0u);
}

// Require LINREG_OK when a battery is present so boards that spuriously assert
// VDD5V_GT_VDDIO with LINREG_OK=0 stay on battery DCDC and retain BO guards.
bool power_on_5v_supply(uint32_t batt_mv) {
    return power_has_valid_5v() &&
           (batt_mv < kPowerBattPresentMinMv || reg::POWER_STS::B().LINREG_OK != 0u);
}

// Only an active USB session on valid 5V or USB-only (no-battery) power can
// veto battery power-off. Unplugging or a spurious 5V comparator cannot trap it.
bool power_off_protected() {
    const uint32_t batt_mv = Board::getBatteryVoltage_mv();
    if (batt_mv < kPowerBattPresentMinMv && power_raw_has_usb()) {
        return true;
    }
    if (!power_on_5v_supply(batt_mv)) {
        return false;
    }
    return hid_bridge_maintenance() || tud_mounted();
}

// Physical ON key (Bank0 Pin14) or PMU PSWITCH wake assertion.
bool power_wake_asserted() {
    return (((reg::PINCTRL_DIN0::rd() >> 14u) & 1u) != 0u) ||
           ((reg::POWER_STS::rd() & reg::POWER_STS_::PSWITCH::mask) != 0u);
}

// Wait up to 750 ms for a decaying 5V input to settle before PWD.
void power_settle_rail() {
    for (unsigned n = 0u; n < 75u; ++n) {
        if (!power_raw_has_usb() || power_off_protected() || Lradc::isVbusLow()) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// Successful PWD never returns. Runs with IRQ+FIQ masked: MMIO only.
__attribute__((target("arm"), noinline)) void power_try_cut(bool user) {
    if (reg::POWER_CTRL::rd() & reg::POWER_CTRL_::CLKGATE::mask) {
        reg::POWER_CTRL::clr(reg::POWER_CTRL_::CLKGATE::mask);
    }
    for (unsigned attempt = 0u; attempt < 4u; ++attempt) {
        if (user && power_off_protected()) {
            return;
        }
        if (user && power_wake_asserted()) {
            return;
        }
        // Single atomic 32-bit write: UNLOCK=0x3E77 and PWD=1 (PWD_OFF stays 0).
        reg::POWER_RESET::wr(
            reg::POWER_RESET_::UNLOCK::val(reg::POWER_RESET_sym::UNLOCK__KEY) |
            reg::POWER_RESET_::PWD::mask);
        mmu_drain_buffer();
        const uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
        for (unsigned n = 0u; n < 1000000u; ++n) {
            if (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= 50000u) {
                break;
            }
        }
    }
}

void power_align_5v_polarities();

// Cut controllable 5V-side linear regulators, OTG comparators, and active
// USBPHY power rails when on battery DCDC to eliminate backfeed during PWD.
// Must run with IRQ+FIQ masked so neither TinyUSB nor PMU IRQs race with it.
__attribute__((noinline)) void power_quiesce_and_cut(bool user) {
    const bool usbphy_active =
        (reg::USBPHY_CTRL::rd() &
         (reg::USBPHY_CTRL_::SFTRST::mask | reg::USBPHY_CTRL_::CLKGATE::mask)) == 0u;
    uint32_t saved_usbphy_pwd = 0u;
    if (usbphy_active) {
        saved_usbphy_pwd = reg::USBPHY_PWD::rd();
        reg::USBPHY_PWD::set(kUsbPhyPwdMask);
    }

    const bool batt_dcdc = !power_off_protected() &&
        ((reg::POWER_5VCTRL::rd() & reg::POWER_5VCTRL_::ENABLE_DCDC::mask) != 0u) &&
        (reg::POWER_STS::B().DC_OK != 0u);
    const uint32_t saved_5v = reg::POWER_5VCTRL::rd();
    const uint32_t saved_vddd = reg::POWER_VDDDCTRL::rd();
    const uint32_t saved_vdda = reg::POWER_VDDACTRL::rd();
    if (batt_dcdc) {
        if (reg::POWER_VDDDCTRL::B().DISABLE_FET == 0u) {
            reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 0;
        }
        if (reg::POWER_VDDACTRL::B().DISABLE_FET == 0u) {
            reg::POWER_VDDACTRL::B().ENABLE_LINREG = 0;
        }
        reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::OTG_PWRUP_CMPS::mask);
        reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ILIMIT_EQ_ZERO::mask);
        portDelayus(2000u);
    }
    power_try_cut(user);
    if (batt_dcdc) {
        reg::POWER_VDDDCTRL::wr(saved_vddd);
        reg::POWER_VDDACTRL::wr(saved_vdda);
        reg::POWER_5VCTRL::wr(saved_5v);
    }
    if (usbphy_active) {
        reg::USBPHY_PWD::wr(saved_usbphy_pwd);
    }
}

// Battery power-off sequence. Always returns false if PWD did not occur.
bool power_do_battery_poweroff(bool user, bool allow_sync_bypass) {
    if (user && power_off_protected()) {
        return false;
    }
    uint32_t irq_state = power_irq_save();
    if (g_shutting_down) {
        power_irq_restore(irq_state);
        return false;
    }
    g_shutting_down = true;
    power_irq_restore(irq_state);

    reg::POWER_CHARGE::clr(reg::POWER_CHARGE_::BATTCHRG_I::mask |
                           reg::POWER_CHARGE_::STOP_ILIMIT::mask |
                           reg::POWER_CHARGE_::ENABLE_FAULT_DETECT::mask);
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
    g_chargeEnable = false;
    Clk::setShutdownFloor(CPU_DIVIDE_PWRSAVE);

    bool vm_suspended = false;
    TaskHandle_t cur = nullptr;
    if (power_in_safe_storage_task(&cur) &&
        cur != pSysTask && cur != pLLAPITask && cur != pLLIRQTask &&
        g_vm_status == VM_STATUS_RUNNING) {
        for (unsigned w = 0u; w < 50u && (g_vm_in_pagefault || !g_llapi_fin); ++w) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        VMSuspend();
        vm_suspended = (g_vm_status == VM_STATUS_SUSPEND);
    }

    const bool synced = power_safe_ftl_sync();
    if (!user || synced || allow_sync_bypass) {
        Rtc::preparePowerOff(user);
        bool keys_ok = true;
        if (user) {
            unsigned up = 0u;
            bool saw_wake = false;
            bool ever_up = false;
            unsigned need = 6u;
            unsigned limit = 100u;
            for (unsigned i = 0u; i < limit; ++i) {
                if (power_wake_asserted()) {
                    saw_wake = true;
                    need = 30u; // 150 ms continuous quiet release against dome bounce
                    up = 0u;
                } else {
                    ever_up = true;
                    if (saw_wake && limit < 400u) {
                        limit = 400u;
                    }
                    if (++up >= need) {
                        break;
                    }
                }
                vTaskDelay(pdMS_TO_TICKS(5));
            }
            keys_ok = (up >= need) && ever_up;
        }
        if (keys_ok && user) {
            power_settle_rail();
            if (power_off_protected() || power_wake_asserted()) {
                keys_ok = false;
            }
        }
        if (keys_ok && !power_off_protected()) {
            if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
                for (unsigned w = 0u; w < 100u && Mtd::isBusy(); ++w) {
                    vTaskDelay(pdMS_TO_TICKS(5));
                }
            }
            Display::powerOff();

            irq_state = power_disable_irqs();
            const uint32_t saved_ctrl_en = reg::POWER_CTRL::rd() & kPowerCtrlAllEnirqMask;
            reg::POWER_CTRL::clr(kPowerCtrlAllEnirqMask | kPowerCtrlAllIrqMask);
            power_quiesce_and_cut(user);
            power_align_5v_polarities();
            reg::POWER_CTRL::clr(kPowerCtrlAllIrqMask);
            if (saved_ctrl_en != 0u) {
                reg::POWER_CTRL::set(saved_ctrl_en);
            }
            power_restore_irq_fiq(irq_state);

            Display::cancelPowerOff();
        }
    }

    if (vm_suspended) {
        VMResume();
    }
    Clk::setShutdownFloor(1u);
    irq_state = power_irq_save();
    g_shutting_down = false;
    power_irq_restore(irq_state);
    return false;
}

uint32_t power_calc_dcfuncv(uint32_t v_num1_mv, uint32_t v_num2_mv,
                            uint32_t v_den_hi_mv, uint32_t v_den_lo_mv) {
    if (v_den_hi_mv <= v_den_lo_mv) {
        return kPowerDcfuncvMax;
    }
    uint32_t num = 4u * v_num1_mv * v_num2_mv;
    uint32_t den = (v_den_hi_mv - v_den_lo_mv) * 25u;
    uint32_t val = num / den;
    if (val > kPowerDcfuncvMax) {
        val = kPowerDcfuncvMax;
    }
    return val;
}

PowerPerfLevel_t power_tier_to_legacy(PerfTier tier) {
    if (tier == PerfTier::P3_Turbo) {
        return PWR_PERF_HIGH;
    }
    if (tier == PerfTier::P2_Interactive) {
        return PWR_PERF_MID;
    }
    return PWR_PERF_LOW;
}

PerfTier power_legacy_to_tier(PowerPerfLevel_t prof) {
    if (prof == PWR_PERF_HIGH) {
        return PerfTier::P3_Turbo;
    }
    if (prof == PWR_PERF_MID) {
        return PerfTier::P2_Interactive;
    }
    return PerfTier::P1_Cruise;
}

void power_update_batt_brownout_pwdn(bool has_5v, uint32_t batt_mv) {
    // Table 1129: PWDN_BATTBRNOUT=1 powers down if battery brownout hits without 5V.
    // Keep 1 when no battery is present (USB-only unplug shuts down cleanly); clear to 0
    // when a real battery is present so BATT_BO_IRQ throttles gracefully instead.
    reg::POWER_BATTMONITOR::B().PWDN_BATTBRNOUT =
        (!has_5v && batt_mv >= kPowerBattPresentMinMv) ? 0u : 1u;
}

void power_apply_supply_mode(SupplyMode mode) {
    if (mode == SupplyMode::LinReg5V) {
        reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDACTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDDCTRL::B().LINREG_FROM_BATT = 0;
        reg::POWER_VDDDCTRL::B().LINREG_OFFSET = 0;
        reg::POWER_VDDDCTRL::B().DISABLE_STEPPING = 1;
        if (!::g_chargeEnable) {
            reg::POWER_VDDDCTRL::B().DISABLE_FET = 1;
            reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        }
    } else if (mode == SupplyMode::BattLinReg) {
        // Table 1111 Mode 1 rule: when BATT > VDDD+100mV, drop via battery linear regulator.
        reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDDCTRL::B().LINREG_OFFSET = 0;
        reg::POWER_VDDDCTRL::B().LINREG_FROM_BATT = 1;
        reg::POWER_VDDDCTRL::B().DISABLE_STEPPING = 1;
        reg::POWER_VDDDCTRL::B().DISABLE_FET = 1;
    } else {
        reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDDCTRL::B().LINREG_OFFSET = 2;
        reg::POWER_VDDDCTRL::B().LINREG_FROM_BATT = 0;
        reg::POWER_VDDDCTRL::B().DISABLE_STEPPING = 0;
        reg::POWER_VDDDCTRL::B().DISABLE_FET = 0;
    }
    g_pwr_supply_mode = mode;
}

uint32_t power_vddd_mv_to_trg(uint32_t mv) {
    if (mv <= 800u) {
        return 0u;
    }
    uint32_t trg = (mv - 800u) / 25u;
    if (trg > 26u) {
        trg = 26u; // Strict Table 2 AbsMax: 1.45 V (0x1A)
    }
    return trg;
}

void power_wait_dc_ok(uint32_t timeout_us) {
    uint32_t start = portBoardGetTime_us();
    while (reg::POWER_STS::B().DC_OK == 0u) {
        if (static_cast<uint32_t>(portBoardGetTime_us() - start) >= timeout_us) {
            break;
        }
    }
}

void power_set_vddd_and_dcfuncv(uint32_t target_mv, SupplyMode supply_mode) {
    const uint32_t min_mv = (supply_mode == SupplyMode::LinReg5V) ? kPowerVdddMidMv : kPowerVdddLowMv;
    if (target_mv < min_mv) target_mv = min_mv;
    if (target_mv > kPowerVdddMaxMv) target_mv = kPowerVdddMaxMv;

    uint32_t dst_trg = power_vddd_mv_to_trg(target_mv);
    uint32_t cur_trg = reg::POWER_VDDDCTRL::B().TRG;
    bool rearm_bo = ((reg::POWER_CTRL::rd() & reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask) != 0u);

    if (rearm_bo) {
        reg::POWER_CTRL::clr(reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask);
    }

    // Leaving BattLinReg -> BattBoost must re-enable boost FET before stepping TRG up.
    if (g_pwr_supply_mode != supply_mode && supply_mode == SupplyMode::BattBoost) {
        power_apply_supply_mode(SupplyMode::BattBoost);
    }

    reg::POWER_VDDDCTRL::B().BO_OFFSET = kPowerVdddBoOffset;

    // Step VDDD by 25 mV every 100 us to minimize boost inrush spikes.
    while (cur_trg != dst_trg) {
        if (cur_trg < dst_trg) {
            cur_trg++;
        } else {
            cur_trg--;
        }
        reg::POWER_VDDDCTRL::wr((reg::POWER_VDDDCTRL::rd() & ~reg::POWER_VDDDCTRL_::TRG::mask) |
                                reg::POWER_VDDDCTRL_::TRG::val(cur_trg));
        portDelayus(100);
    }

    power_wait_dc_ok(kPowerDcOkTimeoutUs);

    // Entering BattLinReg / LinReg5V happens after stepping VDDD down.
    if (g_pwr_supply_mode != supply_mode) {
        power_apply_supply_mode(supply_mode);
        power_wait_dc_ok(kPowerDcOkTimeoutUs);
    }

    uint32_t dcfuncv_vddd = power_calc_dcfuncv(
        target_mv, kPowerVddaTargetMv,
        kPowerVddaTargetMv, target_mv);
    uint32_t dcfuncv_vddio = power_calc_dcfuncv(
        kPowerVddioTargetMv, kPowerVddaTargetMv,
        kPowerVddioTargetMv, target_mv);

    reg::POWER_DCFUNCV::wr(reg::POWER_DCFUNCV_::VDDD::val(dcfuncv_vddd) |
                           reg::POWER_DCFUNCV_::VDDIO::val(dcfuncv_vddio));
    g_pwr_vddd_target_mv = target_mv;

    if (rearm_bo) {
        portDelayus(100);
        if ((reg::POWER_STS::rd() & reg::POWER_STS_::VDDD_BO::mask) == 0u) {
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::VDDD_BO_IRQ::mask);
            reg::POWER_CTRL::set(reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask);
        }
    }
}

void power_arm_healthy_bo_irqs(bool has_5v, uint32_t batt_mv) {
    uint32_t sts = reg::POWER_STS::rd();
    uint32_t clr_irq = 0u;
    uint32_t set_en = 0u;

    if ((sts & reg::POWER_STS_::VDDD_BO::mask) == 0u) {
        clr_irq |= reg::POWER_CTRL_::VDDD_BO_IRQ::mask;
        set_en |= reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask;
    }
    if ((sts & reg::POWER_STS_::VDDA_BO::mask) == 0u) {
        clr_irq |= reg::POWER_CTRL_::VDDA_BO_IRQ::mask;
        set_en |= reg::POWER_CTRL_::ENIRQ_VDDA_BO::mask;
    }
    if ((sts & reg::POWER_STS_::VDDIO_BO::mask) == 0u) {
        clr_irq |= reg::POWER_CTRL_::VDDIO_BO_IRQ::mask;
        set_en |= reg::POWER_CTRL_::ENIRQ_VDDIO_BO::mask;
    }

    if (!has_5v && batt_mv >= kPowerBattCriticalMv && ((sts & reg::POWER_STS_::BATT_BO::mask) == 0u)) {
        clr_irq |= reg::POWER_CTRL_::BATT_BO_IRQ::mask;
        set_en |= reg::POWER_CTRL_::ENIRQBATT_BO::mask;
    } else {
        reg::POWER_CTRL::clr(reg::POWER_CTRL_::ENIRQBATT_BO::mask);
    }

    if (clr_irq != 0u) {
        reg::POWER_CTRL::clr(clr_irq);
    }
    if (set_en != 0u) {
        reg::POWER_CTRL::set(set_en);
    }
}

// True when the CPU divider verifiably sits at or above the OPP floor and the
// clock reference finished switching. Rail lowers may only happen then.
bool power_cpu_div_floor_ok(uint32_t min_div) {
    return reg::CLKCTRL_CPU::B().DIV_CPU >= min_div &&
           reg::CLKCTRL_CPU::B().BUSY_REF_CPU == 0u;
}

bool power_apply_tier_hw(PerfTier next, uint32_t target_mv, SupplyMode supply_mode,
                          bool update_clock) {
    if (!update_clock) {
        power_apply_supply_mode(supply_mode);
        power_set_vddd_and_dcfuncv(target_mv, supply_mode);
        g_pwr_profile = power_tier_to_legacy(next);
        g_governor.sync_applied_tier(next, g_pwr_supply_mode);
        return true;
    }

    const PerfTier cur = power_legacy_to_tier(g_pwr_profile);
    const auto &opp = opp_for(next);

    if (next == cur) {
        if (!Clk::setCPUFracDivider(opp.cpu_frac)) {
            return false; // clock unverified on XTAL: leave rails untouched
        }
        Clk::setPowerFloor(opp.div_floor);
        bool vddd_or_supply_changed = (target_mv != g_pwr_vddd_target_mv) ||
                                      (supply_mode != g_pwr_supply_mode);
        // A same-tier rail lower (e.g. USB->battery VDDD) is only safe once
        // the CPU divider verifiably sits at the OPP floor.
        if (vddd_or_supply_changed &&
            (target_mv >= g_pwr_vddd_target_mv ||
             power_cpu_div_floor_ok(opp.div_floor))) {
            power_set_vddd_and_dcfuncv(target_mv, supply_mode);
        } else {
            vddd_or_supply_changed = false;
        }
        g_governor.sync_applied_tier(next, g_pwr_supply_mode);
        return vddd_or_supply_changed;
    }

    if (static_cast<uint8_t>(next) < static_cast<uint8_t>(cur)) {
        // Downgrade: verify the slower clock before lowering VDDD.
        Clk::setPowerFloor(opp.div_floor);
        if (!Clk::setCPUFracDivider(opp.cpu_frac)) {
            return false;
        }
        if (!power_cpu_div_floor_ok(opp.div_floor)) {
            return false; // divider never reached the floor: keep the rail up
        }
        power_set_vddd_and_dcfuncv(target_mv, supply_mode);
        g_pwr_profile = power_tier_to_legacy(next);
        g_governor.sync_applied_tier(next, g_pwr_supply_mode);
        return true;
    }

    // Upgrade: raise VDDD first, wait for rail settle, verify no BO (live
    // status plus any IRQ that fired during the raise), then raise clock.
    const uint32_t prev_mv = g_pwr_vddd_target_mv;
    const SupplyMode prev_supply = g_pwr_supply_mode;
    const uint32_t bo_seq_snap = g_pwr_bo_seq;
    power_set_vddd_and_dcfuncv(target_mv, supply_mode);
    portDelayus(200);
    const uint32_t sts = reg::POWER_STS::rd();
    if (((sts & (reg::POWER_STS_::VDDD_BO::mask | reg::POWER_STS_::VDDIO_BO::mask)) != 0u) ||
        (!Power::hasExternal5V() && (sts & reg::POWER_STS_::BATT_BO::mask) != 0u) ||
        (g_pwr_bo_seq != bo_seq_snap)) {
        g_bo_clamped_cnt = (g_bo_clamped_cnt < 255u) ? static_cast<uint8_t>(g_bo_clamped_cnt + 1u) : 255u;
        power_set_vddd_and_dcfuncv(prev_mv, prev_supply);
        g_governor.sync_applied_tier(cur, g_pwr_supply_mode);
        return false;
    }

    if (!Clk::setCPUFracDivider(opp.cpu_frac)) {
        // Clock switch failed: keep the raised rail. A failed transition
        // cannot prove the hardware stayed on XTAL, so dropping VDDD now
        // could brownout whatever clock state actually resulted.
        g_governor.sync_applied_tier(cur, g_pwr_supply_mode);
        return false;
    }
    Clk::setPowerFloor(opp.div_floor);
    g_pwr_profile = power_tier_to_legacy(next);
    g_governor.sync_applied_tier(next, g_pwr_supply_mode);
    return true;
}

void power_align_5v_polarities() {
    if (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) {
        reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_VDD5V_GT_VDDIO::mask);
    } else {
        reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_VDD5V_GT_VDDIO::mask);
    }

    if (reg::POWER_STS::B().VBUSVALID != 0u) {
        reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_VBUSVALID::mask);
    } else {
        reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_VBUSVALID::mask);
    }
}

void power_handle_bo_irq(uint32_t irq_mask, uint32_t en_mask,
                         volatile uint32_t *cnt) {
    *cnt = *cnt + 1u;
    Clk::brownoutThrottleIsr();
    g_pwr_bo_seq = g_pwr_bo_seq + 1u;
    // Unconditionally mask this BO IRQ until the service100ms cooldown
    // re-arms healthy rails; a transient level check can miss re-triggers.
    reg::POWER_CTRL::clr(irq_mask | en_mask);
}
} // namespace

bool g_chargeEnable = false;

static void power_ack_5v_irqs(uint32_t ctrl) {
    uint32_t clr_mask = 0u;

    if ((ctrl & reg::POWER_CTRL_::VDD5V_GT_VDDIO_IRQ::mask) != 0u) {
        if (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) {
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_VDD5V_GT_VDDIO::mask);
        } else {
            reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_VDD5V_GT_VDDIO::mask);
            // 5V disconnected: power down charger, re-enable battery DC-DC, and throttle.
            reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
            g_chargeEnable = false;
            reg::POWER_VDDDCTRL::B().DISABLE_FET = 0;
            reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
            Clk::setBrownoutFloorIsr(2u);
        }
        g_pwr_5v_change_pending = 1u;
        clr_mask |= reg::POWER_CTRL_::VDD5V_GT_VDDIO_IRQ::mask;
    }

    if ((ctrl & reg::POWER_CTRL_::VBUSVALID_IRQ::mask) != 0u) {
        if (reg::POWER_STS::B().VBUSVALID != 0u) {
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_VBUSVALID::mask);
        } else {
            reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_VBUSVALID::mask);
            reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
            g_chargeEnable = false;
        }
        g_pwr_5v_change_pending = 1u;
        clr_mask |= reg::POWER_CTRL_::VBUSVALID_IRQ::mask;
    }

    if (clr_mask != 0u) {
        reg::POWER_CTRL::clr(clr_mask);
    }
}

void Power::chargeEnable(bool enable) {
    if (g_shutting_down) {
        return;
    }
#if CONFIG_ENABLE_USB_CHARGING
    bool has_5v = power_has_valid_5v();

    if (enable) {
        if (!has_5v) {
            reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
            g_chargeEnable = false;
            return;
        }

        uint32_t batt_mv = Board::getBatteryVoltage_mv();
        if (batt_mv < kPowerChargeBattMinMv || batt_mv >= kPowerChargeBattMaxMv) {
            reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
            g_chargeEnable = false;
            return;
        }

        reg::POWER_CHARGE::set(reg::POWER_CHARGE_::USE_EXTERN_R::mask |
                               reg::POWER_CHARGE_::ENABLE_FAULT_DETECT::mask);
        reg::POWER_CHARGE::clr(reg::POWER_CHARGE_::CHRG_STS_OFF::mask |
                               reg::POWER_CHARGE_::BATTCHRG_I::mask |
                               reg::POWER_CHARGE_::STOP_ILIMIT::mask);
        reg::POWER_CHARGE::set(reg::POWER_CHARGE_::BATTCHRG_I::val(kPowerChargeCurrentSafe) |
                               reg::POWER_CHARGE_::STOP_ILIMIT::val(kPowerChargeStopIlimitSafe));

        reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDACTRL::B().ENABLE_LINREG = 1;
        reg::POWER_VDDDCTRL::B().DISABLE_FET = 0;
        reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        reg::POWER_CHARGE::clr(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
        g_chargeEnable = true;
        g_mode_dirty = 1u;
    } else {
        reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
        g_chargeEnable = false;
        g_mode_dirty = 1u;

        if (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) {
            reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
            reg::POWER_VDDACTRL::B().ENABLE_LINREG = 1;
            reg::POWER_VDDDCTRL::B().DISABLE_FET = 1;
            reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        }
    }
#else
    (void)enable;
    g_chargeEnable = false;
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
#endif
}

uint32_t Power::getChargeStatus() {
#if CONFIG_ENABLE_USB_CHARGING
    if (g_chargeEnable &&
        (reg::POWER_STS::B().VDD5V_GT_VDDIO != 0u) &&
        (reg::POWER_CHARGE::B().PWD_BATTCHRG == 0u) &&
        (reg::POWER_STS::B().CHRGSTS != 0u)) {
        return 1u;
    }
    return 0u;
#else
    return 0u;
#endif
}

bool Power::hasExternal5V() {
    return power_on_5v_supply(Board::getBatteryVoltage_mv());
}

bool Power::hasUsbVbus() {
    return power_raw_has_usb();
}

int Power::getMode() {
    uint32_t irq_state = power_irq_save();
    GovernorMode m = g_governor.mode();
    power_irq_restore(irq_state);
    return (m == GovernorMode::Eco) ? 2 : ((m == GovernorMode::Auto) ? 1 : 0);
}

void Power::requestWakeFromStandby() {
    g_standby_abort = true;
}

bool Power::isInStandby() {
    return g_in_standby;
}

void Power::enterStandby() {
    if (g_in_standby || (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)) {
        return;
    }
    const char *name = (xTaskGetCurrentTaskHandle() != nullptr) ? pcTaskGetName(nullptr) : nullptr;
    if (name != nullptr && (strcmp(name, "Keys Svc") == 0 || strcmp(name, "Display Svc") == 0)) {
        return;
    }

    g_standby_abort = false;
    g_in_standby = true;

    power_safe_ftl_sync(); // result ignored in standby; user path requires it
    const int saved_mode = Power::getMode();
    const int saved_slow = Clk::getSlowMode();

    power_safe_lcd_sleep(true);

    Clk::slowEnable(2);
    Power::setMode(2);
    (void)Power::serviceBoostNow();

    // Wait for trigger keys (e.g. Shift+ON or ON+F3) to be released before arming wake.
    for (uint32_t waited = 0u; waited < 2000u && !g_standby_abort && key_any_down(); waited += 20u) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    key_vm_fifo_clear();

    const uint32_t start_seq = key_get_press_seq();
    uint32_t no_5v_streak = 0u;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(40));
        if (g_standby_abort) {
            break;
        }
        if (!Power::hasExternal5V()) {
            no_5v_streak++;
            if (no_5v_streak >= 3u) {
                // Reset at threshold so a vetoed emergency cut cannot retrigger
                // on every subsequent single sample; it breaks out anyway.
                no_5v_streak = 0u;
                // Emergency cut: only returns if it failed or USB came back;
                // either way fall through to the standby wake/restore tail.
                (void)Power::emergencyPowerOff();
                break;
            }
        } else {
            no_5v_streak = 0u;
        }
        if (key_get_press_seq() != start_seq) {
            break;
        }
    }

    if (!g_standby_abort) {
        for (uint32_t waited = 0u; waited < 400u && !g_standby_abort && key_any_down(); waited += 20u) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    key_vm_fifo_clear();

    Clk::slowEnable(saved_slow);
    Power::setMode(saved_mode);
    (void)Power::serviceBoostNow();
    if (pMainThread != nullptr && xTaskGetCurrentTaskHandle() != pMainThread) {
        xTaskNotifyGive(pMainThread);
    }

    power_safe_lcd_sleep(false);
    g_in_standby = false;
}

bool Power::powerOff() {
    if (Power::hasExternal5V()) {
        Power::enterStandby();
        return true; // woke from (or completed) valid-USB standby
    }
    return power_do_battery_poweroff(true, false);
}

bool Power::forcePowerOff() {
    if (Power::hasExternal5V()) {
        Power::enterStandby();
        return true;
    }
    return power_do_battery_poweroff(true, true);
}

bool Power::emergencyPowerOff() {
    if (Power::hasExternal5V()) {
        return false;
    }
    return power_do_battery_poweroff(false, true);
}

bool Power::isShuttingDown() {
    return g_shutting_down;
}

void Power::noteFirstSystemFrame() {
    g_system_first_frame = true;
}

void Power::noteBootLoad() {
    (void)Lradc::convCh(7, 4);
    portDelayus(50);
    const uint32_t loaded_mv = Board::getBatteryVoltage_mv();
    if (power_on_5v_supply(loaded_mv)) {
        g_boot_ocv_mv = 0u;
        return;
    }
    g_latest_batt_mv = loaded_mv;
    if (flint::power::boot_battery_sag(g_boot_ocv_mv, loaded_mv)) {
        g_boot_high_esr = true;
    }
    if (g_pwr_bo_seq != 0u ||
        (g_boot_high_esr && loaded_mv < TurboGovernor::kBattDownMidMv)) {
        g_boot_battery_cap =
            flint::power::min_tier(g_boot_battery_cap, PerfTier::P1_Cruise);
    } else if (g_boot_high_esr) {
        g_boot_battery_cap =
            flint::power::min_tier(g_boot_battery_cap, PerfTier::P2_Interactive);
    }
}

bool Power::isFastBootOk() {
    if (g_pwr_bo_seq != 0u || g_pwr_5v_change_pending != 0u ||
        g_boot_high_esr || g_shutting_down) {
        return false;
    }
    const bool on_5v = Power::hasExternal5V();
    uint32_t bo_mask = reg::POWER_STS_::VDDD_BO::mask |
                       reg::POWER_STS_::VDDA_BO::mask |
                       reg::POWER_STS_::VDDIO_BO::mask;
    if (!on_5v) {
        bo_mask |= reg::POWER_STS_::BATT_BO::mask;
    }
    if ((reg::POWER_STS::rd() & bo_mask) != 0u) {
        return false;
    }
    if (on_5v) {
        return reg::POWER_STS::B().LINREG_OK != 0u;
    }
    return Board::getBatteryVoltage_mv() >= 1300u;
}

bool Power::canUnlockBoot() {
    return g_system_first_frame && isFastBootOk();
}

bool Power::needsDisplayThrottle() {
    const uint32_t mv = Board::getBatteryVoltage_mv();
    if (power_on_5v_supply(mv)) {
        return false;
    }
    return g_shutting_down || g_boot_high_esr ||
           (g_pwr_bo_seq != g_pwr_bo_seen_seq) ||
           (mv >= TurboGovernor::kBattPresentMinMv &&
            mv < TurboGovernor::kBattUpHighMv);
}

void Power::init() {
    reg::POWER_CTRL::clr(reg::POWER_CTRL_::CLKGATE::mask);

    // Keep all power IRQs masked until rails are configured and settled.
    reg::POWER_CTRL::clr(kPowerCtrlAllEnirqMask);

    // Sample battery voltage via LRADC (already initialized) before choosing DVFS tier.
    (void)Lradc::convCh(7, 4);
    portDelayus(50);
    uint32_t batt_mv = Board::getBatteryVoltage_mv();
    bool has_5v = power_has_valid_5v();
    bool on_5v = power_on_5v_supply(batt_mv);
    // Confirmed dead battery on two ADC reads with no genuine 5V supply:
    // quiesce regulators and attempt PWD before RTOS/FTL/RTC start.
    if (!on_5v && batt_mv >= kPowerBattPresentMinMv && batt_mv < kPowerBattBootCutoffMv) {
        (void)Lradc::convCh(7, 4);
        portDelayus(50);
        batt_mv = Board::getBatteryVoltage_mv();
        has_5v = power_has_valid_5v();
        on_5v = power_on_5v_supply(batt_mv);
        if (!on_5v && batt_mv >= kPowerBattPresentMinMv && batt_mv < kPowerBattBootCutoffMv) {
            reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
            g_chargeEnable = false;
            const uint32_t saved = power_disable_irqs();
            power_quiesce_and_cut(false);
            power_restore_irq_fiq(saved);
        }
    }
    g_boot_ocv_mv = on_5v ? 0u : batt_mv;
    g_boot_high_esr = false;
    g_boot_battery_cap = PerfTier::P3_Turbo;
    g_boot_complete = false;
    g_system_first_frame = false;
    g_latest_batt_mv = batt_mv;
    const PerfTier init_tier = PerfTier::P1_Cruise;
    const uint16_t init_vddd_mv = target_vddd_for(init_tier, on_5v);
    const SupplyMode init_supply =
        select_vddd_supply_mode(on_5v, batt_mv, init_vddd_mv, SupplyMode::BattBoost);

    portDelayus(100);

    reg::POWER_DCLIMITS::wr(
        (reg::POWER_DCLIMITS::rd() & ~(reg::POWER_DCLIMITS_::POSLIMIT_BOOST::mask |
                                       reg::POWER_DCLIMITS_::POSLIMIT_BUCK::mask |
                                       reg::POWER_DCLIMITS_::NEGLIMIT::mask)) |
        reg::POWER_DCLIMITS_::POSLIMIT_BOOST::val(0xF) |
        reg::POWER_DCLIMITS_::POSLIMIT_BUCK::val(0xF) |
        reg::POWER_DCLIMITS_::NEGLIMIT::val(0x6F));

    reg::POWER_5VCTRL::B().EN_BATT_PULLDN = 1;
    reg::POWER_5VCTRL::B().DCDC_XFER = 1;
    reg::POWER_5VCTRL::B().ENABLE_ILIMIT = 0;
    reg::POWER_LOOPCTRL::B().EN_RCSCALE = 2;
    reg::POWER_LOOPCTRL::B().DC_C = 0;

    reg::POWER_5VCTRL::B().OTG_PWRUP_CMPS = 1;
    reg::POWER_5VCTRL::B().VBUSVALID_5VDETECT = 1;
    reg::POWER_5VCTRL::B().ILIMIT_EQ_ZERO = 0;
    reg::POWER_5VCTRL::B().PWDN_5VBRNOUT = 0;

    has_5v = power_has_valid_5v();
    on_5v = power_on_5v_supply(batt_mv);
    g_pwr_using_5v_rail = on_5v ? 1u : 0u;
    if (on_5v) {
        reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
    } else {
        reg::POWER_5VCTRL::set(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
        if (has_5v) {
            g_pwr_5v_change_pending = 1u;
        }
    }

    portDelayus(100);

    reg::POWER_BATTMONITOR::B().BRWNOUT_LVL = kPowerBattBoLvl; // 0.91 V (above Mode 1 ~0.90 V dropout)
    reg::POWER_BATTMONITOR::B().BRWNOUT_PWD = 0;
    reg::POWER_BATTMONITOR::B().EN_BATADJ = 1;
    power_update_batt_brownout_pwdn(on_5v, batt_mv);

    // Charger starts powered down in all configurations.
    g_chargeEnable = false;
#if CONFIG_ENABLE_USB_CHARGING
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask |
                           reg::POWER_CHARGE_::USE_EXTERN_R::mask |
                           reg::POWER_CHARGE_::ENABLE_FAULT_DETECT::mask);
    reg::POWER_CHARGE::clr(reg::POWER_CHARGE_::CHRG_STS_OFF::mask |
                           reg::POWER_CHARGE_::BATTCHRG_I::mask |
                           reg::POWER_CHARGE_::STOP_ILIMIT::mask);
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::BATTCHRG_I::val(kPowerChargeCurrentSafe) |
                           reg::POWER_CHARGE_::STOP_ILIMIT::val(kPowerChargeStopIlimitSafe));
#else
    reg::POWER_CHARGE::clr(reg::POWER_CHARGE_::BATTCHRG_I::mask |
                           reg::POWER_CHARGE_::STOP_ILIMIT::mask |
                           reg::POWER_CHARGE_::CHRG_STS_OFF::mask);
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask |
                           reg::POWER_CHARGE_::USE_EXTERN_R::mask);
#endif

    portDelayus(600);

    reg::POWER_VDDDCTRL::B().ENABLE_LINREG = 1;
    reg::POWER_VDDACTRL::B().ENABLE_LINREG = 1;
    reg::POWER_VDDDCTRL::B().ALKALINE_CHARGE = 0;

    g_governor.init(on_5v, batt_mv, init_tier, init_supply);
    (void)power_apply_tier_hw(init_tier, init_vddd_mv, init_supply, false);
    portDelayus(200);
    reg::POWER_VDDACTRL::wr((reg::POWER_VDDACTRL::rd() & ~reg::POWER_VDDACTRL_::TRG::mask) |
                            reg::POWER_VDDACTRL_::TRG::val(kPowerVddaTrgVal));
    portDelayus(200);
    reg::POWER_VDDIOCTRL::wr((reg::POWER_VDDIOCTRL::rd() & ~reg::POWER_VDDIOCTRL_::TRG::mask) |
                             reg::POWER_VDDIOCTRL_::TRG::val(kPowerVddioTrgVal));
    portDelayus(200);

    INFO("PWR p=%u bat=%lu 5V=%u vd=%lu\n",
         static_cast<unsigned int>(g_pwr_profile),
         static_cast<unsigned long>(batt_mv),
         static_cast<unsigned int>(on_5v),
         static_cast<unsigned long>(g_pwr_vddd_target_mv));

    reg::POWER_CTRL::clr(kPowerCtrlAllIrqMask);
    power_align_5v_polarities();
    reg::POWER_CTRL::clr(reg::POWER_CTRL_::VDD5V_GT_VDDIO_IRQ::mask |
                         reg::POWER_CTRL_::VBUSVALID_IRQ::mask);

    reg::POWER_CTRL::set(reg::POWER_CTRL_::ENIRQ_VDD5V_GT_VDDIO::mask |
                         reg::POWER_CTRL_::ENIRQ_VBUS_VALID::mask);
    power_arm_healthy_bo_irqs(on_5v, batt_mv);

    portEnableIRQ(HW_IRQ_VDD5V, true);
    portEnableIRQ(HW_IRQ_VDD18_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDD_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDIO_BRNOUT, true);
    portEnableIRQ(HW_IRQ_BATT_BRNOUT, true);
    portEnableIRQ(63, true);
}

PowerPerfLevel_t Power::getProfile() {
    return g_pwr_profile;
}

uint32_t Power::getVdddTargetMv() {
    return g_pwr_vddd_target_mv;
}

void Power::getBrownoutCounts(uint32_t *vddd, uint32_t *vddio,
                              uint32_t *vdda, uint32_t *batt) {
    if (vddd != nullptr) *vddd = g_pwr_vddd_bo_irq_cnt;
    if (vddio != nullptr) *vddio = g_pwr_vddio_bo_irq_cnt;
    if (vdda != nullptr) *vdda = g_pwr_vdda_bo_irq_cnt;
    if (batt != nullptr) *batt = g_pwr_batt_bo_irq_cnt;
}

void Power::completeBoot() {
    if (g_shutting_down) {
        return;
    }
    // Fresh loaded sample: latch the boot sag/ESR battery cap before the
    // governor steps up or the boot clock floor is released.
    noteBootLoad();
    uint32_t batt_mv = g_latest_batt_mv;
    bool on_5v = power_on_5v_supply(batt_mv);
    power_update_batt_brownout_pwdn(on_5v, batt_mv);

    bool bo_happened = (g_pwr_bo_seq != g_pwr_bo_seen_seq);
    if (bo_happened) {
        g_pwr_bo_seen_seq = g_pwr_bo_seq;
        g_pwr_bo_cooldown_100ms = kPowerBoCooldownTicks;
    }

    GovernorInput in{};
    in.has_5v = on_5v;
    in.charging = g_chargeEnable;
    in.batt_mv = batt_mv;
    in.core_temp_c = g_last_core_temp_c;
    in.busy_pct = 100u;
    in.compute_refs = g_compute_refs;
    in.bo_occurred = bo_happened;
    in.bo_cooldown_active = (g_pwr_bo_cooldown_100ms > 0u);
    in.boot_battery_cap = g_boot_battery_cap;

    auto dec = g_governor.step100ms(in);
    const bool applied =
        power_apply_tier_hw(dec.target_tier, dec.target_vddd_mv, dec.supply_mode, true);
    if (!applied && !on_5v && dec.target_tier == PerfTier::P3_Turbo) {
        g_boot_battery_cap =
            flint::power::min_tier(g_boot_battery_cap, PerfTier::P2_Interactive);
        in.boot_battery_cap = g_boot_battery_cap;
        const auto fallback = g_governor.evaluateFastBoost(in);
        (void)power_apply_tier_hw(fallback.target_tier, fallback.target_vddd_mv,
                                  fallback.supply_mode, true);
    }
    Clk::setBootFloor(1u);
    power_arm_healthy_bo_irqs(on_5v, batt_mv);
    g_boot_complete = true;
}

void Power::setMode(int mode) {
    uint32_t irq_state = power_irq_save();
    GovernorMode gmode = (mode == 2) ? GovernorMode::Eco
                                     : ((mode == 1) ? GovernorMode::Auto : GovernorMode::Max);
    g_governor.set_mode(gmode);
    g_mode_dirty = 1u;
    power_irq_restore(irq_state);
}

bool Power::onPerfHintIsr(uint32_t op) {
    uint32_t irq_state = power_irq_save();
    bool wake = false;
    if (op == 0u) {
        if (g_compute_refs > 0u) {
            g_compute_refs = g_compute_refs - 1u;
        }
    } else if (op == 1u) {
        if (g_compute_refs < 0xFFFFu) {
            g_compute_refs = g_compute_refs + 1u;
        }
        if (g_governor.mode() == GovernorMode::Auto &&
            static_cast<uint8_t>(g_governor.active_tier()) <
                static_cast<uint8_t>(g_governor.safe_ceiling())) {
            wake = true;
        }
    } else if (op == 2u) {
        g_interactive_pulse = 1u;
        if (g_governor.mode() == GovernorMode::Auto &&
            g_governor.active_tier() < PerfTier::P2_Interactive &&
            g_governor.safe_ceiling() >= PerfTier::P2_Interactive) {
            wake = true;
        }
    }
    power_irq_restore(irq_state);
    return wake;
}

bool Power::serviceBoostNow() {
    if (g_shutting_down || !g_boot_complete) {
        return false; // never let a pre-boot hint unlock Turbo indirectly
    }
    uint32_t irq_state = power_irq_save();
    bool pulse = (g_interactive_pulse != 0u);
    uint32_t refs = g_compute_refs;
    bool mode_dirty = (g_mode_dirty != 0u);
    g_interactive_pulse = 0u;
    g_mode_dirty = 0u;
    power_irq_restore(irq_state);

    if (!pulse && refs == 0u && !mode_dirty) {
        return false;
    }

    bool on_5v = Power::hasExternal5V();
    GovernorInput in{};
    in.has_5v = on_5v;
    in.charging = g_chargeEnable;
    in.batt_mv = g_latest_batt_mv;
    in.core_temp_c = g_last_core_temp_c;
    in.busy_pct = g_last_busy_pct;
    in.compute_refs = refs;
    in.interactive_pulse = pulse;
    in.bo_occurred = false;
    in.bo_cooldown_active = (g_pwr_bo_cooldown_100ms > 0u);
    in.boot_battery_cap = g_boot_battery_cap;

    auto dec = g_governor.evaluateFastBoost(in);
    return power_apply_tier_hw(dec.target_tier, dec.target_vddd_mv, dec.supply_mode, true);
}

bool Power::service100ms(uint32_t busy_pct, int32_t core_temp_c) {
    if (g_shutting_down) {
        return false;
    }
    bool changed = false;
    const uint8_t busy_clamped = (busy_pct > 100u) ? 100u : static_cast<uint8_t>(busy_pct);
    g_last_busy_pct = busy_clamped;
    g_last_core_temp_c = core_temp_c;

    if (g_pwr_using_5v_rail != 0u && !Power::hasExternal5V()) {
        g_pwr_5v_change_pending = 1u;
    }

    if (g_pwr_5v_change_pending != 0u) {
        const uint32_t batt_mv_hint = Board::getBatteryVoltage_mv();
        uint32_t irq_state = power_irq_save();
        g_pwr_5v_change_pending = 0u;
        bool has_5v_now = power_has_valid_5v();
        bool on_5v_now = has_5v_now &&
            (batt_mv_hint < kPowerBattPresentMinMv || reg::POWER_STS::B().LINREG_OK != 0u);
        if (on_5v_now) {
            if (!::g_chargeEnable) {
                reg::POWER_VDDDCTRL::B().DISABLE_FET = 1;
                reg::POWER_5VCTRL::clr(reg::POWER_5VCTRL_::ENABLE_DCDC::mask);
            }
        } else {
            if (g_pwr_using_5v_rail != 0u ||
                (reg::POWER_5VCTRL::rd() & reg::POWER_5VCTRL_::ENABLE_DCDC::mask) == 0u) {
                power_apply_supply_mode(SupplyMode::BattBoost);
            }
            if (has_5v_now) {
                g_pwr_5v_change_pending = 1u;
            }
        }
        power_irq_restore(irq_state);

        if (on_5v_now) {
            g_pwr_using_5v_rail = 1u;
            g_pwr_bo_recent_events = 0u;
            g_pwr_crit_bo_streak = 0u;
            g_pwr_bo_cooldown_100ms = 0u;
            g_boot_high_esr = false;
            g_boot_battery_cap = PerfTier::P3_Turbo;
            g_boot_ocv_mv = 0u;
            g_latest_batt_mv = Board::getBatteryVoltage_mv();
            power_update_batt_brownout_pwdn(true, g_latest_batt_mv);
            Clk::clearBrownoutFloor();
            power_arm_healthy_bo_irqs(true, g_latest_batt_mv);
            changed = true;
        } else if (!has_5v_now || g_pwr_using_5v_rail != 0u) {
            g_pwr_using_5v_rail = 0u;
            (void)Lradc::convCh(7, 2);
            g_latest_batt_mv = Board::getBatteryVoltage_mv();
            power_update_batt_brownout_pwdn(false, g_latest_batt_mv);
            if (g_pwr_bo_cooldown_100ms < 10u) {
                g_pwr_bo_cooldown_100ms = 10u;
            }
            power_arm_healthy_bo_irqs(false, g_latest_batt_mv);
            changed = true;
        }
    }

    bool on_5v = Power::hasExternal5V();
    bool bo_occurred = false;
    uint32_t bo_seq = g_pwr_bo_seq;
    if (bo_seq != g_pwr_bo_seen_seq) {
        uint32_t delta = bo_seq - g_pwr_bo_seen_seq;
        g_pwr_bo_seen_seq = bo_seq;
        g_pwr_bo_cooldown_100ms = kPowerBoCooldownTicks;
        uint32_t total = static_cast<uint32_t>(g_pwr_bo_recent_events) + delta;
        g_pwr_bo_recent_events = (total > 250u) ? 250u : static_cast<uint8_t>(total);
        bo_occurred = true;
        g_bo_clamped_cnt = (g_bo_clamped_cnt < 255u) ? static_cast<uint8_t>(g_bo_clamped_cnt + 1u) : 255u;
        changed = true;
    }

    const bool monitor_crit = !on_5v &&
        (g_pwr_bo_cooldown_100ms > 0u ||
         g_governor.active_tier() != PerfTier::P3_Turbo ||
         g_boot_high_esr ||
         (reg::POWER_STS::rd() & reg::POWER_STS_::BATT_BO::mask) != 0u);
    if (monitor_crit) {
        (void)Lradc::convCh(7, 1);
        uint32_t batt_mv = Board::getBatteryVoltage_mv();
        g_latest_batt_mv = batt_mv;
        bool crit_batt = (reg::POWER_STS::B().BATT_BO != 0u) ||
                         (batt_mv >= kPowerBattPresentMinMv && batt_mv < kPowerBattCriticalMv) ||
                         (g_pwr_bo_recent_events >= 3u &&
                          batt_mv >= kPowerBattPresentMinMv &&
                          batt_mv < kPowerBattBoShutdownMv);
        if (crit_batt) {
            g_pwr_crit_bo_streak++;
            if (g_pwr_crit_bo_streak >= 3u) {
                g_pwr_crit_bo_streak = 0u;
                (void)Power::emergencyPowerOff();
            }
        } else {
            g_pwr_crit_bo_streak = 0u;
        }
    } else {
        g_pwr_crit_bo_streak = 0u;
    }

    if (g_pwr_bo_cooldown_100ms > 0u) {
        g_pwr_bo_cooldown_100ms--;
        if (g_pwr_bo_cooldown_100ms == 0u) {
            uint32_t sts = reg::POWER_STS::rd();
            uint32_t bo_mask = reg::POWER_STS_::VDDD_BO::mask |
                               reg::POWER_STS_::VDDIO_BO::mask |
                               reg::POWER_STS_::VDDA_BO::mask;
            if (!on_5v) {
                bo_mask |= reg::POWER_STS_::BATT_BO::mask;
            }
            if ((sts & bo_mask) == 0u) {
                Clk::clearBrownoutFloor();
                g_pwr_bo_recent_events = 0u;
                power_arm_healthy_bo_irqs(on_5v, Board::getBatteryVoltage_mv());
                changed = true;
            } else {
                g_pwr_bo_cooldown_100ms = 10u;
            }
        }
    }

    uint32_t irq_state = power_irq_save();
    bool pulse = (g_interactive_pulse != 0u);
    uint32_t refs = g_compute_refs;
    g_interactive_pulse = 0u;
    g_mode_dirty = 0u;
    power_irq_restore(irq_state);

    GovernorInput in{};
    in.has_5v = on_5v;
    in.charging = g_chargeEnable;
    in.batt_mv = g_latest_batt_mv;
    in.core_temp_c = core_temp_c;
    in.busy_pct = busy_clamped;
    in.compute_refs = refs;
    in.interactive_pulse = pulse;
    in.bo_occurred = bo_occurred;
    in.bo_cooldown_active = (g_pwr_bo_cooldown_100ms > 0u);
    in.boot_battery_cap = g_boot_battery_cap;

    auto dec = g_governor.step100ms(in);
    changed |= power_apply_tier_hw(dec.target_tier, dec.target_vddd_mv, dec.supply_mode, true);
    return changed;
}

bool Power::updateForBattery(uint32_t batt_mv) {
    if (g_shutting_down || !g_boot_complete) {
        return false;
    }
    bool on_5v = power_on_5v_supply(batt_mv);
    g_latest_batt_mv = batt_mv;
    power_update_batt_brownout_pwdn(on_5v, batt_mv);

    if (g_pwr_bo_cooldown_100ms == 0u) {
        power_arm_healthy_bo_irqs(on_5v, batt_mv);
    }

    GovernorInput in{};
    in.has_5v = on_5v;
    in.charging = g_chargeEnable;
    in.batt_mv = batt_mv;
    in.core_temp_c = g_last_core_temp_c;
    in.busy_pct = g_last_busy_pct;
    in.compute_refs = g_compute_refs;
    in.bo_occurred = false;
    in.bo_cooldown_active = (g_pwr_bo_cooldown_100ms > 0u);
    in.boot_battery_cap = g_boot_battery_cap;

    const PerfTier cur = g_governor.active_tier();
    auto dec = g_governor.evaluateFastBoost(in);
    if (dec.target_tier != cur || dec.target_vddd_mv != g_pwr_vddd_target_mv ||
        dec.supply_mode != g_pwr_supply_mode) {
        return power_apply_tier_hw(dec.target_tier, dec.target_vddd_mv, dec.supply_mode, true);
    }
    return false;
}

uint32_t Power::getPackedPerfStatus() {
    uint32_t tier = static_cast<uint32_t>(g_governor.active_tier()) + 1u;
    uint32_t max_tier = static_cast<uint32_t>(g_governor.safe_ceiling()) + 1u;
    uint32_t busy = g_last_busy_pct;
    uint32_t vddd = g_pwr_vddd_target_mv & 0xFFFu;
    uint32_t bo = (g_bo_clamped_cnt > 15u) ? 15u : static_cast<uint32_t>(g_bo_clamped_cnt);
    return (tier & 0xFu) |
           ((max_tier & 0xFu) << 4) |
           ((busy & 0xFFu) << 8) |
           (vddd << 16) |
           ((bo & 0xFu) << 28);
}

extern "C" void portPowerIRQ(uint32_t nirq) {
    uint32_t ctrl = reg::POWER_CTRL::rd();

    switch (nirq) {
    case HW_IRQ_VDD5V:
        g_pwr_vdd5v_irq_cnt = g_pwr_vdd5v_irq_cnt + 1u;
        power_ack_5v_irqs(ctrl);
        if ((ctrl & reg::POWER_CTRL_::DC_OK_IRQ::mask) != 0u) {
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::DC_OK_IRQ::mask);
            if ((reg::POWER_CTRL::rd() & reg::POWER_CTRL_::DC_OK_IRQ::mask) != 0u) {
                reg::POWER_CTRL::clr(reg::POWER_CTRL_::ENIRQ_DC_OK::mask);
            }
        }
        if ((ctrl & reg::POWER_CTRL_::LINREG_OK_IRQ::mask) != 0u) {
            if (reg::POWER_STS::B().LINREG_OK != 0u) {
                reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_LINREG_OK::mask);
            } else {
                reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_LINREG_OK::mask);
            }
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::LINREG_OK_IRQ::mask);
        }
        if ((ctrl & reg::POWER_CTRL_::PSWITCH_IRQ::mask) != 0u) {
            if (reg::POWER_STS::B().PSWITCH != 0u) {
                reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_PSWITCH::mask);
            } else {
                reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_PSWITCH::mask);
            }
            reg::POWER_CTRL::clr(reg::POWER_CTRL_::PSWITCH_IRQ::mask);
        }
        break;

    case HW_IRQ_VDD5V_DROOP:
        g_pwr_vdd5v_droop_irq_cnt = g_pwr_vdd5v_droop_irq_cnt + 1u;
        reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
        g_chargeEnable = false;
        power_ack_5v_irqs(ctrl);
        break;

    case HW_IRQ_VDD18_BRNOUT:
        power_handle_bo_irq(reg::POWER_CTRL_::VDDA_BO_IRQ::mask,
                            reg::POWER_CTRL_::ENIRQ_VDDA_BO::mask,
                            &g_pwr_vdda_bo_irq_cnt);
        break;

    case HW_IRQ_VDDD_BRNOUT:
        power_handle_bo_irq(reg::POWER_CTRL_::VDDD_BO_IRQ::mask,
                            reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask,
                            &g_pwr_vddd_bo_irq_cnt);
        break;

    case HW_IRQ_VDDIO_BRNOUT:
        power_handle_bo_irq(reg::POWER_CTRL_::VDDIO_BO_IRQ::mask,
                            reg::POWER_CTRL_::ENIRQ_VDDIO_BO::mask,
                            &g_pwr_vddio_bo_irq_cnt);
        break;

    case HW_IRQ_BATT_BRNOUT:
        power_handle_bo_irq(reg::POWER_CTRL_::BATT_BO_IRQ::mask,
                            reg::POWER_CTRL_::ENIRQBATT_BO::mask,
                            &g_pwr_batt_bo_irq_cnt);
        break;

    case 63: {
        uint32_t clr_mask = 0u;
        uint32_t sts = reg::POWER_STS::rd();

        g_pwr_misc_irq_cnt = g_pwr_misc_irq_cnt + 1u;
        power_ack_5v_irqs(ctrl);

        if ((ctrl & reg::POWER_CTRL_::DC_OK_IRQ::mask) != 0u) {
            clr_mask |= reg::POWER_CTRL_::DC_OK_IRQ::mask;
        }
        if ((ctrl & reg::POWER_CTRL_::LINREG_OK_IRQ::mask) != 0u) {
            if ((sts & reg::POWER_STS_::LINREG_OK::mask) != 0u) {
                reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_LINREG_OK::mask);
            } else {
                reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_LINREG_OK::mask);
            }
            clr_mask |= reg::POWER_CTRL_::LINREG_OK_IRQ::mask;
        }
        if ((ctrl & reg::POWER_CTRL_::PSWITCH_IRQ::mask) != 0u) {
            if ((sts & reg::POWER_STS_::PSWITCH::mask) != 0u) {
                reg::POWER_CTRL::clr(reg::POWER_CTRL_::POLARITY_PSWITCH::mask);
            } else {
                reg::POWER_CTRL::set(reg::POWER_CTRL_::POLARITY_PSWITCH::mask);
            }
            clr_mask |= reg::POWER_CTRL_::PSWITCH_IRQ::mask;
        }
        if (clr_mask != 0u) {
            reg::POWER_CTRL::clr(clr_mask);
        }
        if ((ctrl & reg::POWER_CTRL_::VDDA_BO_IRQ::mask) != 0u) {
            power_handle_bo_irq(reg::POWER_CTRL_::VDDA_BO_IRQ::mask,
                                reg::POWER_CTRL_::ENIRQ_VDDA_BO::mask,
                                &g_pwr_vdda_bo_irq_cnt);
        }
        if ((ctrl & reg::POWER_CTRL_::VDDD_BO_IRQ::mask) != 0u) {
            power_handle_bo_irq(reg::POWER_CTRL_::VDDD_BO_IRQ::mask,
                                reg::POWER_CTRL_::ENIRQ_VDDD_BO::mask,
                                &g_pwr_vddd_bo_irq_cnt);
        }
        if ((ctrl & reg::POWER_CTRL_::VDDIO_BO_IRQ::mask) != 0u) {
            power_handle_bo_irq(reg::POWER_CTRL_::VDDIO_BO_IRQ::mask,
                                reg::POWER_CTRL_::ENIRQ_VDDIO_BO::mask,
                                &g_pwr_vddio_bo_irq_cnt);
        }
        if ((ctrl & reg::POWER_CTRL_::BATT_BO_IRQ::mask) != 0u) {
            power_handle_bo_irq(reg::POWER_CTRL_::BATT_BO_IRQ::mask,
                                reg::POWER_CTRL_::ENIRQBATT_BO::mask,
                                &g_pwr_batt_bo_irq_cnt);
        }
        break;
    }

    default:
        break;
    }
}
