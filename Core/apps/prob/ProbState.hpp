/**
 * @file Core/apps/prob/ProbState.hpp
 * @brief Standalone Probability & Statistics App state machine (100% zero-CAS).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ProbMath.hpp"
#include "ui/FormState.hpp"
#include "ui/GridMenu.hpp"

namespace flint::prob {

enum class ProbTab : uint8_t {
    Dist  = 0,  // 9 distributions + Q(x)/Q^-1(p)
    Test  = 1,  // 5 hypothesis tests & confidence intervals
    Stats = 2,  // 1-var summary stats & 2-var linear regression
    Count = 3,
};

enum class ProbExit : uint8_t {
    Running = 0,
    Home,
    Handoff,
    Shutdown,
};

enum class DistKind : uint8_t {
    Normal = 0,
    StudentT,
    ChiSq,
    FDist,
    Binomial,
    Poisson,
    Expon,
    Uniform,
    Geom,
    Count,
};

enum class HypTestKind : uint8_t {
    ZTest1 = 0,
    TTest1,
    WelchT2,
    PropZ1,
    ChiSqVar,
    Count,
};

struct DistResult {
    bool   valid = false;
    double pdf = 0.0;
    double cdf = 0.0;       // P(X <= x)
    double upper = 0.0;     // P(X > x) or Q(z)
    double inv_x = 0.0;     // F^-1(p)
    double q_inv = 0.0;     // Q^-1(p) for Normal
    double mean = 0.0;
    double stddev = 0.0;
};

struct HypTestResult {
    bool   valid = false;
    double stat = 0.0;      // z, t, or chi2
    double df = 0.0;
    double p_two = 0.0;
    double p_one = 0.0;
    double ci_lo = 0.0;
    double ci_hi = 0.0;
    bool   has_ci = false;
    bool   reject = false;
    char   stat_name[8]{};
};

struct StatsSummary {
    bool   valid = false;
    bool   has_xy = false;
    int    n = 0;
    double mean_x = 0.0;
    double s_x = 0.0;
    double pop_x = 0.0;
    double min_x = 0.0;
    double q1_x = 0.0;
    double med_x = 0.0;
    double q3_x = 0.0;
    double max_x = 0.0;
    double reg_a = 0.0;     // y = a*x + b
    double reg_b = 0.0;
    double corr_r = 0.0;
    double r2 = 0.0;
};

struct ProbState {
    ProbTab tab = ProbTab::Dist;
    ProbExit exit_state = ProbExit::Running;
    bool tab_picker_open = false;
    uint8_t tab_picker_sel = 0U;
    bool chinese = false;
    bool dirty = true;

    char toast[64]{};
    uint32_t toast_until_ms = 0U;

    // --- Tab 0: Distributions ---
    bool d_picking = true;
    flint::ui::GridMenuState d_grid{};
    DistKind d_kind = DistKind::Normal;
    bool d_inverse = false;  // false: x -> PDF/CDF/Q, true: p -> quantile
    flint::ui::FormState<3, 24> d_form{};
    DistResult d_res{};

    // --- Tab 1: Hypothesis Tests ---
    HypTestKind t_kind = HypTestKind::TTest1;
    flint::ui::FormState<6, 20> t_form{};
    HypTestResult t_res{};

    // --- Tab 2: Quick 1-Var / 2-Var Stats ---
    flint::ui::FormState<2, 96> s_form{};  // 0: X list, 1: optional Y list
    StatsSummary s_res{};
    double s_xs[32]{};
    double s_ys[32]{};

    void init(bool zh) noexcept;
    void set_toast(const char *msg, uint32_t now_ms) noexcept;
    bool tick(uint32_t now_ms) noexcept;
    void open_tab(ProbTab next_tab) noexcept;

    void dist_open(DistKind k) noexcept;
    void dist_recompute() noexcept;
    bool dist_send_to_calc() noexcept;

    void test_select(HypTestKind k) noexcept;
    void test_recompute() noexcept;
    bool test_send_to_calc() noexcept;

    void stats_recompute() noexcept;
    bool stats_send_to_calc() noexcept;

    static const char *tab_label(ProbTab t, bool zh) noexcept;
    static const char *dist_label(int idx, bool zh) noexcept;
    static const char *test_label(HypTestKind k, bool zh) noexcept;
};

}  // namespace flint::prob
