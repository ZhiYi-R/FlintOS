/**
 * @file Core/services/RemoteCalc.hpp
 * @brief Thread-safe single-slot RPC broker for foreground remote calculation.
 */
#pragma once

#include <stdint.h>

#include "CalcEngine.h"

namespace flint::services::remote_calc {

struct Request {
    char expr[CALC_EXPR_MAX];
    bool approx;
    bool has_deg_override;
    bool deg_override;
};

struct Response {
    CalcStatus calc_status;
    bool is_approx;
    uint32_t elapsed_ms;
    char output[CALC_OUT_MAX];
    char alternate[CALC_OUT_MAX];
};

// Called by USB HID task (producer)
bool submit(const Request &req) noexcept;
void request_abort() noexcept;
bool take_done(Response &out) noexcept;
bool is_busy() noexcept;

// Called by SystemUI / SurfaceApp / CalcState (consumer)
bool has_pending() noexcept;
bool take_pending(Request &out) noexcept;
bool consume_abort() noexcept;
void complete(const CalcEvalResult &res) noexcept;
void set_calc_active(bool active) noexcept;
bool is_calc_active() noexcept;

// Called on USB disconnect or unit test reset
void reset() noexcept;

}  // namespace flint::services::remote_calc
