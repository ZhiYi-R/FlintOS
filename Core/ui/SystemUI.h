/**
 * @file System/UI/Screens/SystemUI.h
 * @brief System UI task lifecycle and LCD constants
 */

#pragma once
#include <stdbool.h>
#include "pal/display.hpp"

#ifdef __cplusplus
extern "C" {
#endif

void SystemUIInit(void);
void SystemUIRefresh(void);
void SystemUISuspend(void);
void SystemUIResume(void);
void SystemUICheckSuspendPoint(void);
/* Called only by the existing UI task while a Calc result is in flight. */
void SystemDrawCalcHome(int key, bool cancelling);

void UI_Task(void *arg);

#ifdef __cplusplus
}
#endif
