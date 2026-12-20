/**
 * @file Bootloader/boot/services/display_service.cpp
 * @brief display_service module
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