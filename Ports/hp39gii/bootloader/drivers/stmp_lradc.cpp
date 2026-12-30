/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_lradc.cpp
 * @brief STMP3770 LRADC driver implementation.
 */

#include <stdint.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "hw_irq.h"
#include "reg_model.hpp"
#include "reg_values.hpp"
#include "debug.h"

#include "interrupt_up.h"
#include "stmp_board.hpp"
#include "stmp_lradc.hpp"

namespace {
constexpr uint32_t kLradcNumChannels = 8u;
constexpr uint32_t kLradcSftrstTimeout = 100000u;
constexpr uint32_t kLradcConvTimeoutUs = 5000u;
constexpr uint32_t kLradcConvPollCap = 100000u;
constexpr uint32_t kLradcMaxSamples = 1024u;
constexpr uint32_t kLradcMutexTimeoutMs = 50u;

StaticSemaphore_t g_lradc_mutex_buf;
SemaphoreHandle_t g_lradc_mutex = nullptr;

uint32_t __attribute__((target("arm"), noinline)) lradc_read_cpsr() {
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}
} // namespace

void Lradc::init() {
    uint32_t timeout = kLradcSftrstTimeout;

    reg::LRADC_CTRL0::clr(reg::LRADC_CTRL0_::SFTRST::mask);
    reg::LRADC_CTRL0::clr(reg::LRADC_CTRL0_::CLKGATE::mask);
    reg::LRADC_CTRL0::set(reg::LRADC_CTRL0_::SFTRST::mask);
    while ((reg::LRADC_CTRL0::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::LRADC_CTRL0::clr(reg::LRADC_CTRL0_::SFTRST::mask);
    reg::LRADC_CTRL0::clr(reg::LRADC_CTRL0_::CLKGATE::mask);

    if (g_lradc_mutex == nullptr) {
        g_lradc_mutex = xSemaphoreCreateMutexStatic(&g_lradc_mutex_buf);
    }

    reg::LRADC_CONVERSION::B().AUTOMATIC = 1;

    INFO("LRADC_STATUS:%08lx\n", static_cast<unsigned long>(reg::LRADC_STATUS::rd()));

    reg::LRADC_CTRL4::B().LRADC5SELECT = reg::LRADC_CTRL4_sym::LRADC5SELECT__CHANNEL15; // VDD5V
    reg::LRADC_CTRL2::B().TEMPSENSE_PWD = 0;
    reg::LRADC_CTRL4::B().LRADC4SELECT = reg::LRADC_CTRL4_sym::LRADC7SELECT__CHANNEL9;
    reg::LRADC_CTRL4::B().LRADC3SELECT = reg::LRADC_CTRL4_sym::LRADC7SELECT__CHANNEL8;
    reg::LRADC_CTRL4::B().LRADC2SELECT = reg::LRADC_CTRL4_sym::LRADC7SELECT__CHANNEL14;
}

void Lradc::enable(bool enable, uint32_t ch) {
    if (ch >= kLradcNumChannels) {
        return;
    }

    INFO("Enable LRADC:%lu,%d\n", static_cast<unsigned long>(ch), static_cast<int>(enable));

    if (enable) {
        reg::LRADC_CTRL1::clr(1u << ch);
        reg::LRADC_CTRL1::set((1u << 16) << ch);
        portEnableIRQ(HW_IRQ_LRADC_CH0 + ch, true);
    } else {
        portEnableIRQ(HW_IRQ_LRADC_CH0 + ch, false);
        reg::LRADC_CTRL1::clr((1u << 16) << ch);
        reg::LRADC_CTRL1::clr(1u << ch);
    }
}

namespace {
uint32_t lradc_convert(uint32_t ch, uint32_t samples, uint32_t failure) {
    if (ch >= kLradcNumChannels || samples == 0u) {
        return failure;
    }
    if (samples > kLradcMaxSamples) {
        samples = kLradcMaxSamples;
    }

    bool use_mutex = false;
    if ((g_lradc_mutex != nullptr) &&
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
        (xTaskGetCurrentTaskHandle() != nullptr)) {
        uint32_t cpsr = lradc_read_cpsr();
        uint32_t mode = cpsr & 0x1Fu;
        if ((mode == 0x1Fu || mode == 0x10u) && ((cpsr & 0x80u) == 0u)) {
            use_mutex = true;
        }
    }

    if (use_mutex) {
        if (xSemaphoreTake(g_lradc_mutex, pdMS_TO_TICKS(kLradcMutexTimeoutMs)) != pdTRUE) {
            return failure;
        }
    }

    uint32_t acc_val = 0u;
    uint32_t completed = 0u;

    for (uint32_t i = 0u; i < samples; i++) {
        reg::LRADC_CHn::clr(ch, reg::LRADC_CHn_::VALUE::mask |
                                reg::LRADC_CHn_::NUM_SAMPLES::mask |
                                reg::LRADC_CHn_::ACCUMULATE::mask |
                                reg::LRADC_CHn_::TOGGLE::mask);
        reg::LRADC_CTRL1::clr(1u << ch);
        reg::LRADC_CTRL0::set(1u << ch);

        uint32_t start_us = portBoardGetTime_us();
        uint32_t polls = kLradcConvPollCap;
        bool timed_out = false;
        while (reg::LRADC_CHn::B(ch).TOGGLE == 0u) {
            if (--polls == 0u ||
                static_cast<uint32_t>(portBoardGetTime_us() - start_us) >= kLradcConvTimeoutUs) {
                timed_out = true;
                break;
            }
        }
        if (timed_out) {
            break;
        }

        acc_val += reg::LRADC_CHn::B(ch).VALUE;
        completed++;
    }

    if (use_mutex) {
        (void)xSemaphoreGive(g_lradc_mutex);
    }

    return (completed > 0u) ? (acc_val / completed) : failure;
}
} // namespace

uint32_t Lradc::convCh(uint32_t ch, uint32_t samples) {
    return lradc_convert(ch, samples, 0u);
}

// Virtual channel 5 samples VDD5V/4. Only a completed low reading counts;
// timeout or mutex contention returns false.
bool Lradc::isVbusLow() {
    return (reg::LRADC_CTRL4::B().LRADC5SELECT == reg::LRADC_CTRL4_sym::LRADC5SELECT__CHANNEL15) &&
           (lradc_convert(5u, 1u, UINT32_MAX) < 512u);
}

extern "C" void port_LRADC_IRQ(uint32_t ch) {
    if (ch >= kLradcNumChannels) {
        return;
    }

    (void)reg::LRADC_CHn::rd(ch);
    reg::LRADC_CTRL1::clr(1u << ch);
}
