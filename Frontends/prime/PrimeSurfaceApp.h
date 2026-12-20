/**
 * @file Frontends/prime/PrimeSurfaceApp.h
 * @brief HP Prime 320x240 RGB565 touch 3D surface plotting app entrypoint.
 */
#pragma once

#ifdef __cplusplus
#include "PrimeDisplay.hpp"
enum PrimeSurfaceExit {
    PRIME_SURFACE_HOME     = 0,
    PRIME_SURFACE_CALC     = 1,
    PRIME_SURFACE_SHUTDOWN = 2,
};
int RunPrimeSurface(flint::prime::PrimeDisplay *disp);
#endif
