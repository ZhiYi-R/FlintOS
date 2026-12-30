#include <cassert>
#include <cstring>
#include <string>

#include "MatrixState.hpp"
#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::pal::os { void sleep_ms(uint32_t) {} }

namespace fake_cas {
std::string last_expr;
bool has_eval = false;
CalcEvalResult next_eval{};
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
    if (!fake_cas::has_eval || !out) return false;
    *out = fake_cas::next_eval;
    fake_cas::has_eval = false;
    m_busy = false;
    return true;
}
bool CalcEngine::beginGrid(const CalcGrid &, bool) { return false; }
bool CalcEngine::takeGrid(CalcGrid *) { return false; }

using namespace flint::matrix;

int main() {
    flint::services::handoff::clear();
    MatrixState st{};
    st.init(false);

    st.open_slot(0U, 0U);
    assert(st.view == MatrixView::Editor);
    assert(st.rows == 2U && st.cols == 2U);

    // Edit symbolic & complex entries: [[0,1],[-5,-2]]
    strcpy(st.cells[0][0], "0");
    strcpy(st.cells[0][1], "1");
    strcpy(st.cells[1][0], "-5");
    strcpy(st.cells[1][1], "-2");

    // 1. State-space resolvent (s*I - A)^-1
    assert(st.run_tool(MatrixTool::Resolvent, 10U));
    assert(st.view == MatrixView::Result);
    assert(st.is_cas_busy());
    assert(strcmp(fake_cas::last_expr.c_str(), "normal(inv(s*idn(2)-([[0,1],[-5,-2]])))") == 0);

    fake_cas::next_eval = {};
    fake_cas::next_eval.status = CALC_OK;
    strcpy(fake_cas::next_eval.output, "[[(s+2)/(s^2+2*s+5),1/(s^2+2*s+5)],[-5/(s^2+2*s+5),s/(s^2+2*s+5)]]");
    fake_cas::has_eval = true;
    assert(st.tick(20U));
    assert(st.res_ok);

    // 2. Characteristic polynomial -> Bode handoff
    assert(st.run_tool(MatrixTool::CharPoly, 30U));
    assert(strcmp(fake_cas::last_expr.c_str(), "pcar([[0,1],[-5,-2]],s)") == 0);
    fake_cas::next_eval = {};
    fake_cas::next_eval.status = CALC_OK;
    strcpy(fake_cas::next_eval.output, "s^2+2*s+5");
    fake_cas::has_eval = true;
    assert(st.tick(40U));
    assert(st.res_ok);
    assert(st.send_result_to_bode(50U));
    flint::services::handoff::Handoff h{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Ee, h));
    assert(h.kind == flint::services::handoff::PayloadKind::OpenEeSysPlot);
    assert(strcmp(h.text, "1/(s^2+2*s+5)") == 0);

    // 3. Non-square guard for det()
    st.resize(0, +1);  // 2x3
    assert(!st.run_tool(MatrixTool::Det, 60U));
    return 0;
}
