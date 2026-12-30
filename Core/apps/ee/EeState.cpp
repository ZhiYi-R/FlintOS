/**
 * @file Core/apps/ee/EeState.cpp
 * @brief Standalone EE CAS App state machine implementation.
 */

#include "EeState.hpp"

#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pal/os.hpp"
#include "services/AppHandoff.hpp"

namespace flint::ee {

namespace {

void copy_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = 0U;
    while (n + 1U < cap && src[n] != '\0') {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = '\0';
}

// Computes 2nd-order step metrics from dominant complex conjugate pole pair
// (largest real part < 0 with non-zero imaginary part).
void compute_step_metrics(const SysCplx *poles, int n_poles, StepMetrics &out) noexcept {
    out = {};
    int best = -1;
    double best_re = -1e300;
    for (int i = 0; i < n_poles; ++i) {
        if (!isfinite(poles[i].re) || !isfinite(poles[i].im)) continue;
        if (poles[i].re >= -1e-9) continue;  // unstable or pure integrator
        if (poles[i].im > 1e-6) {
            if (poles[i].re > best_re) {
                best_re = poles[i].re;
                best = i;
            }
        }
    }
    if (best < 0) return;

    const double sigma = -poles[best].re;
    const double wd = fabs(poles[best].im);
    const double wn = hypot(sigma, wd);
    if (!(wn > 1e-12)) return;
    const double zeta = sigma / wn;
    out.valid = true;
    out.wn = wn;
    out.zeta = zeta;
    out.wd = wd;
    out.underdamped = (zeta > 0.0 && zeta < 1.0);
    if (out.underdamped) {
        out.mp_pct = exp(-kPi * zeta / sqrt(1.0 - zeta * zeta)) * 100.0;
        out.tp = kPi / wd;
        out.ts2 = 4.0 / sigma;
    } else {
        out.mp_pct = 0.0;
        out.tp = 0.0;
        out.ts2 = 4.0 / sigma;
    }
}

bool parse_small_node_index(const char *s, uint8_t &out_zero_based) noexcept {
    if (!s || s[0] == '\0') return false;
    char *end = nullptr;
    long v = strtol(s, &end, 10);
    if (end == s) return false;
    while (*end == ' ') ++end;
    if (*end != '\0') return false;
    if (v < 1 || v > kBlockMaxNodes) return false;
    out_zero_based = static_cast<uint8_t>(v - 1);
    return true;
}

}  // namespace

EeState::~EeState() noexcept {
    shutdown_resources();
}

void EeState::shutdown_resources() noexcept {
    if (engine) {
        engine->abortCurrent();
        engine->stop();
        delete engine;
        engine = nullptr;
    }
    cas_job = CasJob::None;
    delete sys;
    sys = nullptr;
    delete b_res;
    b_res = nullptr;
}

void EeState::init(double viewport_aspect, bool zh) noexcept {
    plot_aspect = (viewport_aspect > 0.1 && viewport_aspect < 2.0) ? viewport_aspect : 0.42;
    chinese = zh;
    exit_state = EeExit::Running;
    tab_picker_open = false;
    tab_picker_sel = 0U;
    dirty = true;
    toast[0] = '\0';
    toast_until_ms = 0U;

    // Formulas initial state: 2x4 category grid (All + 7 EE domains)
    f_view = FormulaView::CatGrid;
    f_cat_grid.configure(4U, 2U, EE_CAT_COUNT);
    f_cat_grid.reset();
    f_cat = EE_CAT_ALL;
    f_query[0] = '\0';
    f_query_len = 0U;
    formula_refresh_filter();

    // Systems presets grid
    s_preset_grid.configure(4U, 2U, static_cast<uint8_t>(calcSysPresetCount()));
    s_preset_grid.reset();

    // Block diagram default: Template 0 (Classic negative feedback)
    b_tmpl_grid.configure(4U, 2U, static_cast<uint8_t>(block_template_count()));
    b_tmpl_grid.reset();
    block_load_tmpl(0);

    // Circuit default: Phasor parallel impedance calculator
    circuit_select_tool(CircuitTool::Phasor);

    // Check cross-app handoff mailbox
    flint::services::handoff::Handoff h{};
    if (flint::services::handoff::take(flint::services::handoff::AppId::Ee, h)) {
        if (h.kind == flint::services::handoff::PayloadKind::OpenEeSysPlot) {
            open_tab(EeTab::Systems);
            s_view = SystemsView::Plot;
            if (h.text[0] != '\0') {
                (void)sys_load_expr(h.text, 0U, true);
            }
        } else if (h.kind == flint::services::handoff::PayloadKind::OpenEeBlock) {
            open_tab(EeTab::Block);
            b_view = BlockView::Diagram;
        }
    }
}

void EeState::set_toast(const char *msg, uint32_t now_ms) noexcept {
    copy_str(toast, sizeof(toast), msg);
    toast_until_ms = (msg && msg[0] != '\0') ? (now_ms + 1400U) : 0U;
    dirty = true;
}

void EeState::open_tab(EeTab next_tab) noexcept {
    if (cas_job != CasJob::None && engine) {
        engine->abortCurrent();
        cas_job = CasJob::None;
    }
    tab_picker_open = false;
    tab = next_tab;
    tab_picker_sel = static_cast<uint8_t>(next_tab);
    if (tab == EeTab::Systems) {
        if (ensure_sys() && !sys->tf.valid) {
            const SysTfPreset *p = calcSysPresetGet(0);
            if (p) (void)sys_load_expr(p->expr, 0U, true);
        }
    }
    dirty = true;
}

void EeState::toggle_tab_picker() noexcept {
    tab_picker_open = !tab_picker_open;
    tab_picker_sel = static_cast<uint8_t>(tab);
    dirty = true;
}

// --- Formulas ---

void EeState::formula_select_cat(uint8_t cat_id) noexcept {
    f_cat = (cat_id < EE_CAT_COUNT) ? cat_id : EE_CAT_ALL;
    f_query[0] = '\0';
    f_query_len = 0U;
    formula_refresh_filter();
    f_view = FormulaView::List;
    dirty = true;
}

void EeState::formula_refresh_filter() noexcept {
    f_match_count = calcEeFilter(f_cat, f_query, f_matches, static_cast<int>(sizeof(f_matches) / sizeof(f_matches[0])));
    f_list_sel = 0;
    f_list_scroll = 0;
    dirty = true;
}

void EeState::formula_open_entry(int entry_idx) noexcept {
    const EeFormulaEntry *e = calcEeGet(entry_idx);
    if (!e) return;
    f_active_idx = entry_idx;
    f_form.reset(e->param_count);
    for (uint8_t i = 0U; i < e->param_count; ++i) {
        f_form.set_field(i, e->params[i].def_val ? e->params[i].def_val : "");
    }
    f_form.set_focus(0U);
    f_solve_target = -1;
    f_solve_ok = false;
    f_result_banner[0] = '\0';
    f_result_raw[0] = '\0';
    f_last_expr[0] = '\0';
    if (e->kind == EE_KIND_CONST) {
        copy_str(f_result_banner, sizeof(f_result_banner), e->expr);
        copy_str(f_result_raw, sizeof(f_result_raw), e->expr);
        f_solve_ok = true;
    }
    f_view = FormulaView::Solve;
    dirty = true;
}

bool EeState::formula_begin_solve(uint32_t now_ms) noexcept {
    const EeFormulaEntry *e = calcEeGet(f_active_idx);
    if (!e) return false;
    if (e->kind == EE_KIND_CONST) {
        copy_str(f_result_banner, sizeof(f_result_banner), e->expr);
        copy_str(f_result_raw, sizeof(f_result_raw), e->expr);
        f_solve_ok = true;
        dirty = true;
        return true;
    }

    const char *ptrs[EE_MAX_PARAMS]{};
    for (uint8_t i = 0U; i < e->param_count; ++i) ptrs[i] = f_form.field(i);

    char expr[CALC_EXPR_MAX]{};
    char err[64]{};
    int target_idx = -1;
    if (!calcEeBuildSolveExpr(e, ptrs, static_cast<int>(f_form.focus),
                              expr, sizeof(expr), &target_idx, err, sizeof(err), chinese)) {
        set_toast(err[0] ? err : (chinese ? "参数无效" : "Invalid input"), now_ms);
        return false;
    }

    if (!ensure_engine(now_ms)) return false;
    copy_str(f_last_expr, sizeof(f_last_expr), expr);
    f_solve_target = static_cast<int8_t>(target_idx);
    f_solve_ok = false;
    copy_str(f_result_banner, sizeof(f_result_banner), calcEeUiStr(EE_STR_SOLVING, chinese));
    const bool approx = (e->kind == EE_KIND_EQ);
    if (!engine->beginEval(expr, approx, false)) {
        set_toast(chinese ? "CAS 忙" : "CAS busy", now_ms);
        return false;
    }
    cas_job = CasJob::FormulaSolve;
    dirty = true;
    return true;
}

bool EeState::formula_send_to_calc() noexcept {
    const EeFormulaEntry *e = calcEeGet(f_active_idx);
    const char *payload = nullptr;
    if (f_solve_ok && f_result_raw[0] != '\0') {
        payload = f_result_raw;
    } else if (f_last_expr[0] != '\0') {
        payload = f_last_expr;
    } else if (e && e->expr && e->expr[0] != '\0') {
        payload = e->expr;
    }
    if (!payload || payload[0] == '\0') return false;
    flint::services::handoff::send_calc_expr(payload);
    exit_state = EeExit::Handoff;
    return true;
}

bool EeState::formula_open_plot(uint32_t now_ms) noexcept {
    const EeFormulaEntry *e = calcEeGet(f_active_idx);
    if (!e || !e->plot_f1) {
        set_toast(chinese ? "该公式无绘图模板" : "No plot template", now_ms);
        return false;
    }
    const char *ptrs[EE_MAX_PARAMS]{};
    for (uint8_t i = 0U; i < e->param_count; ++i) ptrs[i] = f_form.field(i);
    char f1[CALC_EXPR_MAX]{};
    char f2[CALC_EXPR_MAX]{};
    char err[64]{};
    double xmin = 0.0, xmax = 10.0;
    if (!calcEeBuildPlotExprs(e, ptrs, f1, sizeof(f1), f2, sizeof(f2),
                              &xmin, &xmax, err, sizeof(err), chinese)) {
        set_toast(err[0] ? err : (chinese ? "参数不完整" : "Fill parameters"), now_ms);
        return false;
    }
    if (calcSysExprUsesS(f1)) {
        open_tab(EeTab::Systems);
        return sys_load_expr(f1, now_ms, true);
    }
    flint::services::handoff::send_calc_expr(f1);
    exit_state = EeExit::Handoff;
    return true;
}

// --- Systems ---

bool EeState::ensure_sys() noexcept {
    if (sys) return true;
    sys = new (std::nothrow) EeSysSession();
    return sys != nullptr;
}

bool EeState::sys_load_expr(const char *expr, uint32_t now_ms, bool reset_view) noexcept {
    if (!ensure_sys()) {
        set_toast(chinese ? "内存不足" : "Out of memory", now_ms);
        return false;
    }
    SysTf parsed{};
    char err[64]{};
    if (!calcSysParseTf(expr, &parsed, err, sizeof(err), chinese)) {
        set_toast(err[0] ? err : (chinese ? "传函语法错误" : "Invalid G(s)"), now_ms);
        return false;
    }
    sys->tf = parsed;
    copy_str(sys->expr, sizeof(sys->expr), expr);
    if (reset_view) {
        sys->bode_lmin = 0.0;
        sys->bode_lmax = 0.0;
        sys->plane_custom = false;
        sys->trace_idx = 0;
        sys->rl_branch = 0;
        sys->info_scroll = 0;
    }

    // Extract poles, zeros, and dominant 2nd-order step metrics
    sys->n_poles = calcSysPolyRoots(sys->tf.den, sys->poles);
    sys->n_zeros = (sys->tf.num.deg > 0) ? calcSysPolyRoots(sys->tf.num, sys->zeros) : 0;
    compute_step_metrics(sys->poles, sys->n_poles, sys->step);

    // Pre-compute Bode margins directly inside heap-allocated sys->bode (zero stack spike)
    calcSysComputeBode(sys->tf, 0.0, 0.0, &sys->bode);
    sys->has_pm = sys->bode.has_pm;
    sys->w_gc   = sys->bode.w_gc;
    sys->pm_deg = sys->bode.pm_deg;
    sys->has_gm = sys->bode.has_gm;
    sys->w_pc   = sys->bode.w_pc;
    sys->gm_db  = sys->bode.gm_db;

    sys_recompute();
    s_view = SystemsView::Plot;
    dirty = true;
    return true;
}

void EeState::sys_set_kind(SysPlotKind kind) noexcept {
    if (!ensure_sys()) return;
    sys->kind = kind;
    sys->plane_custom = false;
    sys->trace_idx = (kind == SYSPLOT_BODE) ? (SYS_BODE_N / 2)
                   : (kind == SYSPLOT_RLOCUS) ? (SYS_RL_STEPS / 3)
                   : (SYS_NYQ_N / 2);
    sys->rl_branch = 0;
    sys_recompute();
    dirty = true;
}

void EeState::sys_recompute() noexcept {
    if (!sys || !sys->tf.valid) return;
    if (sys->kind == SYSPLOT_BODE) {
        calcSysComputeBode(sys->tf, sys->bode_lmin, sys->bode_lmax, &sys->bode);
        sys->bode_lmin = sys->bode.log_w_min;
        sys->bode_lmax = sys->bode.log_w_max;
        if (sys->trace_idx < 0 || sys->trace_idx >= SYS_BODE_N) sys->trace_idx = SYS_BODE_N / 2;
    } else if (sys->kind == SYSPLOT_RLOCUS) {
        calcSysComputeRlocus(sys->tf, plot_aspect, &sys->rlocus);
        if (!sys->plane_custom) {
            sys->plane_xmin = sys->rlocus.x_min;
            sys->plane_xmax = sys->rlocus.x_max;
            sys->plane_ymin = sys->rlocus.y_min;
            sys->plane_ymax = sys->rlocus.y_max;
        }
        if (sys->rl_branch >= sys->rlocus.n_branches) sys->rl_branch = 0;
        if (sys->trace_idx < 0 || sys->trace_idx >= SYS_RL_STEPS) sys->trace_idx = SYS_RL_STEPS / 3;
    } else {
        calcSysComputeNyquist(sys->tf, plot_aspect, &sys->nyq);
        if (!sys->plane_custom) {
            sys->plane_xmin = sys->nyq.x_min;
            sys->plane_xmax = sys->nyq.x_max;
            sys->plane_ymin = sys->nyq.y_min;
            sys->plane_ymax = sys->nyq.y_max;
        }
        if (sys->trace_idx < 0 || sys->trace_idx >= SYS_NYQ_N) sys->trace_idx = SYS_NYQ_N / 2;
    }
    dirty = true;
}

void EeState::sys_zoom(bool zoom_in) noexcept {
    if (!sys || !sys->tf.valid) return;
    if (sys->kind == SYSPLOT_BODE) {
        const double mid = 0.5 * (sys->bode_lmin + sys->bode_lmax);
        double half = 0.5 * (sys->bode_lmax - sys->bode_lmin);
        half *= zoom_in ? 0.65 : 1.5;
        if (half < 0.5) half = 0.5;
        if (half > 5.0) half = 5.0;
        sys->bode_lmin = mid - half;
        sys->bode_lmax = mid + half;
        sys_recompute();
    } else {
        const double mx = 0.5 * (sys->plane_xmin + sys->plane_xmax);
        const double my = 0.5 * (sys->plane_ymin + sys->plane_ymax);
        const double scale = zoom_in ? 0.65 : 1.5;
        double hx = 0.5 * (sys->plane_xmax - sys->plane_xmin) * scale;
        double hy = 0.5 * (sys->plane_ymax - sys->plane_ymin) * scale;
        if (hx < 0.05) { hx = 0.05; hy = hx * plot_aspect; }
        if (hx > 1e5)  { hx = 1e5;  hy = hx * plot_aspect; }
        sys->plane_xmin = mx - hx;
        sys->plane_xmax = mx + hx;
        sys->plane_ymin = my - hy;
        sys->plane_ymax = my + hy;
        sys->plane_custom = true;
        dirty = true;
    }
}

void EeState::sys_trace_move(int delta) noexcept {
    if (!sys || !sys->tf.valid) return;
    const int n = (sys->kind == SYSPLOT_BODE) ? SYS_BODE_N
                : (sys->kind == SYSPLOT_RLOCUS) ? SYS_RL_STEPS
                : SYS_NYQ_N;
    sys->trace_idx += delta;
    if (sys->trace_idx < 0) sys->trace_idx = 0;
    if (sys->trace_idx >= n) sys->trace_idx = n - 1;
    dirty = true;
}

void EeState::sys_send_to_calc() noexcept {
    if (!sys || sys->expr[0] == '\0') return;
    flint::services::handoff::send_calc_expr(sys->expr);
    exit_state = EeExit::Handoff;
}

// --- Block Diagram Auto-Reducer ---

void EeState::block_load_tmpl(int idx) noexcept {
    if (!block_load_template(idx, b_graph)) return;
    b_sel_branch = (b_graph.branch_count > 1U) ? 1 : 0;
    b_view = BlockView::Diagram;
    dirty = true;
}

void EeState::block_append_series() noexcept {
    if (b_graph.node_count >= kBlockMaxNodes || b_graph.branch_count >= kBlockMaxBranches) {
        return;
    }
    const uint8_t u = static_cast<uint8_t>(b_graph.node_count - 1U);
    const uint8_t v = b_graph.node_count;
    char gname[16];
    snprintf(gname, sizeof(gname), "G%u", static_cast<unsigned>(v));
    b_graph.node_count = static_cast<uint8_t>(b_graph.node_count + 1U);
    if (b_graph.out_node == u) b_graph.out_node = v;
    if (b_graph.add_branch(u, v, +1, gname)) {
        b_sel_branch = static_cast<int>(b_graph.branch_count) - 1;
    }
    dirty = true;
}

void EeState::block_begin_add_feedback() noexcept {
    b_edit_idx = -1;
    b_branch_form.reset(4U);
    char buf[16];
    const uint8_t from_1 = (b_graph.node_count >= 2U) ? b_graph.node_count : 2U;
    const uint8_t to_1 = (b_graph.node_count >= 3U) ? 2U : 1U;
    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(from_1));
    b_branch_form.set_field(0U, buf);
    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(to_1));
    b_branch_form.set_field(1U, buf);
    b_branch_form.set_field(2U, "-");
    b_branch_form.set_field(3U, "H");
    b_branch_form.set_focus(3U);
    b_view = BlockView::EditBranch;
    dirty = true;
}

