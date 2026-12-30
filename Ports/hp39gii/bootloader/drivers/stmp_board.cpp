/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_board.cpp
 * @brief STMP3770 board initialization, timing, and power/reset implementation.
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "reg_model.hpp"
#include "reg_values.hpp"
#include "FTL_up.hpp"
#include "stmp_board.hpp"
#include "stmp_gpio.hpp"
#include "stmp_rtc.hpp"

extern bool g_chargeEnable;

namespace {
constexpr uint32_t kBoardSftrstTimeoutIters = 100000u;

uint32_t __attribute__((target("arm"), noinline)) board_read_cpsr() {
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}

uint32_t __attribute__((target("arm"), noinline)) board_disable_irqs() {
    uint32_t cpsr;
    uint32_t masked;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0xC0\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(masked)
        :
        : "memory"
    );
    return cpsr;
}

void __attribute__((target("arm"), noinline)) board_restore_irqs(uint32_t saved) {
    __asm volatile("msr cpsr_c, %0" :: "r"(saved) : "memory");
}

void board_safe_ftl_sync() {
    uint32_t cpsr = board_read_cpsr();
    uint32_t mode = cpsr & 0x1Fu;
    bool irq_enabled = ((cpsr & 0x80u) == 0u);

    if ((mode == 0x1Fu || mode == 0x10u) &&
        irq_enabled &&
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
        (xTaskGetCurrentTaskHandle() != nullptr) &&
        Ftl::isInited()) {
        const char *name = pcTaskGetName(nullptr);
        if (name != nullptr &&
            strcmp(name, "FTL Svc") != 0 &&
            strcmp(name, "MTD Svc") != 0) {
            (void)Ftl::sync();
        }
    }
}
} // namespace

uint64_t nsToCycles(uint64_t nstime, uint64_t period, uint64_t min) {
    if (period == 0u) {
        return min;
    }
    uint64_t k = (nstime + period - 1u) / period;
    return (k > min) ? k : min;
}

uint32_t Board::getTime_us() { return reg::DIGCTL_MICROSECONDS::rd(); }
uint32_t Board::getTime_ms() {
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        return getTime_us() / 1000u;
    }
    return xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
}
uint32_t Board::getTime_s()  { return reg::RTC_SECONDS::rd(); }
uint32_t Board::getTick()    { return getTime_ms() - boardTick; }
void     Board::resetTick()  { boardTick = getTime_ms(); }

int Board::reset(bool user) {
    reg::POWER_CHARGE::set(reg::POWER_CHARGE_::PWD_BATTCHRG::mask);
    g_chargeEnable = false;

    board_safe_ftl_sync();
    Rtc::preparePowerOff(user);

    const uint32_t saved = board_disable_irqs();
    if (user && Keyboard::isOnKeyPressed()) {
        board_restore_irqs(saved);
        return -1;
    }

    reg::CLKCTRL_RESET::wr(reg::CLKCTRL_RESET_::CHIP::mask);
    for (;;) {
        __asm volatile("nop");
    }
}

uint32_t Board::getBatteryVoltage_mv() {
    uint32_t ad_val = reg::POWER_BATTMONITOR::B().BATT_VAL;
    return ad_val * 8u;
}

uint32_t Board::getBatteryMode() { return reg::POWER_STS::B().MODE; }

inline void Board::AHBH_DMAInit() {
    uint32_t timeout = kBoardSftrstTimeoutIters;
    reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::SFTRST::mask);
    reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::CLKGATE::mask);
    reg::APBH_CTRL0::set(reg::APBH_CTRL0_::SFTRST::mask);
    while ((reg::APBH_CTRL0::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::SFTRST::mask);
    reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::CLKGATE::mask);
}

