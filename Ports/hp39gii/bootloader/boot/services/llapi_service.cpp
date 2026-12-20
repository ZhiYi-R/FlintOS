/**
 * @file Ports/hp39gii/bootloader/boot/services/llapi_service.cpp
 * @brief Bootloader LLAPI FreeRTOS service task.
 */

#include "services.h"
#include "llapi.h"

extern TaskHandle_t pSysTask;

void vLLAPISvc(void *pvParameters)
{
    LLAPI_init(pSysTask);
    for(;;){
        LLAPI_Task();
    }
}