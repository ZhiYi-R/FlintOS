/**
 * @file Bootloader/boot/services/mtd_service.cpp
 * @brief mtd_service module
 */

#include "services.h"
#include "mtd_up.hpp"

void vMTDSvc(void *pvParameters)
{
    Mtd::deviceInit();
    for(;;)
        Mtd::task();
}