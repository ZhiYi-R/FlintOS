/**
 * @file Core/apps/ee/EeState.hpp
 * @brief Standalone EE CAS App state machine (Formulas, Systems, Block Reducer, Circuit Tools).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "BlockLayout.hpp"
#include "BlockReduce.hpp"
#include "CalcEE.h"
#include "CalcEngine.h"
#include "CalcSysPlot.h"
#include "CircuitPhasor.hpp"
#include "ui/FormState.hpp"
#include "ui/GridMenu.hpp"

namespace flint::ee {

enum class EeTab : uint8_t {
    Formulas = 0,
    Systems  = 1,
    Block    = 2,
    Circuit  = 3,
    Count    = 4,
};

enum class EeExit : uint8_t {
    Running = 0,
    Home,
    Handoff,
    Shutdown,
};

enum class FormulaView : uint8_t {
    CatGrid = 0,
    List,
    Solve,
};

enum class SystemsView : uint8_t {
    Plot = 0,
    EditTf,
    Presets,
    Info,
};

enum class BlockView : uint8_t {
    Diagram = 0,
    EditBranch,
    Templates,
    Nodes,
    Result,
};

enum class CircuitTool : uint8_t {
    Phasor = 0,
    Rlc,
    TransLine,
    Divider,
    Count,
};

enum class PhasorOp : uint8_t {
    Add = 0,
    Sub,
    Mul,
    Div,
    Parallel,
    Count,
};

// Second-order dominant pole step response metrics for Systems Info screen.
struct StepMetrics {
    bool   valid = false;
    bool   underdamped = false;
    double wn = 0.0;      // natural frequency (rad/s)
    double zeta = 0.0;    // damping ratio
    double wd = 0.0;      // damped frequency (rad/s)
    double mp_pct = 0.0;  // % overshoot
    double tp = 0.0;      // peak time (s)
    double ts2 = 0.0;     // 2% settling time (s)
};

// Heap-allocated only when Systems tab is visited (~11 KiB).
struct EeSysSession {
    SysPlotKind kind = SYSPLOT_BODE;
    bool use_hz = false;
    bool plane_custom = false;
    int trace_idx = 0;
    int rl_branch = 0;
    int info_scroll = 0;
    double bode_lmin = 0.0;
    double bode_lmax = 0.0;
    double plane_xmin = -5.0;
    double plane_xmax = 5.0;
    double plane_ymin = -2.5;
    double plane_ymax = 2.5;
    int n_poles = 0;
    int n_zeros = 0;
    SysCplx poles[SYS_MAX_DEG]{};
    SysCplx zeros[SYS_MAX_DEG]{};
    bool has_pm = false;
    bool has_gm = false;
    double w_gc = 0.0;
    double pm_deg = 0.0;
    double w_pc = 0.0;
    double gm_db = 0.0;
    StepMetrics step{};
    char expr[CALC_EXPR_MAX]{};
    SysTf tf{};
    union {
        SysBodeData bode;
        SysRlocusData rlocus;
        SysNyquistData nyq;
    };

    EeSysSession() noexcept { memset(&bode, 0, sizeof(bode)); }
};

struct DividerResult {
    bool   valid = false;
    double vout = 0.0;
    double rth = 0.0;
    double current = 0.0;
    double p_r1 = 0.0;
    double p_r2 = 0.0;
    double e24_r1 = 0.0;
    double e24_r2 = 0.0;
};

struct EeState {
    EeTab tab = EeTab::Formulas;
    EeExit exit_state = EeExit::Running;
    bool tab_picker_open = false;
    uint8_t tab_picker_sel = 0U;
    double plot_aspect = 0.42;
    bool chinese = false;
    bool dirty = true;

    // Toast feedback (non-blocking banner)
    char toast[72]{};
    uint32_t toast_until_ms = 0U;

    // Lazy Giac worker (allocated & started only when Formulas/Block CAS simplify runs)
    CalcEngine *engine = nullptr;
    CalcEvalResult tmp_eval{};
    enum class CasJob : uint8_t { None = 0, FormulaSolve, BlockSimplify };
    CasJob cas_job = CasJob::None;
    bool engine_failed = false;

    // --- Tab 0: Formulas ---
    FormulaView f_view = FormulaView::CatGrid;
    flint::ui::GridMenuState f_cat_grid{};
    uint8_t f_cat = EE_CAT_ALL;
    char f_query[20]{};
    uint8_t f_query_len = 0U;
    uint16_t f_matches[160]{};
    int f_match_count = 0;
    int f_list_sel = 0;
    int f_list_scroll = 0;
    int f_active_idx = -1;
    int8_t f_solve_target = -1;
    flint::ui::FormState<EE_MAX_PARAMS, 36> f_form{};
    char f_result_banner[112]{};
    char f_result_raw[128]{};
    char f_last_expr[CALC_EXPR_MAX]{};
    bool f_solve_ok = false;

    // --- Tab 1: Systems ---
    SystemsView s_view = SystemsView::Plot;
    EeSysSession *sys = nullptr;  // Allocated on demand
    flint::ui::FormState<1, 96> s_tf_form{};
    flint::ui::GridMenuState s_preset_grid{};

    // --- Tab 2: Block Diagram Auto-Reducer ---
    BlockView b_view = BlockView::Diagram;
    BlockGraph b_graph{};
    BlockDiagramLayout b_layout{};
    int b_sel_branch = 0;
    int b_edit_idx = -1;          // -1 = adding new branch, >=0 = editing existing
    flint::ui::FormState<4, 48> b_branch_form{};
    flint::ui::GridMenuState b_tmpl_grid{};
    uint8_t b_nodes_focus = 0U;   // 0 = in_node (R), 1 = out_node (C)
    BlockSolveResult *b_res = nullptr;  // Allocated on demand (~13 KiB)
    bool b_show_steps = false;
    bool b_show_pretty = false;
    int b_steps_scroll = 0;
    char b_giac_out[CALC_OUT_MAX]{};
    bool b_giac_ok = false;

    // --- Tab 3: Circuit / Phasor / RLC / TransLine / Divider ---
    CircuitTool c_tool = CircuitTool::Phasor;
    PhasorOp c_phasor_op = PhasorOp::Parallel;
    bool c_rlc_parallel = false;
    flint::ui::FormState<3, 32> c_form{};
    // Cached instant results
    bool c_phasor_ok = false;
    Cplx c_z1{};
    Cplx c_z2{};
    Cplx c_zres{};
    bool c_y1_ok = false;
    Cplx c_y1{};
    RlcResult c_rlc{};
    TransLineResult c_tl{};
    DividerResult c_div{};
    char c_calc_export[96]{};

    EeState() noexcept = default;
    ~EeState() noexcept;

    EeState(const EeState &) = delete;
    EeState &operator=(const EeState &) = delete;

    void init(double viewport_aspect, bool zh) noexcept;
    void shutdown_resources() noexcept;

    void set_toast(const char *msg, uint32_t now_ms) noexcept;
    bool tick(uint32_t now_ms) noexcept;

    // Tab switching
    void open_tab(EeTab next_tab) noexcept;
    void toggle_tab_picker() noexcept;

    // Formulas actions
    void formula_select_cat(uint8_t cat_id) noexcept;
    void formula_refresh_filter() noexcept;
    void formula_open_entry(int entry_idx) noexcept;
    bool formula_begin_solve(uint32_t now_ms) noexcept;
    bool formula_send_to_calc() noexcept;
    bool formula_open_plot(uint32_t now_ms) noexcept;

    // Systems actions
    bool ensure_sys() noexcept;
    bool sys_load_expr(const char *expr, uint32_t now_ms, bool reset_view = true) noexcept;
    void sys_set_kind(SysPlotKind kind) noexcept;
    void sys_recompute() noexcept;
    void sys_zoom(bool zoom_in) noexcept;
    void sys_trace_move(int delta) noexcept;
    void sys_send_to_calc() noexcept;

    // Block Diagram actions
    void block_load_tmpl(int idx) noexcept;
    void block_append_series() noexcept;
    void block_begin_add_feedback() noexcept;
    void block_begin_edit_branch(int idx) noexcept;
    bool block_commit_branch(uint32_t now_ms) noexcept;
    bool block_delete_branch(int idx) noexcept;
    bool block_run_solve(uint32_t now_ms) noexcept;
    const char *block_best_tf() const noexcept;
    bool block_send_to_calc() noexcept;
    bool block_send_to_bode(uint32_t now_ms) noexcept;

    // Circuit tools actions
    void circuit_select_tool(CircuitTool tool) noexcept;
    void circuit_cycle_mode() noexcept;
    void circuit_recompute() noexcept;
    bool circuit_send_to_calc() noexcept;

    // Async CAS helpers
    bool ensure_engine(uint32_t now_ms) noexcept;
    void cancel_cas(uint32_t now_ms) noexcept;
    bool is_cas_busy() const noexcept { return cas_job != CasJob::None; }

    // Helpers
    static const char *tab_label(EeTab t, bool zh) noexcept;
    static const char *phasor_op_label(PhasorOp op) noexcept;
    static const char *circuit_tool_label(CircuitTool t, bool zh) noexcept;
};

}  // namespace flint::ee
