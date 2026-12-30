/**
 * @file Ports/hp39gii/bootloader/drivers/input/keyboard_up.cpp
 * @brief Keyboard scan task (100 Hz) and lock-free VM key event ring FIFO.
 */

#include "keyboard_up.h"
#include "stmp_gpio.hpp"

volatile uint32_t g_latest_key_status = 0u;

namespace {
constexpr uint32_t kVmKeyFifoSize = 32u;
constexpr uint32_t kVmKeyFifoMask = kVmKeyFifoSize - 1u;

volatile uint32_t vm_key_fifo[kVmKeyFifoSize];
volatile uint32_t vm_key_fifo_head = 0u;
volatile uint32_t vm_key_fifo_tail = 0u;
volatile bool g_on_combo_active = false;
volatile uint32_t g_key_press_seq = 0u;
uint8_t g_power_chord = 0u;
uint8_t g_chord_released = 0u;

void vm_key_fifo_push(uint32_t kval) {
    taskENTER_CRITICAL();
    uint32_t head = vm_key_fifo_head;
    uint32_t next_head = (head + 1u) & kVmKeyFifoMask;
    if (next_head == vm_key_fifo_tail) {
        // FIFO full: drop oldest entry and keep newest.
        vm_key_fifo_tail = (vm_key_fifo_tail + 1u) & kVmKeyFifoMask;
    }
    vm_key_fifo[head] = kval;
    vm_key_fifo_head = next_head;
    taskEXIT_CRITICAL();
}
} // namespace

extern "C" int capt_ON_Key(int ck, int cp);

extern "C" void key_svcInit(void) {
}

extern "C" void key_register_notify(TaskHandle_t task) {
    (void)task;
}

extern "C" uint32_t key_vm_fifo_pop(void) {
    uint32_t tail = vm_key_fifo_tail;
    if (tail == vm_key_fifo_head) {
        return 0xFFFFFFFFu;
    }
    uint32_t kval = vm_key_fifo[tail];
    vm_key_fifo_tail = (tail + 1u) & kVmKeyFifoMask;
    return kval;
}

extern "C" void key_vm_fifo_clear(void) {
    taskENTER_CRITICAL();
    vm_key_fifo_tail = vm_key_fifo_head;
    taskEXIT_CRITICAL();
}

extern "C" uint32_t key_get_press_seq(void) {
    return g_key_press_seq;
}

extern "C" bool key_any_down(void) {
    return Keyboard::isAnyKeyDown();
}

extern "C" bool key_vm_is_down(uint32_t key) {
    if (g_on_combo_active || (key > static_cast<uint32_t>(KEY_ON))) {
        return false;
    }
    return Keyboard::isKeyDown(static_cast<Keys_t>(key));
}

static void key_process_event(uint32_t kval) {
    static int state = 0;
    static int capt_ck = 0;

    uint32_t ck = kval & 0xFFFFu;
    uint32_t cp = (kval >> 16) & 1u;

    if (cp != 0u) {
        g_key_press_seq = g_key_press_seq + 1u;
    }

    switch (state) {
    case 0:
        if (ck == KEY_ON && cp) {
            state = 1;
        }
        g_latest_key_status = kval;
        vm_key_fifo_push(kval);
        break;

    case 1:
        if ((ck == KEY_ON) && !cp) {
            uint32_t on_up = (0u << 16) | static_cast<uint32_t>(KEY_ON);
            state = 0;
            capt_ck = 0;
            g_latest_key_status = on_up;
            vm_key_fifo_push(on_up);
        } else if (ck != KEY_ON && cp) {
            g_on_combo_active = true;
            state = 2;
            capt_ck = static_cast<int>(ck);
            if (ck == KEY_F6 || ck == KEY_F3) {
                g_power_chord = static_cast<uint8_t>(ck);
                g_chord_released = 0u;
            } else {
                capt_ON_Key(capt_ck, 1);
            }
        }
        break;

    case 2:
        if (cp == 0u) {
            if (capt_ck != KEY_F6 && capt_ck != KEY_F3) {
                capt_ON_Key(capt_ck, 0);
            }
            capt_ck = 0;
            g_on_combo_active = false;
            state = 0;
        }
        break;

    default:
        state = 0;
        capt_ck = 0;
        g_on_combo_active = false;
        break;
    }
}

extern "C" void key_task(void) {
    Keys_t k;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10));
        Keyboard::scan();

        while (static_cast<uint32_t>(k = Keyboard::getChangedKey()) != 255u) {
            uint8_t press = Keyboard::isKeyDown(k) ? 1u : 0u;
            uint32_t kval = (static_cast<uint32_t>(press) << 16) | (static_cast<uint32_t>(k) & 0xFFFFu);
            key_process_event(kval);
        }

        // Wait for clean release before acting on power/reset chords:
        // 150 ms for ON+F3 shutdown (dome bounce), 20 ms for ON+F6 reboot.
        if (g_power_chord != 0u) {
            const bool reboot = (g_power_chord == KEY_F6);
            const uint8_t need = reboot ? 2u : 15u;
            if (Keyboard::isOnKeyPressed() ||
                Keyboard::isKeyDown(static_cast<Keys_t>(g_power_chord))) {
                g_chord_released = 0u;
            } else if (++g_chord_released >= need) {
                const int chord = static_cast<int>(g_power_chord);
                g_power_chord = 0u;
                capt_ON_Key(chord, 1);
            }
        }
    }
}