inline void Board::AHBX_DMAInit() {
    uint32_t timeout = kBoardSftrstTimeoutIters;
    reg::APBX_CTRL0::clr(reg::APBX_CTRL0_::SFTRST::mask);
    reg::APBX_CTRL0::clr(reg::APBX_CTRL0_::CLKGATE::mask);
    reg::APBX_CTRL0::set(reg::APBX_CTRL0_::SFTRST::mask);
    while ((reg::APBX_CTRL0::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::APBX_CTRL0::clr(reg::APBX_CTRL0_::SFTRST::mask);
    reg::APBX_CTRL0::clr(reg::APBX_CTRL0_::CLKGATE::mask);
}

inline void Board::GPMI_Init() {
    uint32_t timeout = kBoardSftrstTimeoutIters;

    reg::CLKCTRL_GPMI::wr(reg::CLKCTRL_GPMI::rd() & ~reg::CLKCTRL_GPMI_::CLKGATE::mask);

    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::SFTRST::mask);
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::CLKGATE::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::SFTRST::mask);
    while ((reg::GPMI_CTRL0::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::SFTRST::mask);
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::CLKGATE::mask);

    reg::PINCTRL_MUXSEL0::clr(
        reg::PINCTRL_MUXSEL0_::BANK0_PIN07::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN06::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN05::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN04::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN03::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN02::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN01::mask |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN00::mask);
    reg::PINCTRL_MUXSEL0::set(
        reg::PINCTRL_MUXSEL0_::BANK0_PIN07::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN06::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN05::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN04::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN03::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN02::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN01::val(0) |
        reg::PINCTRL_MUXSEL0_::BANK0_PIN00::val(0));

    reg::PINCTRL_MUXSEL4::clr(reg::PINCTRL_MUXSEL4_::BANK2_PIN15::mask);
    reg::PINCTRL_MUXSEL4::set(reg::PINCTRL_MUXSEL4_::BANK2_PIN15::val(1));

    reg::PINCTRL_MUXSEL1::clr(
        reg::PINCTRL_MUXSEL1_::BANK0_PIN25::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN24::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN23::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN22::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN19::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN17::mask |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN16::mask);
    reg::PINCTRL_MUXSEL1::set(
        reg::PINCTRL_MUXSEL1_::BANK0_PIN25::val(0) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN24::val(0) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN23::val(3) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN22::val(0) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN19::val(0) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN17::val(0) |
        reg::PINCTRL_MUXSEL1_::BANK0_PIN16::val(0));

    reg::PINCTRL_DRIVE0::clr(
        reg::PINCTRL_DRIVE0_::BANK0_PIN07_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN06_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN05_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN04_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN03_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN02_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN01_MA::mask |
        reg::PINCTRL_DRIVE0_::BANK0_PIN00_MA::mask);
    reg::PINCTRL_DRIVE0::set(
        reg::PINCTRL_DRIVE0_::BANK0_PIN07_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN06_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN05_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN04_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN03_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN02_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN01_MA::val(2) |
        reg::PINCTRL_DRIVE0_::BANK0_PIN00_MA::val(2));

    reg::PINCTRL_DRIVE2::clr(
        reg::PINCTRL_DRIVE2_::BANK0_PIN23_MA::mask |
        reg::PINCTRL_DRIVE2_::BANK0_PIN22_MA::mask |
        reg::PINCTRL_DRIVE2_::BANK0_PIN19_MA::mask |
        reg::PINCTRL_DRIVE2_::BANK0_PIN17_MA::mask |
        reg::PINCTRL_DRIVE2_::BANK0_PIN16_MA::mask);
    reg::PINCTRL_DRIVE2::set(
        reg::PINCTRL_DRIVE2_::BANK0_PIN23_MA::val(2) |
        reg::PINCTRL_DRIVE2_::BANK0_PIN22_MA::val(2) |
        reg::PINCTRL_DRIVE2_::BANK0_PIN19_MA::val(2) |
        reg::PINCTRL_DRIVE2_::BANK0_PIN17_MA::val(2) |
        reg::PINCTRL_DRIVE2_::BANK0_PIN16_MA::val(2));

    reg::PINCTRL_DRIVE3::clr(
        reg::PINCTRL_DRIVE3_::BANK0_PIN25_MA::mask |
        reg::PINCTRL_DRIVE3_::BANK0_PIN24_MA::mask);
    reg::PINCTRL_DRIVE3::set(
        reg::PINCTRL_DRIVE3_::BANK0_PIN25_MA::val(2) |
        reg::PINCTRL_DRIVE3_::BANK0_PIN24_MA::val(2));
}

inline void Board::HardECC8_Init() {
    uint32_t timeout = kBoardSftrstTimeoutIters;
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::SFTRST::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::CLKGATE::mask);
    reg::ECC8_CTRL::set(reg::ECC8_CTRL_::SFTRST::mask);
    while ((reg::ECC8_CTRL::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::SFTRST::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::CLKGATE::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::AHBM_SFTRST::mask);
}

