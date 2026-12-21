/**
 * @file Core/services/RemoteCalc.cpp
 * @brief Implementation of the foreground remote calculation RPC broker.
 */
#include "services/RemoteCalc.hpp"

#include <string.h>

#include "pal/os.hpp"

namespace flint::services::remote_calc {

namespace {

enum class State : uint8_t {
    Idle = 0,
    Pending,
    Running,
    Done,
};

struct ScopedCrit {
    ScopedCrit() noexcept { flint::pal::os::enter_critical(); }
    ~ScopedCrit() noexcept { flint::pal::os::exit_critical(); }
};

State s_state = State::Idle;
bool s_abort_req = false;
bool s_calc_active = false;
Request s_req{};
Response s_resp{};

}  // namespace

bool submit(const Request &req) noexcept {
    ScopedCrit lock;
    if (s_state != State::Idle) return false;
    s_req = req;
    s_req.expr[CALC_EXPR_MAX - 1U] = '\0';
    s_resp = {};
    s_abort_req = false;
    s_state = State::Pending;
    return true;
}

void request_abort() noexcept {
    ScopedCrit lock;
    if (s_state == State::Pending) {
        s_resp = {};
        s_resp.calc_status = CALC_ERR_ABORTED;
        strncpy(s_resp.output, "Cancelled", sizeof(s_resp.output) - 1U);
        s_abort_req = false;
        s_state = State::Done;
    } else if (s_state == State::Running) {
        s_abort_req = true;
    }
}

bool take_done(Response &out) noexcept {
    ScopedCrit lock;
    if (s_state != State::Done) return false;
    out = s_resp;
    s_abort_req = false;
    s_state = State::Idle;
    return true;
}

bool is_busy() noexcept {
    ScopedCrit lock;
    return s_state == State::Pending || s_state == State::Running;
}

bool has_pending() noexcept {
    ScopedCrit lock;
    return s_state == State::Pending;
}

bool take_pending(Request &out) noexcept {
    ScopedCrit lock;
    if (s_state != State::Pending) return false;
    out = s_req;
    s_abort_req = false;
    s_state = State::Running;
    return true;
}

bool consume_abort() noexcept {
    ScopedCrit lock;
    if (!s_abort_req) return false;
    s_abort_req = false;
    return true;
}

void complete(const CalcEvalResult &res) noexcept {
    ScopedCrit lock;
    if (s_state != State::Running && s_state != State::Pending) return;
    s_resp.calc_status = res.status;
    s_resp.is_approx = res.is_approx;
    s_resp.elapsed_ms = res.elapsed_ms;
    memcpy(s_resp.output, res.output, sizeof(s_resp.output));
    s_resp.output[sizeof(s_resp.output) - 1U] = '\0';
    memcpy(s_resp.alternate, res.alternate, sizeof(s_resp.alternate));
    s_resp.alternate[sizeof(s_resp.alternate) - 1U] = '\0';
    s_abort_req = false;
    s_state = State::Done;
}

void set_calc_active(bool active) noexcept {
    ScopedCrit lock;
    s_calc_active = active;
}

bool is_calc_active() noexcept {
    ScopedCrit lock;
    return s_calc_active;
}

void reset() noexcept {
    ScopedCrit lock;
    s_state = State::Idle;
    s_abort_req = false;
    s_req = {};
    s_resp = {};
}

}  // namespace flint::services::remote_calc