void EeState::block_begin_edit_branch(int idx) noexcept {
    if (idx < 0 || idx >= static_cast<int>(b_graph.branch_count)) {
        block_begin_add_feedback();
        return;
    }
    const BlockBranch &b = b_graph.branches[idx];
    b_edit_idx = idx;
    b_branch_form.reset(4U);
    char buf[16];
    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(b.from + 1U));
    b_branch_form.set_field(0U, buf);
    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(b.to + 1U));
    b_branch_form.set_field(1U, buf);
    b_branch_form.set_field(2U, b.sign < 0 ? "-" : "+");
    b_branch_form.set_field(3U, b.gain);
    b_branch_form.set_focus(3U);
    b_view = BlockView::EditBranch;
    dirty = true;
}

bool EeState::block_commit_branch(uint32_t now_ms) noexcept {
    uint8_t u = 0U, v = 0U;
    if (!parse_small_node_index(b_branch_form.field(0U), u) ||
        !parse_small_node_index(b_branch_form.field(1U), v)) {
        set_toast(chinese ? "节点范围 1..12" : "Node must be 1..12", now_ms);
        return false;
    }
    const char *sgn_s = b_branch_form.field(2U);
    const int8_t sgn = (sgn_s[0] == '-') ? -1 : +1;
    const char *gain = b_branch_form.field(3U);
    if (gain[0] == '\0') gain = "1";

    const uint8_t need_n = static_cast<uint8_t>(((u > v) ? u : v) + 1U);
    if (need_n > b_graph.node_count) b_graph.node_count = need_n;

    if (b_edit_idx >= 0 && b_edit_idx < static_cast<int>(b_graph.branch_count)) {
        BlockBranch &b = b_graph.branches[b_edit_idx];
        b.from = u;
        b.to = v;
        b.sign = sgn;
        copy_str(b.gain, sizeof(b.gain), gain);
        b_sel_branch = b_edit_idx;
    } else {
        if (!b_graph.add_branch(u, v, sgn, gain)) {
            set_toast(chinese ? "支路已满(最多24条)" : "Max 24 branches", now_ms);
            return false;
        }
        b_sel_branch = static_cast<int>(b_graph.branch_count) - 1;
    }
    b_view = BlockView::Diagram;
    dirty = true;
    return true;
}

