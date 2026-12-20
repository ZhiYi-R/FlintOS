/**
 * @file Ports/hp39gii/bootloader/Hal/timer_up.h
 * @brief Bootloader hardware timer declarations.
 */

#ifndef __TIMER_H__
#define __TIMER_H__

#include <stdbool.h>
#include "interrupt_up.h"

// up_TimerSetup is called from FreeRTOS port.c (xPortStartScheduler).
#ifdef __cplusplus
extern "C" {
#endif

bool up_TimerSetup(void);

#ifdef __cplusplus
}
#endif

#endif