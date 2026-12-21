/**
 * @file Ports/Prime/RevC/drivers/s3c2416_board.cpp
 * @brief S3C2416 board clocks, cache range clean, LEDs, averaged battery ADC, and safe DVFS/power.
 */
#include "s3c2416_board.hpp"
#include "s3c2416_lcd.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_timer.hpp"
#include "s3c2416_usb.hpp"

namespace flint::prime_revc::board {

namespace {
constexpr uint32_t kFinHz = 12000000U;
uint32_t s_batt_avg[8]{};
uint8_t s_batt_idx = 0U;
}  // namespace

void init() {
    // Clear any stale sleep-resume marker and enable ARM WFI IDLE mode.
    regs::INFORM2 = 0U;
    regs::PWRCFG = (regs::PWRCFG & ~0x60000UL) | 0x20000UL;

    // Lock clocks at 400 MHz ARMCLK / 100 MHz HCLK / 50 MHz PCLK upfront
    // so UART, timers, LCD, and I2C all derive from exact expected rates.
    set_cpu_level(2U);

    // Configure RGB LED pins GPC5 (Blue), GPC6 (Green), GPC7 (Red) as outputs.
    regs::GPCCON = (regs::GPCCON & ~0x0000FC00UL) | 0x00005400UL;
    set_led_rgb(false, false, false);

    // Enable ADC battery channel (channel 0) with max prescaler, start-by-read, and prime 8-sample avg.
    regs::ADCDLY = 0x5DCU;
    regs::ADCMUX = 0x00U;
    regs::ADCCON = 0x7FC2U;
    regs::ADCTSC = 0xD8U;
    (void)(regs::ADCDAT0 & 0x3FFU);  // dummy read triggers first conversion
    uint32_t guard = 20000U;
    while ((regs::ADCCON & 0x8000U) == 0U && --guard > 0U) {}
    uint32_t sample = regs::ADCDAT0 & 0x3FFU;
    if (sample < 0x100U) sample = 0x3FFU;
    for (uint32_t &v : s_batt_avg) v = sample;
    s_batt_idx = 0U;
}

void set_led_rgb(bool blue, bool green, bool red) {
    uint32_t v = regs::GPCDAT & ~0xE0UL;
    if (blue)  v |= (1UL << 5);
    if (green) v |= (1UL << 6);
    if (red)   v |= (1UL << 7);
    regs::GPCDAT = v;
}

void set_cpu_level(uint8_t level) {
    // Keep HCLK fixed at 100 MHz and PCLK at 50 MHz so DDR timings stay safe.
    constexpr uint32_t kTargetMpll = (400UL << 14) | (3UL << 5) | 2UL;
    constexpr uint32_t kBusDivMask = (3UL << 4) | (1UL << 2) | 3UL;
    constexpr uint32_t kBusDivVal  = (1UL << 4) | (1UL << 2) | 1UL;
    const uint32_t armdiv = (level >= 2U) ? 0U : ((level == 1U) ? 1U : 3U);
    const uint32_t target_div0 = (armdiv << 9) | kBusDivVal;

    // Fast path: when MPLL and HCLK/PCLK dividers are already locked, only ARMDIV changes,
    // so timers and FIMD keep running without pausing or glitching the LCD.
    if (regs::MPLLCON == kTargetMpll && (regs::CLKDIV0 & kBusDivMask) == kBusDivVal) {
        regs::CLKDIV0 = target_div0;
        return;
    }

    // Pause LCD output at end of frame while updating PLL/CLKDIV so the panel doesn't glitch.
    const bool lcd_was_on = (regs::VIDCON0 & 0x03UL) != 0U;
    if (lcd_was_on) {
        regs::VIDCON0 = (regs::VIDCON0 & ~0x03UL) | 0x02UL;
        uint32_t guard = 100000U;
        while ((regs::VIDCON0 & 0x01UL) != 0U && --guard > 0U) {}
    }

    if (regs::MPLLCON != kTargetMpll) {
        regs::MPLLCON = kTargetMpll;
        regs::CLKDIV0 = target_div0;
        regs::EPLLCON_K = 0U;
        regs::EPLLCON = 0x200102UL;
        regs::CLKDIV1 = (regs::CLKDIV1 & ~0x30UL) | 0x10UL;
        regs::CLKSRC |= 0x40UL;
    } else {
        regs::CLKDIV0 = target_div0;
    }

    timer::recompute_clock();
    if (lcd_was_on) {
        lcd::recompute_clock();
        regs::VIDCON0 |= 0x03UL;
    }
}

uint32_t fclk_hz() {
    const uint32_t pll = regs::MPLLCON;
    if ((pll & (1UL << 24)) != 0U) return kFinHz;
    const uint64_t m = (pll >> 14) & 0x3FFUL;
    const uint64_t p = (pll >> 5) & 0x3FUL;
    const uint64_t s = pll & 0x07UL;
    if (p == 0U) return kFinHz;
    return static_cast<uint32_t>((m * kFinHz) / (p << s));
}

uint32_t armclk_hz() {
    const uint32_t armdiv = (regs::CLKDIV0 >> 9) & 0x07UL;
    return fclk_hz() / (armdiv + 1U);
}

uint32_t hclk_hz() {
    const uint32_t prediv = ((regs::CLKDIV0 >> 4) & 0x03UL) + 1U;
    const uint32_t hdiv = (regs::CLKDIV0 & 0x03UL) + 1U;
    return fclk_hz() / (prediv * hdiv);
}

uint32_t pclk_hz() {
    const uint32_t pdiv = ((regs::CLKDIV0 >> 2) & 0x01UL) ? 2U : 1U;
    return hclk_hz() / pdiv;
}

void delay_us(uint32_t us) {
    const uint32_t loops_per_us = (armclk_hz() / 1000000U) / 4U;
    const uint32_t total = us * (loops_per_us ? loops_per_us : 25U);
    for (uint32_t i = 0; i < total; ++i) {
        __asm__ volatile("" : "+r"(i) : :);
    }
}

void __attribute__((target("arm"))) dcache_clean_range(const void *addr, size_t len) {
    if (!addr || len == 0U) return;
    uintptr_t start = reinterpret_cast<uintptr_t>(addr) & ~static_cast<uintptr_t>(31U);
    uintptr_t end = reinterpret_cast<uintptr_t>(addr) + len;
    while (start < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(start) : "memory");
        start += 32U;
    }
    uint32_t zero = 0U;
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(zero) : "memory");
}

