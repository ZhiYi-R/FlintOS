/**
 * @file Core/apps/surface/SurfaceState.hpp
 * @brief Pure headless 3D surface plotting state machine.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "SurfacePlot.h"

namespace flint::surface {

using ::surface::Camera;
using ::surface::ExprBytes;
using ::surface::Half;
using ::surface::Hole;
using ::surface::Mesh;
using ::surface::Point;
using ::surface::Projection;
using ::surface::Side;

enum class SurfaceExit : int {
    Running = -1,
    Home = 0,
    Calc = 1,
    Shutdown = 2,
};

enum class SurfaceNotice : uint8_t {
    None = 0,
    SyntaxError,
    NoSurface,
    ExprFull,
    Cancelled,
    HomeHint,
};

enum class SurfaceContext : uint8_t {
    Busy = 0,
    Help,
    Edit,
    Section,
    Graph,
    Trace,
};

enum SurfaceDirty : uint8_t {
    kDirtyNone = 0x00U,
    kDirtyFull = 0x01U,
    kDirtyCamera = 0x02U,
    kDirtyTrace = 0x04U,
    kDirtyTraceSwitch = 0x08U,
    kDirtyProgress = 0x10U,
};

enum class SurfaceCmdKind : uint8_t {
    None = 0,
    ExitHome,
    ExitCalc,
    ExitShutdown,
    Cancel,
    OpenHelp,
    HelpNextPage,
    HelpClose,
    BeginEdit,
    EditCancel,
    EditSubmit,
    EditClear,
    EditCursorLeft,
    EditCursorRight,
    EditCursorHome,
    EditCursorEnd,
    EditBackspace,
    EditInsert,
    ToggleSection,
    SectionAxisX,
    SectionAxisY,
    SectionFirst,
    SectionLast,
    SectionReset,
    SectionMove,
    SectionToTrace,
    Orbit,
    Zoom,
    ResetView,
    NextDemo,
    ToggleWire,
    CycleRange,
    ToggleTrace,
    TraceMove,
};

struct SurfaceCommand {
    SurfaceCmdKind kind = SurfaceCmdKind::None;
    int8_t dx = 0;
    int8_t dy = 0;
    int8_t dz = 0;
    const char *text = nullptr;

    static constexpr SurfaceCommand simple(SurfaceCmdKind k) noexcept {
        return SurfaceCommand{k, 0, 0, 0, nullptr};
    }

    static constexpr SurfaceCommand insert(const char *s) noexcept {
        return SurfaceCommand{SurfaceCmdKind::EditInsert, 0, 0, 0, s};
    }

    static constexpr SurfaceCommand move(SurfaceCmdKind k, int8_t dx_, int8_t dy_, int8_t dz_ = 0) noexcept {
        return SurfaceCommand{k, dx_, dy_, dz_, nullptr};
    }
};

struct SurfaceStepResult {
    SurfaceExit exit = SurfaceExit::Running;
    bool clear_shift = false;
};

class SurfaceState {
public:
    static constexpr int kExampleCount = 6;
    static const char *example_expr(int idx) noexcept;

    SurfaceState() noexcept = default;

    void init();
    SurfaceContext context() const noexcept;
    SurfaceStepResult dispatch(const SurfaceCommand &cmd);
    void advance();

    uint8_t dirty() const noexcept { return dirty_; }
    void clear_dirty() noexcept { dirty_ = kDirtyNone; }
    void mark_full_redraw() noexcept { dirty_ |= kDirtyFull; }

    int section_height(int i) const noexcept;
    bool section_joins(int i) const noexcept;
    bool eval_traced(double &x, double &y, double &z, int &height_out) const noexcept;

    const Mesh &mesh() const noexcept { return mesh_; }
    const Camera &view() const noexcept { return view_; }
    bool editing() const noexcept { return editing_; }
    bool trace() const noexcept { return trace_; }
    bool wire() const noexcept { return wire_; }
    bool replace() const noexcept { return replace_; }
    bool help() const noexcept { return help_; }
    bool section() const noexcept { return section_; }
    bool along_y() const noexcept { return along_y_; }
    uint8_t help_page() const noexcept { return help_page_; }
    int col() const noexcept { return col_; }
    int row() const noexcept { return row_; }
    int demo() const noexcept { return demo_; }
    int caret() const noexcept { return caret_; }
    const char *draft() const noexcept { return draft_; }
    const char *limits() const noexcept { return limits_; }
    SurfaceNotice notice() const noexcept { return notice_; }
    void clear_notice() noexcept { notice_ = SurfaceNotice::None; }
    bool has_notice() const noexcept { return notice_ != SurfaceNotice::None; }

private:
    void begin_edit();
    void start_plot(const char *text, int radius, int example);
    void insert_text(const char *s);
    void handle_edit(const SurfaceCommand &cmd);
    void handle_section(const SurfaceCommand &cmd);

    Mesh mesh_{};
    Camera view_{};
    bool editing_ = false;
    bool trace_ = false;
    bool wire_ = true;
    bool replace_ = false;
    bool help_ = false;
    bool section_ = false;
    bool along_y_ = false;
    uint8_t help_page_ = 0U;
    uint8_t dirty_ = kDirtyNone;
    SurfaceNotice notice_ = SurfaceNotice::None;
    int col_ = Half;
    int row_ = Half;
    int demo_ = 0;
    int next_demo_ = 0;
    int caret_ = 0;
    char draft_[ExprBytes]{};
    char limits_[40]{};
};

static_assert(sizeof(SurfaceState) <= 6 * 1024, "3D state heap budget");

}  // namespace flint::surface
