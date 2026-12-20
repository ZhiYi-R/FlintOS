/**
 * @file Ports/hp39gii/bootloader/boot/services/ftl_service.cpp
 * @brief Bootloader FTL FreeRTOS service task.
 */

#include "services.h"
#include "FTL_up.hpp"

extern uint32_t g_FTL_status;

void vFTLSvc(void *pvParameters)
{
    g_FTL_status = Ftl::init();
    if (!Ftl::isInited()) {
        vTaskSuspend(NULL);
    }

    for(;;)
        Ftl::task();
}
