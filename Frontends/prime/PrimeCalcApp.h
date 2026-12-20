/**
 * @file Frontends/prime/PrimeCalcApp.h
 * @brief HP Prime 320x240 RGB565 touch calculator app entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"
int RunPrimeCalc(flint::prime::PrimeDisplay *disp);
#endif
