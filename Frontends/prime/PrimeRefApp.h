/**
 * @file Frontends/prime/PrimeRefApp.h
 * @brief HP Prime 320x240 RGB565 touch standalone Engineering Reference App entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"

enum PrimeRefExit {
    PRIME_REF_HOME     = 0,
    PRIME_REF_HANDOFF  = 1,
    PRIME_REF_SHUTDOWN = 2,
};

int RunPrimeRef(flint::prime::PrimeDisplay *disp);
#endif
