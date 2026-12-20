/**
 * @file Ports/Prime/RevC/runtime/main.cpp
 * @brief HP Prime Rev.C (S3C2416) hardware bring-up and FreeRTOS startup.
 */
#include "FreeRTOS.h"
#include "task.h"

#include "PrimeUI.h"
#include "pal/fs.hpp"
#include "prime_usb_ctl.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_irq.hpp"
#include "s3c2416_keypad.hpp"
#include "s3c2416_lcd.hpp"
#include "s3c2416_nand.hpp"
#include "s3c2416_rtc.hpp"
#include "s3c2416_timer.hpp"
#include "s3c2416_touch.hpp"
#include "s3c2416_uart.hpp"

extern "C" void s3c2416_setup_tick_timer(uint32_t tick_hz) {
    flint::prime_revc::timer::start_rtos_tick(tick_hz, []() {
        if (xTaskIncrementTick() != pdFALSE) {
            vTaskSwitchContext();
        }
    });
}

namespace {

static StaticTask_t s_ui_tcb;
static StackType_t s_ui_stack[4096];  // 16 KiB

static StaticTask_t s_input_tcb;
static StackType_t s_input_stack[512];  // 2 KiB

void input_task(void *) {
    for (;;) {
        flint::prime_revc::keypad::scan();
        flint::prime_revc::touch::poll();
        vTaskDelay(pdMS_TO_TICKS(16));
    }
}

}  // namespace

extern "C" int main(void) {
    using namespace flint::prime_revc;

    board::init();
    uart::init(115200U);
    uart::puts("\nFlintOS HP Prime Rev.C (S3C2416) booting...\n");

    irq::init();
    timer::init();
    rtc::init();
    lcd::init();
    const bool nand_ok = nand::init();
#ifdef FLINT_PRIME_NAND_RO
    uart::puts(nand_ok ? "[NAND] BFX map ready (read-only)\n" : "[NAND] unavailable, using RAMFS\n");
#else
    uart::puts(nand_ok ? "[NAND] BFX map ready (read-write)\n" : "[NAND] unavailable, using RAMFS\n");
#endif
    (void)flint::pal::fs::mount();

    keypad::init();
    const bool touch_ok = touch::init();
    uart::puts(touch_ok ? "[TOUCH] detected\n" : "[TOUCH] not detected\n");

    xTaskCreateStatic(UI_Task, "ui", 4096, nullptr, tskIDLE_PRIORITY + 2,
                      s_ui_stack, &s_ui_tcb);
    xTaskCreateStatic(input_task, "input", 512, nullptr, tskIDLE_PRIORITY + 3,
                      s_input_stack, &s_input_tcb);

    usb_ctl::start();
    board::set_led_rgb(false, true, false);
    vTaskStartScheduler();

    for (;;) {}
}