void __attribute__((target("arm"))) dcache_clean_invalidate_all() {
    __asm__ volatile(
        "1: mrc p15, 0, r15, c7, c14, 3\n"
        "   bne 1b\n"
        "   mov r0, #0\n"
        "   mcr p15, 0, r0, c7, c10, 4\n"
        : : : "r0", "cc", "memory");
}

void __attribute__((target("arm"))) icache_invalidate_all() {
    __asm__ volatile(
        "mov r0, #0\n"
        "mcr p15, 0, r0, c7, c5, 0\n"
        : : : "r0", "memory");
}

void __attribute__((target("arm"))) wait_for_interrupt() {
    uint32_t zero = 0U;
    __asm__ volatile("mcr p15, 0, %0, c7, c0, 4" : : "r"(zero) : "memory");
}

bool usb_vbus_present() {
    return (regs::GPFDAT & (1UL << 3)) != 0U;
}

uint32_t battery_mv() {
    if (usb_vbus_present()) return 4200U;
    uint32_t timeout = 10000U;
    while ((regs::ADCCON & 0x8000U) == 0U && --timeout > 0U) {}
    uint32_t raw = regs::ADCDAT0 & 0x3FFU;
    if (raw < 0x100U) raw = 0x3FFU;  // fully charged wraps below 0x100 on S3C2416 Prime
    s_batt_avg[s_batt_idx] = raw;
    s_batt_idx = static_cast<uint8_t>((s_batt_idx + 1U) & 7U);
    uint32_t sum = 0U;
    for (uint32_t v : s_batt_avg) sum += v;
    const uint32_t avg = sum >> 3;
    return 3000U + (avg * 1250U) / 1023U;
}

[[noreturn]] void reboot() {
    usb::shutdown();
    (void)nand::sync();
    set_led_rgb(false, false, false);
    lcd::set_backlight(false);
    regs::SWRST = regs::kSwResetKey;
    for (;;) {}
}

