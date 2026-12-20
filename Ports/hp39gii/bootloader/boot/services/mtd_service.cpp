/**
 * @file Ports/hp39gii/bootloader/boot/services/mtd_service.cpp
 * @brief Bootloader NAND MTD FreeRTOS service task.
 */

#include "services.h"
#include "mtd_up.hpp"

void vMTDSvc(void *pvParameters)
{
    Mtd::deviceInit();
    for(;;)
        Mtd::task();
}