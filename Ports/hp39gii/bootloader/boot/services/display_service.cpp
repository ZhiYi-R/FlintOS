/**
 * @file Ports/hp39gii/bootloader/boot/services/display_service.cpp
 * @brief Bootloader Display FreeRTOS service task.
 */

#include "services.h"
#include "display_up.hpp"

void vDispSvc(void *pvParameters)
{
    Display::init();

    Display::setIndicate(0, 0);

    for(;;){
        Display::task();
    }
}