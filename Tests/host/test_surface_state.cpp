#include <cassert>
#include <cmath>
#include <cstring>

#include "SurfaceState.hpp"

// Pure stub for host-only SurfaceState test (no Giac/CalcEngine link).
bool calcEvalRpnXY(const uint8_t *, const uint8_t *, const double *, int,
                   double x, double y, double *out) {
    if (!out) return false;
    *out = std::sin(x) * std::cos(y);
    return true;
}

using namespace flint::surface;

int main() {
    SurfaceState st;
    st.init();
    assert(st.context() == SurfaceContext::Busy);

    // Advance until initial mesh completes
    int guard = 0;
    while (st.mesh().busy && ++guard < 100) {
        st.advance();
    }
    assert(!st.mesh().busy && st.mesh().ready);
    assert(st.context() == SurfaceContext::Graph);
    st.clear_dirty();

    // Orbit, zoom, toggle wire, reset view
    auto r = st.dispatch(SurfaceCommand::move(SurfaceCmdKind::Orbit, 2, -1));
    assert(r.exit == SurfaceExit::Running);
    assert((st.dirty() & kDirtyCamera) != 0U);
    st.clear_dirty();
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ToggleWire));
    assert(!st.wire() && (st.dirty() & kDirtyFull) != 0U);
    st.clear_dirty();
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ResetView));
    assert(st.col() == Half && st.row() == Half);

    // Trace toggle and move
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ToggleTrace));
    assert(st.context() == SurfaceContext::Trace);
    assert((st.dirty() & kDirtyTraceSwitch) != 0U);
    st.clear_dirty();
    st.dispatch(SurfaceCommand::move(SurfaceCmdKind::TraceMove, 2, 1));
    assert(st.col() == Half + 2 && st.row() == Half + 1);
    assert((st.dirty() & kDirtyTrace) != 0U);
    double x = 0, y = 0, z = 0;
    int h = Hole;
    assert(st.eval_traced(x, y, z, h));
    assert(h != Hole);

    // Section slice toggle, axis switch, move, jump, and return to trace
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ToggleSection));
    assert(st.context() == SurfaceContext::Section);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::SectionAxisY));
    assert(st.along_y());
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::SectionFirst));
    assert(st.row() == 0);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::SectionLast));
    assert(st.row() == Side - 1);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::SectionToTrace));
    assert(st.context() == SurfaceContext::Trace);

    // Edit flow: syntax error notice, valid expression submit
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::BeginEdit));
    assert(st.context() == SurfaceContext::Edit);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::EditClear));
    st.dispatch(SurfaceCommand::insert("x^2+y^2"));
    assert(std::strcmp(st.draft(), "x^2+y^2") == 0);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::EditSubmit));
    assert(st.context() == SurfaceContext::Busy);
    guard = 0;
    while (st.mesh().busy && ++guard < 100) st.advance();
    assert(st.mesh().ready && std::strcmp(st.mesh().shown.text, "x^2+y^2") == 0);

    // Help & exits
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::OpenHelp));
    assert(st.context() == SurfaceContext::Help);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::HelpNextPage));
    assert(st.help_page() == 1U);
    st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::HelpClose));
    assert(st.context() == SurfaceContext::Graph);
    assert(st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::Cancel)).exit == SurfaceExit::Home);
    assert(st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ExitCalc)).exit == SurfaceExit::Calc);
    assert(st.dispatch(SurfaceCommand::simple(SurfaceCmdKind::ExitShutdown)).exit == SurfaceExit::Shutdown);

    return 0;
}
