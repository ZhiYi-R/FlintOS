#include <cassert>
#include <cmath>
#include <cstring>
#include <string>

#include "SolverState.hpp"
#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::pal::os { void sleep_ms(uint32_t) {} }

namespace fake_cas {
std::string last_expr;
bool has_res = false;
CalcEvalResult next_res{};
}  // namespace fake_cas

CalcEngine::CalcEngine() = default;
CalcEngine::~CalcEngine() = default;
bool CalcEngine::start() { m_running = true; m_ready = true; return true; }
void CalcEngine::stop() { m_running = false; m_ready = false; m_busy = false; }
void CalcEngine::abortCurrent() { m_busy = false; }
bool CalcEngine::beginEval(const char *expr, bool, bool) {
    if (!expr || !*expr || m_busy) return false;
    fake_cas::last_expr = expr;
    m_busy = true;
    return true;
}
bool CalcEngine::takeEvalResult(CalcEvalResult *out) {
    if (!fake_cas::has_res || !out) return false;
    *out = fake_cas::next_res;
    fake_cas::has_res = false;
    m_busy = false;
    return true;
}

using namespace flint::solver;

namespace {

bool approx(double a, double b, double eps = 1e-4) {
    return std::fabs(a - b) <= eps * std::fmax(1.0, std::fabs(b));
}

void test_poly_complex_roots_zero_cas() {
    SolverState st{};
    st.init(false);
    // Default s^2 + 2s + 5 = 0 -> -1 +/- 2j
    assert(st.poly_solve(0U));
    assert(st.engine == nullptr);
    assert(st.poly_n_roots == 2);
    assert(approx(st.poly_roots[0].re, -1.0));
    assert(approx(std::fabs(st.poly_roots[0].im), 2.0));

    // Characteristic polynomial handoff to EE Bode plot
    flint::services::handoff::clear();
    assert(st.poly_send_to_bode());
    flint::services::handoff::Handoff h{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Ee, h));
    assert(h.kind == flint::services::handoff::PayloadKind::OpenEeSysPlot);
    assert(strstr(h.text, "s^2") != nullptr);
}

void test_complex_linear_phasor_zero_cas() {
    SolverState st{};
    st.init(false);
    // 2x2 real system: 2x + y = 5, x - y = 1 -> x = 2, y = 1
    st.lin_set_size(2U);
    strcpy(st.lin_cells[0][0], "2"); strcpy(st.lin_cells[0][1], "1"); strcpy(st.lin_cells[0][2], "5");
    strcpy(st.lin_cells[1][0], "1"); strcpy(st.lin_cells[1][1], "-1"); strcpy(st.lin_cells[1][2], "1");
    assert(st.lin_solve(0U));
    assert(st.engine == nullptr);
    assert(approx(st.lin_x[0].re, 2.0) && approx(st.lin_x[0].im, 0.0));
    assert(approx(st.lin_x[1].re, 1.0) && approx(st.lin_x[1].im, 0.0));

    // 2x2 AC complex phasor system: (1+j)*V1 = 2j -> V1 = 1+j
    strcpy(st.lin_cells[0][0], "1+j"); strcpy(st.lin_cells[0][1], "0"); strcpy(st.lin_cells[0][2], "2j");
    strcpy(st.lin_cells[1][0], "0");   strcpy(st.lin_cells[1][1], "1"); strcpy(st.lin_cells[1][2], "10<0");
    assert(st.lin_solve(0U));
    assert(approx(st.lin_x[0].re, 1.0) && approx(st.lin_x[0].im, 1.0));
    assert(approx(st.lin_x[1].re, 10.0) && approx(st.lin_x[1].im, 0.0));

    // Singular matrix check
    strcpy(st.lin_cells[0][0], "1"); strcpy(st.lin_cells[0][1], "2");
    strcpy(st.lin_cells[1][0], "2"); strcpy(st.lin_cells[1][1], "4");
    assert(!st.lin_solve(0U));
    assert(st.lin_singular);
}

void test_ode_rk4_zero_cas() {
    SolverState st{};
    st.init(false);
    // First-order RC step: a=0, b=1, c=1, u=1, y(0)=0 -> y(t) = 1 - exp(-t)
    st.ode_rk4_form.set_field(0U, "0");
    st.ode_rk4_form.set_field(1U, "1");
    st.ode_rk4_form.set_field(2U, "1");
    st.ode_rk4_form.set_field(3U, "1");
    st.ode_rk4_form.set_field(4U, "0");
    st.ode_rk4_form.set_field(5U, "0");
    st.ode_rk4_form.set_field(6U, "0.1");
    assert(st.ode_run_rk4(0U));
    assert(st.engine == nullptr);
    assert(st.ode_rk4_count == kRk4MaxPts);
    // At index 10 -> t = 1.0 -> y(1) = 1 - e^-1 = 0.6321205588
    assert(approx(st.ode_rk4_pts[10].t, 1.0));
    assert(approx(st.ode_rk4_pts[10].y, 1.0 - std::exp(-1.0), 1e-5));
}

void test_nonlin_and_desolve_cas_queries() {
    SolverState st{};
    st.init(false);
    fake_cas::has_res = false;
    assert(st.nonlin_begin_solve(10U));
    assert(st.is_cas_busy());
    assert(strncmp(fake_cas::last_expr.c_str(), "fsolve(", 7) == 0);
    fake_cas::next_res = {};
    fake_cas::next_res.status = CALC_OK;
    strcpy(fake_cas::next_res.output, "2.09455");
    fake_cas::has_res = true;
    assert(st.tick(50U));
    assert(st.nonlin_ok && strcmp(st.nonlin_out, "2.09455") == 0);

    assert(st.ode_begin_desolve(60U));
    assert(strncmp(fake_cas::last_expr.c_str(), "desolve(", 8) == 0);
}

}  // namespace

int main() {
    test_poly_complex_roots_zero_cas();
    test_complex_linear_phasor_zero_cas();
    test_ode_rk4_zero_cas();
    test_nonlin_and_desolve_cas_queries();
    return 0;
}
