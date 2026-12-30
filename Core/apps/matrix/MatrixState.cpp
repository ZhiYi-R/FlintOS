/**
 * @file Core/apps/matrix/MatrixState.cpp
 * @brief Standalone Matrix App implementation (M1..M9 + 2x5 linear algebra & state-space tools).
 */

#include "MatrixState.hpp"

#include <new>
#include <stdio.h>
#include <string.h>

#include "CalcEE.h"
#include "CalcSysPlot.h"
#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::matrix {

namespace {

void copy_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = 0U;
    while (n + 1U < cap && src[n] != '\0') {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = '\0';
}

bool append_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || !src || cap == 0U) return false;
    const size_t cur = strlen(dst);
    const size_t add = strlen(src);
    if (cur + add >= cap) return false;
    memcpy(dst + cur, src, add + 1U);
    return true;
}

}  // namespace

MatrixState::~MatrixState() noexcept {
    shutdown_resources();
}

void MatrixState::shutdown_resources() noexcept {
    if (engine) {
        engine->abortCurrent();
        engine->stop();
        delete engine;
        engine = nullptr;
    }
    cas_job = CasJob::None;
}

void MatrixState::init(bool zh) noexcept {
    chinese = zh;
    view = MatrixView::Slots;
    exit_state = MatrixExit::Running;
    toast[0] = '\0';
    toast_until_ms = 0U;
    dirty = true;

    slot_grid.configure(3U, 3U, 9U);
    slot_grid.reset();
    tool_grid.configure(5U, 2U, static_cast<uint8_t>(MatrixTool::Count));
    tool_grid.reset();

    active_slot = 0U;
    mul_slot = 1U;
    rows = 2U;
    cols = 2U;
    cur_r = 0U;
    cur_c = 0U;
    modified = false;
    load_identity();

    flint::services::handoff::Handoff h{};
    if (flint::services::handoff::take(flint::services::handoff::AppId::Matrix, h) &&
        h.kind == flint::services::handoff::PayloadKind::OpenMatrixSlot && h.slot < 9U) {
        slot_grid.set_sel(h.slot);
        open_slot(h.slot, 0U);
    }
}

void MatrixState::set_toast(const char *msg, uint32_t now_ms) noexcept {
    copy_str(toast, sizeof(toast), msg);
    toast_until_ms = (msg && msg[0] != '\0') ? (now_ms + 1400U) : 0U;
    dirty = true;
}

void MatrixState::load_identity() noexcept {
    for (int r = 0; r < kMatMaxDim; ++r) {
        for (int c = 0; c < kMatMaxDim; ++c) {
            copy_str(cells[r][c], kMatCellCap, (r == c) ? "1" : "0");
        }
    }
    modified = true;
    dirty = true;
}

void MatrixState::open_slot(uint8_t slot, uint32_t now_ms) noexcept {
    if (slot >= 9U) return;
    active_slot = slot;
    cur_r = 0U;
    cur_c = 0U;
    modified = false;
    view = MatrixView::Editor;
    dirty = true;

    // If engine is running and slot has stored numeric grid, load it asynchronously.
    if (engine && engine->isRunning() && !is_cas_busy()) {
        tmp_grid = {};
        tmp_grid.cmd = GRID_READ;
        tmp_grid.matrix = true;
        tmp_grid.slot = slot;
        if (engine->beginGrid(tmp_grid, false)) {
            cas_job = CasJob::LoadSlot;
        }
    } else if (slot_sizes[slot] == 0U) {
        rows = 2U;
        cols = 2U;
        load_identity();
        modified = false;
    }
    (void)now_ms;
}

void MatrixState::resize(int dr, int dc) noexcept {
    int nr = static_cast<int>(rows) + dr;
    int nc = static_cast<int>(cols) + dc;
    if (nr < 1) nr = 1;
    if (nr > kMatMaxDim) nr = kMatMaxDim;
    if (nc < 1) nc = 1;
    if (nc > kMatMaxDim) nc = kMatMaxDim;
    for (int r = rows; r < nr; ++r) {
        for (int c = 0; c < nc; ++c) {
            if (cells[r][c][0] == '\0') copy_str(cells[r][c], kMatCellCap, "0");
        }
    }
    for (int r = 0; r < nr; ++r) {
        for (int c = cols; c < nc; ++c) {
            if (cells[r][c][0] == '\0') copy_str(cells[r][c], kMatCellCap, "0");
        }
    }
    rows = static_cast<uint8_t>(nr);
    cols = static_cast<uint8_t>(nc);
    if (cur_r >= rows) cur_r = static_cast<uint8_t>(rows - 1U);
    if (cur_c >= cols) cur_c = static_cast<uint8_t>(cols - 1U);
    modified = true;
    dirty = true;
}