bool EeState::block_delete_branch(int idx) noexcept {
    if (!b_graph.remove_branch(idx)) return false;
    if (b_sel_branch >= static_cast<int>(b_graph.branch_count)) {
        b_sel_branch = (b_graph.branch_count > 0U) ? static_cast<int>(b_graph.branch_count) - 1 : 0;
    }
    b_view = BlockView::Diagram;
    dirty = true;
    return true;
}

bool EeState::block_run_solve(uint32_t now_ms) noexcept {
    if (!b_res) {
        b_res = new (std::nothrow) BlockSolveResult();
        if (!b_res) {
            set_toast(chinese ? "内存不足" : "Out of memory", now_ms);
            return false;
        }
    }
    block_solve(b_graph, *b_res);
    b_show_steps = false;
    b_show_pretty = false;
    b_steps_scroll = 0;
    b_giac_out[0] = '\0';
    b_giac_ok = false;

    if (b_res->status == BlockSolveStatus::InvalidGraph) {
        set_toast(chinese ? "框图无效" : "Invalid graph", now_ms);
        return false;
    }
    if (b_res->status == BlockSolveStatus::ExprOverflow) {
        set_toast(chinese ? "表达式过长" : "Expression too long", now_ms);
        return false;
    }

    b_view = BlockView::Result;
    dirty = true;

    if (b_res->status == BlockSolveStatus::NoPath) {
        copy_str(b_giac_out, sizeof(b_giac_out), "0");
        b_giac_ok = true;
        return true;
    }

    // Launch async Giac rational simplification (`normal(...)` or `linsolve(...)`).
    // If query fits CalcEngine's CALC_EXPR_MAX buffer, simplify via CAS; else keep raw Mason!
    if (strlen(b_res->giac_query) < CALC_EXPR_MAX && ensure_engine(now_ms)) {
        if (engine->beginEval(b_res->giac_query, false, false)) {
            cas_job = CasJob::BlockSimplify;
        }
    }
    return true;
}

