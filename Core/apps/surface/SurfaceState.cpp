/**
 * @file Core/apps/surface/SurfaceState.cpp
 * @brief Pure headless 3D surface plotting state machine implementation.
 */

#include "SurfaceState.hpp"

#include <stdio.h>
#include <string.h>

namespace flint::surface {

namespace {

const char *const kExamples[SurfaceState::kExampleCount] = {
    "sin(x)*cos(y)",
    "x^2-y^2",
    "cos(2*sqrt(x^2+y^2))",
    "sqrt(9-x^2-y^2)",
    "x*y",
    "exp(-(x^2+y^2)/4)",
};

}  // namespace

const char *SurfaceState::example_expr(int idx) noexcept {
    if (idx < 0 || idx >= kExampleCount) return kExamples[0];
    return kExamples[idx];
}

void SurfaceState::init() {
    view_.reset();
    col_ = Half;
    row_ = Half;
    editing_ = false;
    trace_ = false;
    wire_ = true;
    replace_ = false;
    help_ = false;
    section_ = false;
    along_y_ = false;
    help_page_ = 0U;
    notice_ = SurfaceNotice::None;
    dirty_ = kDirtyFull;
    demo_ = 0;
    next_demo_ = 0;
    caret_ = 0;
    draft_[0] = '\0';
    limits_[0] = '\0';
    mesh_.start(kExamples[0], 4);
}

SurfaceContext SurfaceState::context() const noexcept {
    if (mesh_.busy) return SurfaceContext::Busy;
    if (help_) return SurfaceContext::Help;
    if (editing_) return SurfaceContext::Edit;
    if (section_) return SurfaceContext::Section;
    if (trace_) return SurfaceContext::Trace;
    return SurfaceContext::Graph;
}

void SurfaceState::begin_edit() {
    strcpy(draft_, mesh_.ready ? mesh_.shown.text : kExamples[0]);
    caret_ = static_cast<int>(strlen(draft_));
    editing_ = true;
    replace_ = true;
    trace_ = false;
}

void SurfaceState::start_plot(const char *text, int radius, int example) {
    if (!mesh_.start(text, radius)) {
        notice_ = SurfaceNotice::SyntaxError;
        return;
    }
    next_demo_ = example;
}

void SurfaceState::advance() {
    const Mesh::Result r = mesh_.advance();
    if (r == Mesh::Running) {
        if (mesh_.row % 5 == 0) {
            dirty_ |= kDirtyProgress;
        }
        return;
    }
    dirty_ |= kDirtyFull;
    if (r == Mesh::NoSurface) {
        notice_ = SurfaceNotice::NoSurface;
        if (!mesh_.ready && !editing_) {
            begin_edit();
        }
        return;
    }
    editing_ = false;
    trace_ = false;
    section_ = false;
    demo_ = next_demo_;
    col_ = Half;
    row_ = Half;
    snprintf(limits_, sizeof(limits_), "XY +/-%d  Z %.3g..%.3g",
             mesh_.span, static_cast<double>(mesh_.low), static_cast<double>(mesh_.high));
}

void SurfaceState::insert_text(const char *s) {
    if (s == nullptr) return;
    const int n = replace_ ? 0 : static_cast<int>(strlen(draft_));
    const int k = static_cast<int>(strlen(s));
    if (n + k >= ExprBytes) {
        notice_ = SurfaceNotice::ExprFull;
        return;
    }
    if (replace_) {
        draft_[0] = '\0';
        caret_ = 0;
        replace_ = false;
    }
    memmove(draft_ + caret_ + k, draft_ + caret_, static_cast<size_t>(n - caret_ + 1));
    memcpy(draft_ + caret_, s, static_cast<size_t>(k));
    caret_ += k;
}

void SurfaceState::handle_edit(const SurfaceCommand &cmd) {
    switch (cmd.kind) {
    case SurfaceCmdKind::EditCancel:
        if (mesh_.ready) {
            editing_ = false;
        } else {
            notice_ = SurfaceNotice::HomeHint;
        }
        break;
    case SurfaceCmdKind::EditSubmit:
        replace_ = false;
        start_plot(draft_, mesh_.ready ? mesh_.span : 4, -1);
        break;
    case SurfaceCmdKind::EditClear:
        replace_ = false;
        draft_[0] = '\0';
        caret_ = 0;
        break;
    case SurfaceCmdKind::EditCursorLeft:
        replace_ = false;
        if (caret_ > 0) --caret_;
        break;
    case SurfaceCmdKind::EditCursorRight:
        replace_ = false;
        if (draft_[caret_] != '\0') ++caret_;
        break;
    case SurfaceCmdKind::EditCursorHome:
        replace_ = false;
        caret_ = 0;
        break;
    case SurfaceCmdKind::EditCursorEnd:
        replace_ = false;
        caret_ = static_cast<int>(strlen(draft_));
        break;
    case SurfaceCmdKind::EditBackspace:
        if (replace_) {
            replace_ = false;
            draft_[0] = '\0';
            caret_ = 0;
        } else if (caret_ > 0) {
            memmove(draft_ + caret_ - 1, draft_ + caret_, strlen(draft_ + caret_) + 1U);
            --caret_;
        }
        break;
    case SurfaceCmdKind::EditInsert:
        insert_text(cmd.text);
        break;
    default:
        break;
    }
}

void SurfaceState::handle_section(const SurfaceCommand &cmd) {
    int &i = along_y_ ? row_ : col_;
    int &fixed = along_y_ ? col_ : row_;
    switch (cmd.kind) {
    case SurfaceCmdKind::SectionToTrace:
        trace_ = true;
        section_ = false;
        dirty_ |= kDirtyFull;
        break;
    case SurfaceCmdKind::Cancel:
    case SurfaceCmdKind::ToggleSection:
        section_ = false;
        dirty_ |= kDirtyFull;
        break;
    case SurfaceCmdKind::SectionAxisX:
        if (along_y_) {
            along_y_ = false;
            dirty_ |= kDirtyFull;
        }
        break;
    case SurfaceCmdKind::SectionAxisY:
        if (!along_y_) {
            along_y_ = true;
            dirty_ |= kDirtyFull;
        }
        break;
    case SurfaceCmdKind::SectionFirst:
        if (i != 0) {
            i = 0;
            dirty_ |= kDirtyTrace;
        }
        break;
    case SurfaceCmdKind::SectionLast:
        if (i != Side - 1) {
            i = Side - 1;
            dirty_ |= kDirtyTrace;
        }
        break;
    case SurfaceCmdKind::SectionReset:
        if (fixed != Half) {
            fixed = Half;
            dirty_ |= kDirtyFull;
        }
        if (i != Half) {
            i = Half;
            dirty_ |= kDirtyTrace;
        }
        break;
    case SurfaceCmdKind::SectionMove: {
        const int next = i + cmd.dx;
        const int cut = fixed + cmd.dy;
        if (static_cast<unsigned>(cut) < static_cast<unsigned>(Side) && cut != fixed) {
            fixed = cut;
            dirty_ |= kDirtyFull;
        }
        if (static_cast<unsigned>(next) < static_cast<unsigned>(Side) && next != i) {
            i = next;
            dirty_ |= kDirtyTrace;
        }
        break;
    }
    default:
        break;
    }
}

SurfaceStepResult SurfaceState::dispatch(const SurfaceCommand &cmd) {
    SurfaceStepResult res{};
    switch (cmd.kind) {
    case SurfaceCmdKind::None:
        return res;
    case SurfaceCmdKind::ExitHome:
        res.exit = SurfaceExit::Home;
        return res;
    case SurfaceCmdKind::ExitCalc:
        res.exit = SurfaceExit::Calc;
        return res;
    case SurfaceCmdKind::ExitShutdown:
        res.exit = SurfaceExit::Shutdown;
        return res;
    default:
        break;
    }

    if (mesh_.busy) {
        if (cmd.kind == SurfaceCmdKind::Cancel) {
            res.clear_shift = true;
            dirty_ |= kDirtyFull;
            mesh_.cancel();
            if (!mesh_.ready && !editing_) {
                begin_edit();
            }
            notice_ = SurfaceNotice::Cancelled;
        }
        return res;
    }

    if (notice_ != SurfaceNotice::None) {
        dirty_ |= kDirtyFull;
        notice_ = SurfaceNotice::None;
    }
    res.clear_shift = true;

    if (help_) {
        if (cmd.kind == SurfaceCmdKind::HelpNextPage) {
            help_page_ ^= 1U;
        } else {
            help_ = false;
        }
        dirty_ |= kDirtyFull;
        return res;
    }

    if (cmd.kind == SurfaceCmdKind::OpenHelp) {
        help_ = true;
        help_page_ = 0U;
        dirty_ |= kDirtyFull;
        return res;
    }

    if (editing_) {
        if (!mesh_.ready && cmd.kind == SurfaceCmdKind::EditCancel) {
            res.exit = SurfaceExit::Home;
            return res;
        }
        dirty_ |= kDirtyFull;
        handle_edit(cmd);
        return res;
    }

    if (section_) {
        handle_section(cmd);
        return res;
    }

    switch (cmd.kind) {
    case SurfaceCmdKind::ToggleSection:
        if (mesh_.ready) {
            section_ = true;
            along_y_ = false;
            dirty_ |= kDirtyFull;
        }
        break;
    case SurfaceCmdKind::TraceMove:
        if (trace_) {
            if (static_cast<unsigned>(col_ + cmd.dx) < static_cast<unsigned>(Side) &&
                static_cast<unsigned>(row_ + cmd.dy) < static_cast<unsigned>(Side)) {
                col_ += cmd.dx;
                row_ += cmd.dy;
                dirty_ |= kDirtyTrace;
            }
        }
        break;
    case SurfaceCmdKind::Orbit:
    case SurfaceCmdKind::Zoom: {
        const Camera before = view_;
        view_.move(cmd.dx, cmd.dy, cmd.dz);
        if (before.azimuth != view_.azimuth ||
            before.elevation != view_.elevation ||
            before.zoom != view_.zoom) {
            dirty_ |= kDirtyCamera;
        }
        break;
    }
    case SurfaceCmdKind::ResetView: {
        const Camera before = view_;
        view_.reset();
        if (before.azimuth != view_.azimuth ||
            before.elevation != view_.elevation ||
            before.zoom != view_.zoom) {
            dirty_ |= kDirtyCamera;
        }
        if (trace_ && (col_ != Half || row_ != Half)) {
            dirty_ |= kDirtyTrace;
        }
        col_ = Half;
        row_ = Half;
        break;
    }
    case SurfaceCmdKind::BeginEdit:
        begin_edit();
        dirty_ |= kDirtyFull;
        break;
    case SurfaceCmdKind::NextDemo: {
        const int example = (demo_ + 1) % kExampleCount;
        start_plot(kExamples[example], 4, example);
        dirty_ |= kDirtyFull;
        break;
    }
    case SurfaceCmdKind::ToggleWire:
        wire_ = !wire_;
        dirty_ |= kDirtyFull;
        break;
    case SurfaceCmdKind::CycleRange:
        start_plot(mesh_.shown.text, (mesh_.span < 16) ? (mesh_.span * 2) : 1, demo_);
        dirty_ |= kDirtyFull;
        break;
    case SurfaceCmdKind::ToggleTrace:
        trace_ = !trace_;
        dirty_ |= kDirtyTraceSwitch;
        break;
    case SurfaceCmdKind::Cancel:
        if (trace_) {
            trace_ = false;
            dirty_ |= kDirtyTraceSwitch;
        } else {
            res.exit = SurfaceExit::Home;
        }
        break;
    default:
        break;
    }
    return res;
}

int SurfaceState::section_height(int i) const noexcept {
    const int fixed = along_y_ ? col_ : row_;
    return mesh_.heights[along_y_ ? (i * Side + fixed) : (fixed * Side + i)];
}

bool SurfaceState::section_joins(int i) const noexcept {
    const int fixed = along_y_ ? col_ : row_;
    const int stride = along_y_ ? 1 : (Side - 1);
    const int at = along_y_ ? (i * (Side - 1) + fixed) : (fixed * (Side - 1) + i);
    return (fixed < Side - 1 && mesh_.tones[at]) || (fixed > 0 && mesh_.tones[at - stride]);
}

bool SurfaceState::eval_traced(double &x, double &y, double &z, int &height_out) const noexcept {
    height_out = mesh_.heights[row_ * Side + col_];
    x = Mesh::axis(col_, mesh_.span);
    y = Mesh::axis(row_, mesh_.span);
    z = 0.0;
    return height_out != Hole && mesh_.shown.point(x, y, z);
}

}  // namespace flint::surface
