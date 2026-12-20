/**
 * @file Ports/Prime/RevC/drivers/s3c2416_timer.cpp
 * @brief S3C2416 TIMER0 (100 kHz monotonic) + TIMER4 (FreeRTOS tick).
 */
#include "s3c2416_timer.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_irq.hpp"
#include "s3c2416_regs.hpp"

namespace flint::prime_revc::timer {

namespace {

volatile uint64_t s_timer0_overflows = 0ULL;
void (*s_tick_fn)() = nullptr;
uint32_t s_base_hz = 100000U;
uint32_t s_tick_hz = 0U;

void timer0_isr() {
    s_timer0_overflows += 0x10000ULL;
}

void timer4_isr() {
    if (s_tick_fn) s_tick_fn();
}

}  // namespace

void init() {
    // Stop timers 0 and 4.
    regs::TCON &= ~0x0070001FUL;

    // Exact 100 kHz for PCLK=50 MHz: prescaler=249 (div 250 -> 200 kHz), MUX=1/2.
    regs::TCFG0 = (regs::TCFG0 & ~0xFFFFUL) | 249UL | (249UL << 8);
    regs::TCFG1 = (regs::TCFG1 & ~0x000F00FFUL) | 0x00000000UL;  // MUX0=1/2, MUX1=1/2, MUX4=1/2
    s_base_hz = board::pclk_hz() / (250U * 2U);
    if (s_base_hz == 0U) s_base_hz = 100000U;

    s_timer0_overflows = 0ULL;
    regs::TCNTB0 = 0xFFFFUL;
    regs::TCMPB0 = 0UL;

    irq::register_handler(irq::kIrqTimer0, timer0_isr);
    irq::clear_pending(irq::kIrqTimer0);
    irq::enable(irq::kIrqTimer0);

    // Load TCNTB0 manually then start auto-reload.
    regs::TCON = (regs::TCON & ~0x1FUL) | 0x02UL;
    regs::TCON = (regs::TCON & ~0x1FUL) | 0x09UL;
}

void start_rtos_tick(uint32_t tick_hz, void (*tick_fn)()) {
    s_tick_fn = tick_fn;
    s_tick_hz = tick_hz;
    const uint32_t reload = (tick_hz > 0U) ? (s_base_hz / tick_hz) : 1000U;
    regs::TCNTB4 = (reload > 0U) ? (reload - 1U) : 1U;

    irq::register_handler(irq::kIrqTimer4, timer4_isr);
    irq::clear_pending(irq::kIrqTimer4);
    irq::enable(irq::kIrqTimer4);

    // Manual update then start auto-reload on TIMER4 (bits 20..22).
    regs::TCON = (regs::TCON & ~0x00700000UL) | (1UL << 21);
    regs::TCON = (regs::TCON & ~0x00700000UL) | (1UL << 20) | (1UL << 22);
}

void recompute_clock() {
    const uint32_t pclk = board::pclk_hz();
    if (pclk > 0U) {
        s_base_hz = pclk / (250U * 2U);
        if (s_base_hz == 0U) s_base_hz = 100000U;
    }
    if (s_tick_hz > 0U) {
        const uint32_t reload = s_base_hz / s_tick_hz;
        regs::TCNTB4 = (reload > 0U) ? (reload - 1U) : 1U;
    }
}

uint64_t ticks_us() {
    uint64_t ovf1 = 0, ovf2 = 0;
    uint32_t cur = 0;
    do {
        ovf1 = s_timer0_overflows;
        cur = 0xFFFFU - (regs::TCNTO0 & 0xFFFFU);
        ovf2 = s_timer0_overflows;
    } while (ovf1 != ovf2);
    const uint64_t total = ovf1 + cur;
    return (s_base_hz == 100000U) ? (total * 10ULL) : (total * 1000000ULL / s_base_hz);
}

uint32_t ticks_ms() {
    return static_cast<uint32_t>(ticks_us() / 1000ULL);
}

}  // namespace flint::prime_revc::timer
