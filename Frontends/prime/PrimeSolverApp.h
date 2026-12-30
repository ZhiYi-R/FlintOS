/**
 * @file Frontends/prime/PrimeSolverApp.h
 * @brief HP Prime 320x240 RGB565 touch standalone Solver App entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"

enum PrimeSolverExit {
    PRIME_SOLVER_HOME     = 0,
    PRIME_SOLVER_HANDOFF  = 1,
    PRIME_SOLVER_SHUTDOWN = 2,
};

int RunPrimeSolver(flint::prime::PrimeDisplay *disp);
#endif