[[noreturn]] void power_off() {
    uint32_t cpsr = 0U;
    __asm__ volatile(
        "mrs %0, cpsr\n"
        "orr %0, %0, #0xC0\n"
        "msr cpsr_c, %0\n"
        : "=r"(cpsr) : : "memory");

    usb::shutdown();
    (void)nand::sync();
    set_led_rgb(false, false, false);
    lcd::set_backlight(false);
    regs::VIDCON0 &= ~0x03UL;
    regs::TCON = 0U;

    // Power down LCD panel (GPB9=VCC, GPF4=nRESET, GPH4..6=SPI) so SLEEP pad retention holds them LOW.
    regs::GPHDAT &= ~(0x07UL << 4);
    regs::GPFDAT &= ~(1UL << 4);
    regs::GPBDAT &= ~(1UL << 9);

    // Power down touchscreen IC (GPF0=0), release I2C0 lines (GPE14..15), and de-mux all GPF0..7
    // out of EINT mode (EINT0..3 cannot be masked by EINTMASK during S3C2416 SLEEP).
    regs::GPECON &= ~0xF0000000UL;
    regs::GPFDAT &= ~((1UL << 0) | (1UL << 4));
    regs::GPFCON = (regs::GPFCON & ~0x0000FFFFUL) | 0x00000101UL;  // GPF0,GPF4=out; others=in
    regs::GPFUDP = (regs::GPFUDP & ~0x00000033UL) | 0x00000010UL;  // GPF0=no pull, GPF2=pull-down

    // Drive all 8 keypad columns GPD0..7 LOW so matrix keys (GPG1..7) cannot raise any row line
    // during SLEEP; ON (GPG0 / EINT8) is a dedicated active-high line independent of GPD0..7.
    regs::GPDCON = (regs::GPDCON & ~0x0000FFFFUL) | 0x00005555UL;
    regs::GPDDAT &= ~0xFFUL;
    regs::GPDUDP &= ~0x0000FFFFUL;

    // Wait briefly for touch rail / keypad lines to settle and for ON (GPG0) to be released
    // so Shift+ON release bounce cannot immediately wake the SoC.
    regs::GPGCON &= ~0x0000FFFFUL;
    regs::GPGUDP = (regs::GPGUDP & ~0x0000FFFFUL) | 0x00005555UL;
    delay_us(5000U);
    uint32_t low_stable = 0U;
    for (uint32_t wait_ms = 0U; wait_ms < 2000U && low_stable < 20U; ++wait_ms) {
        if ((regs::GPGDAT & 0x01UL) == 0U) {
            ++low_stable;
        } else {
            low_stable = 0U;
        }
        delay_us(1000U);
    }

    regs::INTSUBMSK = 0xFFFFFFFFUL;
    regs::INTMSK1   = 0xFFFFFFFFUL;
    regs::INTMSK2   = 0xFFFFFFFFUL;
    regs::EINTMASK  = 0x00FFFFF0UL;
    regs::MISCCR   |= 0x1000UL;   // USB suspend

    // Configure ONLY GPG0 as EINT8 for ON-key wakeup (GPG1..7 stay GPIO inputs) and force cold boot on resume.
    regs::GPGCON = (regs::GPGCON & ~0x0000FFFFUL) | 0x00000002UL;
    regs::INFORM2 = 0U;

    regs::EXTINT0   = 0x44444444UL;
    regs::EXTINT1   = 0x44444444UL;
    // Clear pending flags upstream-to-downstream after pin/EXTINT reconfiguration.
    regs::EINTPEND  = regs::EINTPEND;
    regs::SUBSRCPND = regs::SUBSRCPND;
    regs::SRCPND1   = regs::SRCPND1;
    regs::SRCPND2   = regs::SRCPND2;
    regs::INTPND1   = regs::INTPND1;
    regs::INTPND2   = regs::INTPND2;

    regs::EINTMASK &= ~(1UL << 8);   // wake only on ON key (EINT8 / GPG0)
    regs::INTMSK1  &= ~(1UL << 5);   // INT_EINT8_23
    regs::ADCCON   |= 0x04U;         // ADC standby
    regs::RSTCON    = 0x7FE80UL;
    regs::OSCSET    = 0x1000UL;
    regs::PWRCFG    = 0x28088UL;
    dcache_clean_invalidate_all();
    regs::PWRMODE   = 0x2BEDUL;
    for (;;) {}
}

}  // namespace flint::prime_revc::board
