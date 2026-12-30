#include <cassert>
#include <cmath>
#include <cstring>
#include <string>

#include "EeState.hpp"
#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::pal::os { void sleep_ms(uint32_t) {} }

// Lightweight CalcEngine stub for headless EeState verification
namespace fake_cas {
int eval_calls = 0;
std::string last_expr;
bool has_result = false;
CalcEvalResult next_res{};
}  // namespace fake_cas

CalcEngine::CalcEngine() = default;
CalcEngine::~CalcEngine() = default;
bool CalcEngine::start() { m_running = true; m_ready = true; return true; }
void CalcEngine::stop() { m_running = false; m_ready = false; m_busy = false; }
void CalcEngine::abortCurrent() { m_busy = false; }
bool CalcEngine::beginEval(const char *expr, bool, bool) {
    if (!expr || !*expr || m_busy) return false;
    ++fake_cas::eval_calls;
    fake_cas::last_expr = expr;
    m_busy = true;
    return true;
}
bool CalcEngine::takeEvalResult(CalcEvalResult *out) {
    if (!fake_cas::has_result || !out) return false;
    *out = fake_cas::next_res;
    fake_cas::has_result = false;
    m_busy = false;
    return true;
}

using namespace flint::ee;

namespace {

void test_handoff_to_sysplot_and_step_metrics() {
    flint::services::handoff::clear();
    flint::services::handoff::send_ee_sysplot("100/(s^2+10*s+100)");

    EeState st{};
    st.init(0.45, false);
    assert(st.tab == EeTab::Systems);
    assert(st.sys != nullptr && st.sys->tf.valid);
    assert(st.sys->n_poles == 2);
    // s^2 + 10s + 100 -> wn = 10, zeta = 0.5, Mp ~ 16.3%
    assert(st.sys->step.valid && st.sys->step.underdamped);
    assert(std::fabs(st.sys->step.wn - 10.0) < 1e-2);
    assert(std::fabs(st.sys->step.zeta - 0.5) < 1e-2);
    assert(st.sys->step.mp_pct > 15.0 && st.sys->step.mp_pct < 18.0);

    st.sys_set_kind(SYSPLOT_RLOCUS);
    assert(st.sys->kind == SYSPLOT_RLOCUS);
    assert(st.sys->rlocus.n_branches == 2);

    st.sys_set_kind(SYSPLOT_NYQUIST);
    assert(st.sys->kind == SYSPLOT_NYQUIST);

    st.sys_send_to_calc();
    assert(st.exit_state == EeExit::Handoff);
    flint::services::handoff::Handoff h{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Calc, h));
    assert(strcmp(h.text, "100/(s^2+10*s+100)") == 0);
}

void test_block_reduce_giac_and_bode_jump() {
    flint::services::handoff::clear();
    fake_cas::eval_calls = 0;
    fake_cas::has_result = false;

    EeState st{};
    st.init(0.45, true);
    st.open_tab(EeTab::Block);
    // Template 6: concrete 3rd-order s-domain loop
    st.block_load_tmpl(6);
    assert(st.block_run_solve(100U));
    assert(st.b_view == BlockView::Result);
    assert(st.is_cas_busy());
    assert(fake_cas::eval_calls == 1);
    assert(strncmp(fake_cas::last_expr.c_str(), "normal(", 7) == 0);

    // Feed back simplified rational TF from mock Giac
    fake_cas::next_res = {};
    fake_cas::next_res.status = CALC_OK;
    strcpy(fake_cas::next_res.output, "10/(s^3+5.5*s^2+4.5*s+10)");
    fake_cas::has_result = true;

    assert(st.tick(150U));
    assert(!st.is_cas_busy());
    assert(st.b_giac_ok);
    assert(strcmp(st.block_best_tf(), "10/(s^3+5.5*s^2+4.5*s+10)") == 0);

    // Jump straight from simplified block TF -> Systems Bode plot!
    assert(st.block_send_to_bode(200U));
    assert(st.tab == EeTab::Systems);
    assert(st.sys != nullptr && st.sys->tf.valid);
    assert(st.sys->n_poles == 3);
}

void test_circuit_tools_zero_cas() {
    flint::services::handoff::clear();
    EeState st{};
    st.init(0.45, false);
    // Zero-CAS tools must not start CalcEngine
    assert(st.engine == nullptr);

    st.open_tab(EeTab::Circuit);
    st.circuit_select_tool(CircuitTool::Phasor);
    st.c_form.set_field(0U, "100");
    st.c_form.set_field(1U, "100");
    st.circuit_recompute();
    assert(st.c_phasor_ok && std::fabs(st.c_zres.re - 50.0) < 1e-6);

    st.circuit_select_tool(CircuitTool::Rlc);
    st.c_form.set_field(0U, "100");
    st.c_form.set_field(1U, "10m");
    st.c_form.set_field(2U, "1u");
    st.circuit_recompute();
    assert(st.c_rlc.valid && std::fabs(st.c_rlc.q - 1.0) < 1e-4);

    st.circuit_select_tool(CircuitTool::Divider);
    st.c_form.set_field(0U, "10");
    st.c_form.set_field(1U, "10k");
    st.c_form.set_field(2U, "10k");
    st.circuit_recompute();
    assert(st.c_div.valid && std::fabs(st.c_div.vout - 5.0) < 1e-6);

    assert(st.engine == nullptr);
    assert(st.circuit_send_to_calc());
    assert(st.exit_state == EeExit::Handoff);
}

void test_formula_solver_flow() {
    flint::services::handoff::clear();
    fake_cas::eval_calls = 0;
    fake_cas::has_result = false;

    EeState st{};
    st.init(0.45, false);
    st.formula_select_cat(EE_CAT_CKT);
    assert(st.f_match_count > 0);
    st.formula_open_entry(st.f_matches[0]);
    assert(st.f_view == FormulaView::Solve);
    assert(st.formula_begin_solve(50U));
    assert(st.is_cas_busy());
    st.cancel_cas(80U);
    assert(!st.is_cas_busy());
}

}  // namespace

int main() {
    test_handoff_to_sysplot_and_step_metrics();
    test_block_reduce_giac_and_bode_jump();
    test_circuit_tools_zero_cas();
    test_formula_solver_flow();
    return 0;
}
