/**
 * @file Ports/hp39gii/bootloader/boot/services/key_service.cpp
 * @brief Bootloader keypad scan FreeRTOS service task.
 */

#include "services.h"
#include "keyboard_up.h"

void vKeysSvc(void *pvParameters)
{
    key_svcInit();
    for(;;)
    {
        key_task();
    }
}