const char *EeState::block_best_tf() const noexcept {
    if (b_giac_ok && b_giac_out[0] != '\0') return b_giac_out;
    if (b_res && b_res->mason_expr[0] != '\0') return b_res->mason_expr;
    return "";
}

bool EeState::block_send_to_calc() noexcept {
    const char *tf = block_best_tf();
    if (!tf || tf[0] == '\0') return false;
    flint::services::handoff::send_calc_expr(tf);
    exit_state = EeExit::Handoff;
    return true;
}

bool EeState::block_send_to_bode(uint32_t now_ms) noexcept {
    const char *tf = block_best_tf();
    if (!tf || tf[0] == '\0' || !calcSysExprUsesS(tf)) {
        set_toast(chinese ? "需含数值 s 域传函" : "Needs numeric s-domain TF", now_ms);
        return false;
    }
    SysTf probe{};
    char err[48]{};
    if (!calcSysParseTf(tf, &probe, err, sizeof(err), chinese)) {
        set_toast(chinese ? "含符号参数，无法直接绘Bode" : "Symbolic TF: send to Calc", now_ms);
        return false;
    }
    open_tab(EeTab::Systems);
    return sys_load_expr(tf, now_ms, true);
}

// --- Circuit Tools (Zero-CAS) ---

void EeState::circuit_select_tool(CircuitTool tool) noexcept {
    c_tool = tool;
    if (tool == CircuitTool::Phasor) {
        c_form.reset(2U);
        c_form.set_field(0U, "50+50j");
        c_form.set_field(1U, "100-50j");
    } else if (tool == CircuitTool::Rlc) {
        c_form.reset(3U);
        c_form.set_field(0U, "100");
        c_form.set_field(1U, "10m");
        c_form.set_field(2U, "1u");
    } else if (tool == CircuitTool::TransLine) {
        c_form.reset(3U);
        c_form.set_field(0U, "50");
        c_form.set_field(1U, "100+50j");
        c_form.set_field(2U, "0.25");
    } else {
        c_form.reset(3U);
        c_form.set_field(0U, "12");
        c_form.set_field(1U, "10k");
        c_form.set_field(2U, "4.7k");
    }
    c_form.set_focus(0U);
    circuit_recompute();
    dirty = true;
}

