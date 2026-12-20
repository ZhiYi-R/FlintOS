/**
 * @file Bootloader/boot/services/ftl_service.cpp
 * @brief ftl_service module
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