bool MatrixState::insert_text(const char *s) noexcept {
    if (!s || s[0] == '\0' || cur_r >= rows || cur_c >= cols) return false;
    char *cell = cells[cur_r][cur_c];
    const size_t len = strlen(cell);
    const size_t add = strlen(s);
    if (len + add >= kMatCellCap) return false;
    memcpy(cell + len, s, add + 1U);
    modified = true;
    dirty = true;
    return true;
}

bool MatrixState::backspace() noexcept {
    if (cur_r >= rows || cur_c >= cols) return false;
    char *cell = cells[cur_r][cur_c];
    const size_t len = strlen(cell);
    if (len == 0U) return false;
    cell[len - 1U] = '\0';
    modified = true;
    dirty = true;
    return true;
}

void MatrixState::clear_cell() noexcept {
    if (cur_r < rows && cur_c < cols) {
        cells[cur_r][cur_c][0] = '\0';
        modified = true;
        dirty = true;
    }
}

bool MatrixState::build_literal(char *out, size_t cap) const noexcept {
    if (!out || cap < 8U) return false;
    out[0] = '\0';
    if (!append_str(out, cap, "[")) return false;
    for (uint8_t r = 0U; r < rows; ++r) {
        if (r > 0U && !append_str(out, cap, ",")) return false;
        if (!append_str(out, cap, "[")) return false;
        for (uint8_t c = 0U; c < cols; ++c) {
            if (c > 0U && !append_str(out, cap, ",")) return false;
            const char *raw = cells[r][c][0] ? cells[r][c] : "0";
            char pre[40]{};
            if (!calcEePreprocessInput(raw, pre, sizeof(pre))) {
                copy_str(pre, sizeof(pre), raw);
            }
            if (!append_str(out, cap, pre)) return false;
        }
        if (!append_str(out, cap, "]")) return false;
    }
    return append_str(out, cap, "]");
}