inline void Board::USBPHYInit() {
    uint32_t timeout = kBoardSftrstTimeoutIters;
    reg::USBPHY_CTRL::clr(reg::USBPHY_CTRL_::SFTRST::mask);
    reg::USBPHY_CTRL::clr(reg::USBPHY_CTRL_::CLKGATE::mask);
    reg::USBPHY_CTRL::set(reg::USBPHY_CTRL_::SFTRST::mask);
    while ((reg::USBPHY_CTRL::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::USBPHY_CTRL::clr(reg::USBPHY_CTRL_::SFTRST::mask);
    reg::USBPHY_CTRL::clr(reg::USBPHY_CTRL_::CLKGATE::mask);
}

inline void Board::LCDIF_Init() {
    uint32_t timeout = kBoardSftrstTimeoutIters;

    reg::CLKCTRL_CLKSEQ::set(reg::CLKCTRL_CLKSEQ_::BYPASS_PIX::mask);
    reg::CLKCTRL_PIX::wr(reg::CLKCTRL_PIX::rd() & ~reg::CLKCTRL_PIX_::CLKGATE::mask);

    reg::LCDIF_CTRL::clr(reg::LCDIF_CTRL_::SFTRST::mask);
    reg::LCDIF_CTRL::clr(reg::LCDIF_CTRL_::CLKGATE::mask);
    reg::LCDIF_CTRL::set(reg::LCDIF_CTRL_::SFTRST::mask);
    while ((reg::LCDIF_CTRL::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::LCDIF_CTRL::clr(reg::LCDIF_CTRL_::SFTRST::mask);
    reg::LCDIF_CTRL::clr(reg::LCDIF_CTRL_::CLKGATE::mask);
}

inline void Board::RTC_Init() {
    // Never pulse SFTRST=1 on a running RTC block; only release reset & clock gate
    // so battery-backed RTC_SECONDS and PERSISTENT0..5 survive power cycles.
    uint32_t timeout = kBoardSftrstTimeoutIters;
    reg::RTC_CTRL::clr(reg::RTC_CTRL_::SFTRST::mask);
    while ((reg::RTC_CTRL::B().SFTRST != 0u) && (--timeout > 0u)) {
        ;
    }

    timeout = kBoardSftrstTimeoutIters;
    reg::RTC_CTRL::clr(reg::RTC_CTRL_::CLKGATE::mask);
    while ((reg::RTC_CTRL::B().CLKGATE != 0u) && (--timeout > 0u)) {
        ;
    }
}

uint32_t Board::getPWRSpeed() {
    uint8_t val = 0;
    static uint8_t last_val = 0;
    static bool has_last = false;

    vTaskEnterCritical();
    reg::POWER_SPEED::B().CTRL = 0;
    portDelayus(1);
    reg::POWER_SPEED::B().CTRL = 1;
    portDelayus(1);
    reg::POWER_SPEED::B().CTRL = 3;
    val = reg::POWER_SPEED::B().STATUS;
    vTaskExitCritical();

    if (!has_last) {
        last_val = val;
        has_last = true;
    }
    uint32_t avg = (static_cast<uint32_t>(val) + static_cast<uint32_t>(last_val)) / 2u;
    last_val = val;
    return avg;
}

void Board::init() {
    USBPHYInit();
    AHBH_DMAInit();
    AHBX_DMAInit();
    GPMI_Init();
    HardECC8_Init();
    LCDIF_Init();
    RTC_Init();
}

void portDelayus(uint32_t us) {
    uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
    while (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) < us) {
        ;
    }
}

void portDelayms(uint32_t ms) {
    // DIGCTL-based: RTC_MILLISECONDS stops with a dead 32 kHz crystal, which
    // would hang early LCD timed resets exactly when the RTC is being fixed.
    while (ms-- != 0u) {
        portDelayus(1000u);
    }
}

// C entry points referenced from vectors.cpp, stub.cpp, FreeRTOSConfig.h, and board_up.cpp.
extern "C" uint32_t portBoardGetTime_us()       { return Board::getTime_us(); }
extern "C" uint32_t portBoardGetTime_ms()       { return Board::getTime_ms(); }
extern "C" uint32_t portBoardGetTick()          { return Board::getTick(); }
extern "C" void portBoardResetTick()            { Board::resetTick(); }
extern "C" void portBoardReset()                { (void)Board::reset(); }
extern "C" void portBoardInit()                 { Board::init(); }