void EeState::circuit_cycle_mode() noexcept {
    if (c_tool == CircuitTool::Phasor) {
        c_phasor_op = static_cast<PhasorOp>((static_cast<uint8_t>(c_phasor_op) + 1U) %
                                            static_cast<uint8_t>(PhasorOp::Count));
    } else if (c_tool == CircuitTool::Rlc) {
        c_rlc_parallel = !c_rlc_parallel;
    }
    circuit_recompute();
    dirty = true;
}

void EeState::circuit_recompute() noexcept {
    c_calc_export[0] = '\0';
    if (c_tool == CircuitTool::Phasor) {
        c_phasor_ok = false;
        c_y1_ok = false;
        if (!parse_phasor(c_form.field(0U), c_z1)) return;
        c_y1_ok = cplx_div({1.0, 0.0}, c_z1, c_y1);
        if (!parse_phasor(c_form.field(1U), c_z2)) return;
        switch (c_phasor_op) {
        case PhasorOp::Add:      c_zres = cplx_add(c_z1, c_z2); c_phasor_ok = true; break;
        case PhasorOp::Sub:      c_zres = cplx_sub(c_z1, c_z2); c_phasor_ok = true; break;
        case PhasorOp::Mul:      c_zres = cplx_mul(c_z1, c_z2); c_phasor_ok = true; break;
        case PhasorOp::Div:      c_phasor_ok = cplx_div(c_z1, c_z2, c_zres); break;
        case PhasorOp::Parallel: c_phasor_ok = cplx_parallel(c_z1, c_z2, c_zres); break;
        default: break;
        }
        if (c_phasor_ok) {
            snprintf(c_calc_export, sizeof(c_calc_export), "%.6g%c%.6g*i",
                     c_zres.re, (c_zres.im < 0.0) ? '-' : '+', fabs(c_zres.im));
        }
    } else if (c_tool == CircuitTool::Rlc) {
        double r = 0.0, l = 0.0, c = 0.0;
        if (parse_eng_double(c_form.field(0U), r) &&
            parse_eng_double(c_form.field(1U), l) &&
            parse_eng_double(c_form.field(2U), c)) {
            c_rlc = compute_rlc(r, l, c, c_rlc_parallel);
            if (c_rlc.valid) {
                snprintf(c_calc_export, sizeof(c_calc_export), "%.6g", c_rlc.f0);
            }
        } else {
            c_rlc = {};
        }
    } else if (c_tool == CircuitTool::TransLine) {
        double z0 = 0.0, ll = 0.0;
        Cplx zl{};
        if (parse_eng_double(c_form.field(0U), z0) &&
            parse_phasor(c_form.field(1U), zl) &&
            parse_eng_double(c_form.field(2U), ll)) {
            c_tl = compute_trans_line(z0, zl, ll);
            if (c_tl.valid && !c_tl.zin_open) {
                snprintf(c_calc_export, sizeof(c_calc_export), "%.6g%c%.6g*i",
                         c_tl.zin.re, (c_tl.zin.im < 0.0) ? '-' : '+', fabs(c_tl.zin.im));
            }
        } else {
            c_tl = {};
        }
    } else {
        c_div = {};
        double vin = 0.0, r1 = 0.0, r2 = 0.0;
        if (parse_eng_double(c_form.field(0U), vin) &&
            parse_eng_double(c_form.field(1U), r1) &&
            parse_eng_double(c_form.field(2U), r2) &&
            r1 > 0.0 && r2 > 0.0 && (r1 + r2) > 0.0) {
            c_div.valid = true;
            c_div.vout = vin * r2 / (r1 + r2);
            c_div.rth = (r1 * r2) / (r1 + r2);
            c_div.current = vin / (r1 + r2);
            c_div.p_r1 = c_div.current * c_div.current * r1;
            c_div.p_r2 = c_div.current * c_div.current * r2;
            double dummy_err = 0.0;
            (void)calcEeNearestE24(r1, &c_div.e24_r1, &dummy_err);
            (void)calcEeNearestE24(r2, &c_div.e24_r2, &dummy_err);
            snprintf(c_calc_export, sizeof(c_calc_export), "%.6g", c_div.vout);
        }
    }
}

