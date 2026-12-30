/**
 * @file Frontends/prime/PrimeEeApp.h
 * @brief HP Prime 320x240 RGB565 touch standalone EE App entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"

enum PrimeEeExit {
    PRIME_EE_HOME     = 0,
    PRIME_EE_HANDOFF  = 1,
    PRIME_EE_SHUTDOWN = 2,
};

int RunPrimeEe(flint::prime::PrimeDisplay *disp);
#endif
