/**
 * @file Ports/hp39gii/bootloader/boot/services/usb_service.cpp
 * @brief Bootloader TinyUSB FreeRTOS service task.
 */

#include "services.h"
#include "hid_bridge.hpp"
#include "tusb.h"

void vTaskTinyUSB(void *pvParameters)
{
    (void)pvParameters;
    tusb_init();
    for(;;) {
        tud_task();
        hid_bridge_poll_tx();
    }
}