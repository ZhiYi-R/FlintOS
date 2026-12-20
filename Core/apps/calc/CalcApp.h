#pragma once

#include <stdbool.h>
#include "SystemUI.h"
#include "UICore.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes from RunNativeCalc() */
#define CALC_EXIT_HOME       0  /* Returned to Apps home */
#define CALC_EXIT_SHUTDOWN   2  /* User pressed SHIFT+ON or Auto-Off inside Calc */

/*
 * Runs the native CAS calculator and 2D function plotter on UI_Display.
 * Reuses the shared static CAS stack via CalcEngine and frees Giac heap
 * allocations before returning.
 */
int RunNativeCalc(UI_Display *disp);

#ifdef __cplusplus
}
#endif