bool EeState::circuit_send_to_calc() noexcept {
    if (c_calc_export[0] == '\0') return false;
    flint::services::handoff::send_calc_expr(c_calc_export);
    exit_state = EeExit::Handoff;
    return true;
}

// --- Lazy Giac CAS Engine ---

bool EeState::ensure_engine(uint32_t now_ms) noexcept {
    if (engine && engine->isRunning()) return true;
    if (!engine) {
        engine = new (std::nothrow) CalcEngine();
        if (!engine) {
            engine_failed = true;
            set_toast(chinese ? "CAS 内存不足" : "CAS out of memory", now_ms);
            return false;
        }
    }
    if (!engine->start()) {
        engine_failed = true;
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

void EeState::cancel_cas(uint32_t now_ms) noexcept {
    if (cas_job == CasJob::None) return;
    if (engine) engine->abortCurrent();
    cas_job = CasJob::None;
    set_toast(chinese ? "已取消化简" : "Cancelled", now_ms);
    dirty = true;
}

bool EeState::tick(uint32_t now_ms) noexcept {
    bool changed = false;
    if (toast_until_ms != 0U && static_cast<int32_t>(now_ms - toast_until_ms) >= 0) {
        toast[0] = '\0';
        toast_until_ms = 0U;
        changed = true;
    }
    if (cas_job != CasJob::None && engine) {
        if (engine->takeEvalResult(&tmp_eval)) {
            const CalcEvalResult &res = tmp_eval;
            const CasJob done = cas_job;
            cas_job = CasJob::None;
            if (done == CasJob::FormulaSolve) {
                const EeFormulaEntry *e = calcEeGet(f_active_idx);
                if (res.status == CALC_OK && e) {
                    char refill[36]{};
                    calcEeFormatResult(e, f_solve_target, res.output,
                                       f_result_banner, sizeof(f_result_banner),
                                       refill, sizeof(refill), chinese);
                    copy_str(f_result_raw, sizeof(f_result_raw), refill[0] ? refill : res.output);
                    if (f_solve_target >= 0 && f_solve_target < static_cast<int8_t>(f_form.count) &&
                        refill[0] != '\0') {
                        f_form.set_field(static_cast<uint8_t>(f_solve_target), refill);
                    }
                    f_solve_ok = true;
                } else {
                    copy_str(f_result_banner, sizeof(f_result_banner),
                             res.output[0] ? res.output : (chinese ? "求解失败" : "Solve error"));
                    f_solve_ok = false;
                }
            } else if (done == CasJob::BlockSimplify) {
                if (res.status == CALC_OK && res.output[0] != '\0') {
                    // Node-equation fallback returns [val]; unwrap single-element list if present.
                    const char *s = res.output;
                    size_t n = strlen(s);
                    if (n >= 2U && s[0] == '[' && s[n - 1U] == ']') {
                        ++s;
                        n -= 2U;
                    }
                    if (n >= sizeof(b_giac_out)) n = sizeof(b_giac_out) - 1U;
                    memcpy(b_giac_out, s, n);
                    b_giac_out[n] = '\0';
                    b_giac_ok = true;
                } else if (res.status != CALC_ERR_ABORTED) {
                    set_toast(chinese ? "已保留梅森原式" : "Kept Mason form", now_ms);
                }
            }
            changed = true;
        }
    }
    if (changed) dirty = true;
    return changed;
}

const char *EeState::tab_label(EeTab t, bool zh) noexcept {
    switch (t) {
    case EeTab::Formulas: return zh ? "公式" : "Form";
    case EeTab::Systems:  return zh ? "频域" : "Sys";
    case EeTab::Block:    return zh ? "框图" : "Block";
    case EeTab::Circuit:  return zh ? "电路" : "Ckt";
    default:              return "";
    }
}

const char *EeState::phasor_op_label(PhasorOp op) noexcept {
    switch (op) {
    case PhasorOp::Add:      return "+";
    case PhasorOp::Sub:      return "-";
    case PhasorOp::Mul:      return "*";
    case PhasorOp::Div:      return "/";
    case PhasorOp::Parallel: return "||";
    default:                 return "+";
    }
}

const char *EeState::circuit_tool_label(CircuitTool t, bool zh) noexcept {
    switch (t) {
    case CircuitTool::Phasor:    return zh ? "相量/阻抗" : "Phasor/Z";
    case CircuitTool::Rlc:       return zh ? "RLC谐振" : "RLC Res";
    case CircuitTool::TransLine: return zh ? "传输线" : "T-Line";
    case CircuitTool::Divider:   return zh ? "分压/E24" : "Divider";
    default:                     return "";
    }
}

}  // namespace flint::ee
