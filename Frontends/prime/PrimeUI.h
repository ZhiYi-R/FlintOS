/**
 * @file Frontends/prime/PrimeUI.h
 * @brief Public C entrypoints for the HP Prime 320x240 RGB565 touch frontend.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void UI_Task(void *pvParameters);
void UI_Suspend(void);
void UI_Resume(void);
void UI_Refrush(void);
void UI_CrashScreen(const char *msg);
void UI_OOM(void);
void SystemNotifyUserActivity(void);
bool SystemCheckAutoPowerOff(void);
void SystemDrawCalcHome(uint32_t key, bool cancelling);

extern volatile bool UIForceRefresh;

#ifdef __cplusplus
}
#endif
