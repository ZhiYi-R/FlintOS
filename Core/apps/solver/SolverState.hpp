/**
 * @file Core/apps/solver/SolverState.hpp
 * @brief Standalone Solver App state machine (Poly 2-8, Complex Linear 2-5, Nonlinear, ODE/RK4).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "CalcEngine.h"
#include "CalcSysPlot.h"
#include "CircuitPhasor.hpp"
#include "ui/FormState.hpp"

namespace flint::solver {

enum class SolverTab : uint8_t {
    Poly   = 0,  // 2..8th order polynomial complex roots (zero-CAS)
    Linear = 1,  // 2x2..5x5 real/complex phasor linear system (zero-CAS)
    Nonlin = 2,  // Nonlinear equation(s) via Giac fsolve/solve
    Ode    = 3,  // Circuit ODE: symbolic desolve OR zero-CAS 2nd-order RK4 table
    Count  = 4,
};

enum class SolverExit : uint8_t {
    Running = 0,
    Home,
    Handoff,
    Shutdown,
};

static constexpr int kLinMaxN   = 5;
static constexpr int kRk4MaxPts = 21;

struct Rk4Point {
    double t = 0.0;
    double y = 0.0;
    double dy = 0.0;
};

struct SolverState {
    SolverTab tab = SolverTab::Poly;
    SolverExit exit_state = SolverExit::Running;
    bool tab_picker_open = false;
    uint8_t tab_picker_sel = 0U;
    bool chinese = false;
    bool dirty = true;

    char toast[72]{};
    uint32_t toast_until_ms = 0U;

    // Lazy Giac worker (used only for Nonlin and Symbolic ODE)
    CalcEngine *engine = nullptr;
    CalcEvalResult tmp_eval{};
    enum class CasJob : uint8_t { None = 0, NonlinSolve, OdeDesolve };
    CasJob cas_job = CasJob::None;

    // --- Tab 0: Polynomial roots (degree 2..8, zero-CAS Aberth-Ehrlich) ---
    uint8_t poly_deg = 2U;  // 2..8
    flint::ui::FormState<9, 20> poly_form{};  // a_n .. a_0
    bool poly_show_res = false;
    bool poly_polar = false;
    int poly_n_roots = 0;
    int poly_res_scroll = 0;
    SysCplx poly_roots[SYS_MAX_DEG]{};

    // --- Tab 1: Complex Linear System A*x = b (2..5 vars, zero-CAS Gaussian elim) ---
    uint8_t lin_n = 2U;  // 2..5
    uint8_t lin_r = 0U;
    uint8_t lin_c = 0U;  // 0..lin_n (lin_n = RHS b_r)
    char lin_cells[kLinMaxN][kLinMaxN + 1][20]{};
    bool lin_show_res = false;
    bool lin_ok = false;
    bool lin_singular = false;
    bool lin_polar = true;
    int lin_res_scroll = 0;
    flint::ee::Cplx lin_x[kLinMaxN]{};
    flint::ee::Cplx lin_det{};

    // --- Tab 2: Nonlinear solver (fsolve / solve via Giac) ---
    bool nonlin_symbolic = false;  // false = fsolve, true = solve
    flint::ui::FormState<3, 64> nonlin_form{};  // 0: Eq, 1: Var, 2: Guess
    char nonlin_out[CALC_OUT_MAX]{};
    bool nonlin_ok = false;

    // --- Tab 3: Circuit ODE (Symbolic desolve OR Zero-CAS 2nd-order RK4) ---
    bool ode_rk4_mode = false;
    // Symbolic form: 0=ODE, 1=IC, 2=Var
    flint::ui::FormState<3, 64> ode_sym_form{};
    char ode_sym_out[CALC_OUT_MAX]{};
    bool ode_sym_ok = false;
    // RK4 form: a*y'' + b*y' + c*y = u, y(0), y'(0), step h
    flint::ui::FormState<7, 16> ode_rk4_form{};
    bool ode_rk4_show = false;
    int ode_rk4_count = 0;
    int ode_rk4_scroll = 0;
    Rk4Point ode_rk4_pts[kRk4MaxPts]{};

    SolverState() noexcept = default;
    ~SolverState() noexcept;

    SolverState(const SolverState &) = delete;
    SolverState &operator=(const SolverState &) = delete;

    void init(bool zh) noexcept;
    void shutdown_resources() noexcept;
    void set_toast(const char *msg, uint32_t now_ms) noexcept;
    bool tick(uint32_t now_ms) noexcept;
    void open_tab(SolverTab next_tab) noexcept;

    // Tab 0: Poly
    void poly_set_deg(uint8_t deg) noexcept;
    bool poly_solve(uint32_t now_ms) noexcept;
    bool poly_send_to_calc() noexcept;
    bool poly_send_to_bode() noexcept;

    // Tab 1: Complex Linear
    void lin_set_size(uint8_t n) noexcept;
    bool lin_insert_text(const char *s) noexcept;
    bool lin_backspace() noexcept;
    void lin_clear_cell() noexcept;
    bool lin_solve(uint32_t now_ms) noexcept;
    bool lin_send_to_calc() noexcept;

    // Tab 2: Nonlinear
    bool nonlin_begin_solve(uint32_t now_ms) noexcept;
    bool nonlin_send_to_calc() noexcept;

    // Tab 3: ODE
    bool ode_begin_desolve(uint32_t now_ms) noexcept;
    bool ode_run_rk4(uint32_t now_ms) noexcept;
    bool ode_send_to_calc() noexcept;

    // Async CAS
    bool ensure_engine(uint32_t now_ms) noexcept;
    void cancel_cas(uint32_t now_ms) noexcept;
    bool is_cas_busy() const noexcept { return cas_job != CasJob::None; }

    static const char *tab_label(SolverTab t, bool zh) noexcept;
};

}  // namespace flint::solver