bool MatrixState::save_slot(uint32_t now_ms) noexcept {
    if (!ensure_engine(now_ms)) return false;
    char lit[CALC_EXPR_MAX - 16]{};
    if (!build_literal(lit, sizeof(lit))) {
        set_toast(chinese ? "矩阵表达式过长" : "Matrix too long", now_ms);
        return false;
    }
    char assign[CALC_EXPR_MAX]{};
    snprintf(assign, sizeof(assign), "M%u:=%s", static_cast<unsigned>(active_slot + 1U), lit);
    if (!engine->beginEval(assign, false, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::SaveSlot;
    slot_sizes[active_slot] = static_cast<uint8_t>(rows * 8U + cols);
    dirty = true;
    return true;
}

bool MatrixState::run_tool(MatrixTool tool, uint32_t now_ms) noexcept {
    const bool need_square = (tool == MatrixTool::Det || tool == MatrixTool::Inv ||
                              tool == MatrixTool::EigVal || tool == MatrixTool::EigVec ||
                              tool == MatrixTool::Resolvent || tool == MatrixTool::CharPoly);
    if (need_square && rows != cols) {
        set_toast(chinese ? "需要方阵 (行=列)" : "Needs square matrix", now_ms);
        return false;
    }
    if (!ensure_engine(now_ms)) return false;

    char lit[CALC_EXPR_MAX - 40]{};
    if (!build_literal(lit, sizeof(lit))) {
        set_toast(chinese ? "矩阵表达式过长" : "Matrix too long", now_ms);
        return false;
    }
    const unsigned m_id = static_cast<unsigned>(active_slot + 1U);
    const unsigned mb_id = static_cast<unsigned>(mul_slot + 1U);
    res_expr[0] = '\0';

    switch (tool) {
    case MatrixTool::Det:
        snprintf(res_expr, sizeof(res_expr), "det(%s)", lit);
        break;
    case MatrixTool::Inv:
        snprintf(res_expr, sizeof(res_expr), "normal(inv(%s))", lit);
        break;
    case MatrixTool::Rref:
        snprintf(res_expr, sizeof(res_expr), "rref(%s)", lit);
        break;
    case MatrixTool::Mul:
        snprintf(res_expr, sizeof(res_expr), "(%s)*M%u", lit, mb_id);
        break;
    case MatrixTool::EigVal:
        snprintf(res_expr, sizeof(res_expr), "eigenvals(%s)", lit);
        break;
    case MatrixTool::EigVec:
        snprintf(res_expr, sizeof(res_expr), "eigenvects(%s)", lit);
        break;
    case MatrixTool::Resolvent:
        // State-space resolvent (s*I - A)^(-1)
        snprintf(res_expr, sizeof(res_expr), "normal(inv(s*idn(%u)-(%s)))",
                 static_cast<unsigned>(rows), lit);
        break;
    case MatrixTool::RankTrace:
        snprintf(res_expr, sizeof(res_expr), "[rank(%s),trace(%s)]", lit, lit);
        break;
    case MatrixTool::Hermitian:
        snprintf(res_expr, sizeof(res_expr), "tran(conj(%s))", lit);
        break;
    case MatrixTool::CharPoly:
        snprintf(res_expr, sizeof(res_expr), "pcar(%s,s)", lit);
        break;
    default:
        snprintf(res_expr, sizeof(res_expr), "M%u", m_id);
        break;
    }

    last_tool = tool;
    res_ok = false;
    copy_str(res_out, sizeof(res_out), chinese ? "正在计算..." : "Computing...");
    if (!engine->beginEval(res_expr, false, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::RunTool;
    view = MatrixView::Result;
    dirty = true;
    return true;
}

bool MatrixState::save_result_to_slot(uint8_t target_slot, uint32_t now_ms) noexcept {
    if (!res_ok || res_out[0] == '\0' || target_slot >= 9U) return false;
    if (!ensure_engine(now_ms)) return false;
    char assign[CALC_EXPR_MAX]{};
    snprintf(assign, sizeof(assign), "M%u:=%s", static_cast<unsigned>(target_slot + 1U), res_out);
    if (!engine->beginEval(assign, false, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::SaveResult;
    slot_sizes[target_slot] = 255U;
    dirty = true;
    return true;
}

bool MatrixState::send_to_calc(bool send_result) noexcept {
    if (send_result && res_ok && res_out[0] != '\0') {
        flint::services::handoff::send_calc_expr(res_out);
        exit_state = MatrixExit::Handoff;
        return true;
    }
    char lit[CALC_EXPR_MAX]{};
    if (build_literal(lit, sizeof(lit))) {
        flint::services::handoff::send_calc_expr(lit);
        exit_state = MatrixExit::Handoff;
        return true;
    }
    return false;
}

bool MatrixState::send_result_to_bode(uint32_t now_ms) noexcept {
    if (!res_ok || res_out[0] == '\0' || !calcSysExprUsesS(res_out)) {
        set_toast(chinese ? "结果不含 s 域标量传函" : "Need scalar s-domain TF", now_ms);
        return false;
    }
    // Wrap polynomial characteristic equation as 1/(charpoly) if no '/' present
    char tf[CALC_OUT_MAX]{};
    if (!strchr(res_out, '/') && res_out[0] != '[') {
        snprintf(tf, sizeof(tf), "1/(%s)", res_out);
    } else {
        copy_str(tf, sizeof(tf), res_out);
    }
    SysTf probe{};
    if (!calcSysParseTf(tf, &probe, nullptr, 0, chinese)) {
        set_toast(chinese ? "矩阵结果无法直接绘 Bode" : "Cannot plot matrix TF", now_ms);
        return false;
    }
    flint::services::handoff::send_ee_sysplot(tf);
    exit_state = MatrixExit::Handoff;
    return true;
}

// --- Lazy CAS Engine ---

bool MatrixState::ensure_engine(uint32_t now_ms) noexcept {
    if (engine && engine->isRunning()) return true;
    if (!engine) {
        engine = new (std::nothrow) CalcEngine();
        if (!engine) {
            set_toast(chinese ? "CAS 内存不足" : "CAS out of memory", now_ms);
            return false;
        }
    }
    if (!engine->start()) {
        set_toast(chinese ? "CAS 启动失败" : "CAS start failed", now_ms);
        return false;
    }
    for (int i = 0; i < 200 && !engine->isReady(); ++i) {
        flint::pal::os::sleep_ms(10U);
    }
    if (!engine->isReady()) {
        set_toast(chinese ? "CAS 未就绪" : "CAS not ready", now_ms);
        return false;
    }
    return true;
}

void MatrixState::cancel_cas(uint32_t now_ms) noexcept {
    if (cas_job == CasJob::None) return;
    if (engine) engine->abortCurrent();
    cas_job = CasJob::None;
    set_toast(chinese ? "已取消" : "Cancelled", now_ms);
    dirty = true;
}

bool MatrixState::tick(uint32_t now_ms) noexcept {
    bool changed = false;
    if (toast_until_ms != 0U && static_cast<int32_t>(now_ms - toast_until_ms) >= 0) {
        toast[0] = '\0';
        toast_until_ms = 0U;
        changed = true;
    }
    if (cas_job == CasJob::LoadIndex || cas_job == CasJob::LoadSlot) {
        if (engine && engine->takeGrid(&tmp_grid)) {
            const CasJob done = cas_job;
            cas_job = CasJob::None;
            if (done == CasJob::LoadIndex) {
                memcpy(slot_sizes, tmp_grid.sizes, sizeof(slot_sizes));
            } else if (done == CasJob::LoadSlot && tmp_grid.error == GRID_OK &&
                       tmp_grid.rows >= 1U && tmp_grid.rows <= kMatMaxDim &&
                       tmp_grid.cols >= 1U && tmp_grid.cols <= kMatMaxDim) {
                rows = tmp_grid.rows;
                cols = tmp_grid.cols;
                for (uint8_t r = 0U; r < rows; ++r) {
                    for (uint8_t c = 0U; c < cols; ++c) {
                        copy_str(cells[r][c], kMatCellCap, tmp_grid.cell(r, c));
                    }
                }
                modified = false;
            }
            changed = true;
        }
    } else if (cas_job != CasJob::None && engine && engine->takeEvalResult(&tmp_eval)) {
        const CasJob done = cas_job;
        cas_job = CasJob::None;
        if (done == CasJob::SaveSlot) {
            if (tmp_eval.status == CALC_OK) {
                modified = false;
                set_toast(chinese ? "已保存到变量" : "Saved to slot", now_ms);
            } else {
                set_toast(chinese ? "保存失败" : "Save error", now_ms);
            }
        } else if (done == CasJob::SaveResult) {
            set_toast(tmp_eval.status == CALC_OK ? (chinese ? "结果已存" : "Result saved")
                                                 : (chinese ? "保存失败" : "Save error"),
                      now_ms);
        } else if (done == CasJob::RunTool) {
            res_ok = (tmp_eval.status == CALC_OK && tmp_eval.output[0] != '\0');
            copy_str(res_out, sizeof(res_out),
                     tmp_eval.output[0] ? tmp_eval.output : (chinese ? "计算失败" : "Matrix error"));
        }
        changed = true;
    }
    if (changed) dirty = true;
    return changed;
}

const char *MatrixState::tool_label(int idx, bool zh) noexcept {
    switch (static_cast<MatrixTool>(idx)) {
    case MatrixTool::Det:       return zh ? "行列式" : "det";
    case MatrixTool::Inv:       return zh ? "求逆" : "inv";
    case MatrixTool::Rref:      return zh ? "行最简" : "rref";
    case MatrixTool::Mul:       return "A*B";
    case MatrixTool::EigVal:    return zh ? "特征值" : "eigval";
    case MatrixTool::EigVec:    return zh ? "特征向" : "eigvec";
    case MatrixTool::Resolvent: return "(sI-A)^-1";
    case MatrixTool::RankTrace: return zh ? "秩/迹" : "rk/tr";
    case MatrixTool::Hermitian: return "M^H";
    case MatrixTool::CharPoly:  return zh ? "特征式" : "pcar(s)";
    default:                    return "";
    }
}

}  // namespace flint::matrix
