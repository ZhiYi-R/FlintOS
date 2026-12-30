/**
 * @file Frontends/prime/PrimeProbApp.h
 * @brief HP Prime 320x240 RGB565 touch standalone Prob App entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"

enum PrimeProbExit {
    PRIME_PROB_HOME     = 0,
    PRIME_PROB_HANDOFF  = 1,
    PRIME_PROB_SHUTDOWN = 2,
};

int RunPrimeProb(flint::prime::PrimeDisplay *disp);
#endif
