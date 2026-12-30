/**
 * @file Core/apps/matrix/MatrixState.hpp
 * @brief Standalone Matrix App state machine (M1-M9 up to 5x5 real/complex/symbolic + 2x5 tools).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "CalcEngine.h"
#include "CalcGrid.h"
#include "ui/GridMenu.hpp"

namespace flint::matrix {

enum class MatrixView : uint8_t {
    Slots  = 0,  // 3x3 slot selector M1..M9
    Editor = 1,  // Interactive 5x5 matrix grid editor
    Tools  = 2,  // 2x5 numbered matrix tool grid
    Result = 3,  // Evaluated result view (Save->M, ->Calc, Bode)
};

enum class MatrixExit : uint8_t {
    Running = 0,
    Home,
    Handoff,
    Shutdown,
};

enum class MatrixTool : uint8_t {
    Det = 0,       // 1: det(M)
    Inv,           // 2: inv(M)
    Rref,          // 3: rref(M)
    Mul,           // 4: M * M_b
    EigVal,        // 5: eigenvals(M)
    EigVec,        // 6: eigenvects(M)
    Resolvent,     // 7: normal(inv(s*idn(n)-M)) — State-Space!
    RankTrace,     // 8: [rank(M), trace(M)]
    Hermitian,     // 9: tran(conj(M))
    CharPoly,      // 0: pcar(M, s)
    Count,
};

static constexpr int kMatMaxDim = 5;
static constexpr int kMatCellCap = 26;

struct MatrixState {
    MatrixView view = MatrixView::Slots;
    MatrixExit exit_state = MatrixExit::Running;
    bool chinese = false;
    bool dirty = true;

    char toast[72]{};
    uint32_t toast_until_ms = 0U;

    // Lazy Giac worker (shares M1..M9 with Calc & disk /calc_vars.*)
    CalcEngine *engine = nullptr;
    CalcEvalResult tmp_eval{};
    CalcGrid tmp_grid{};
    enum class CasJob : uint8_t { None = 0, LoadIndex, LoadSlot, SaveSlot, RunTool, SaveResult };
    CasJob cas_job = CasJob::None;

    // Slot grid (3x3 = M1..M9)
    flint::ui::GridMenuState slot_grid{};
    uint8_t slot_sizes[9]{};  // 0 empty, 255 symbolic/other, else rows*8+cols
    uint8_t active_slot = 0U; // 0..8 -> M1..M9
    uint8_t mul_slot = 1U;    // second operand slot for A*B

    // Matrix editor state (1..5 x 1..5)
    uint8_t rows = 2U;
    uint8_t cols = 2U;
    uint8_t cur_r = 0U;
    uint8_t cur_c = 0U;
    bool modified = false;
    char cells[kMatMaxDim][kMatMaxDim][kMatCellCap]{};

    // 2x5 numbered tools grid
    flint::ui::GridMenuState tool_grid{};
    MatrixTool last_tool = MatrixTool::Det;
    char res_expr[CALC_EXPR_MAX]{};
    char res_out[CALC_OUT_MAX]{};
    bool res_ok = false;

    MatrixState() noexcept = default;
    ~MatrixState() noexcept;

    MatrixState(const MatrixState &) = delete;
    MatrixState &operator=(const MatrixState &) = delete;

    void init(bool zh) noexcept;
    void shutdown_resources() noexcept;
    void set_toast(const char *msg, uint32_t now_ms) noexcept;
    bool tick(uint32_t now_ms) noexcept;

    // Slot & editor actions
    void open_slot(uint8_t slot, uint32_t now_ms) noexcept;
    void resize(int dr, int dc) noexcept;
    bool insert_text(const char *s) noexcept;
    bool backspace() noexcept;
    void clear_cell() noexcept;
    void load_identity() noexcept;
    bool save_slot(uint32_t now_ms) noexcept;
    bool build_literal(char *out, size_t cap) const noexcept;

    // Tool actions
    bool run_tool(MatrixTool tool, uint32_t now_ms) noexcept;
    bool save_result_to_slot(uint8_t target_slot, uint32_t now_ms) noexcept;
    bool send_to_calc(bool send_result) noexcept;
    bool send_result_to_bode(uint32_t now_ms) noexcept;

    // Async CAS
    bool ensure_engine(uint32_t now_ms) noexcept;
    void cancel_cas(uint32_t now_ms) noexcept;
    bool is_cas_busy() const noexcept { return cas_job != CasJob::None; }

    static const char *tool_label(int idx, bool zh) noexcept;
};

}  // namespace flint::matrix
