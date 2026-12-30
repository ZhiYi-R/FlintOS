/**
 * @file Frontends/prime/PrimeMatrixApp.h
 * @brief HP Prime 320x240 RGB565 touch standalone Matrix App entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"

enum PrimeMatrixExit {
    PRIME_MATRIX_HOME     = 0,
    PRIME_MATRIX_HANDOFF  = 1,
    PRIME_MATRIX_SHUTDOWN = 2,
};

int RunPrimeMatrix(flint::prime::PrimeDisplay *disp);
#endif
