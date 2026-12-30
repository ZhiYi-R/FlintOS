/**
 * @file Tests/host/test_prob_state.cpp
 * @brief Unit tests for standalone Prob App (distributions, Q(x)/Q^-1(p), tests, stats).
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ProbState.hpp"
#include "services/AppHandoff.hpp"

using namespace flint::prob;

static bool approx(double a, double b, double tol = 1e-3) {
    return fabs(a - b) <= tol;
}

static void test_normal_and_comm_q() {
    ProbState st;
    st.init(false);
    st.dist_open(DistKind::Normal);
    // Default mu=0, sig=1, x=1.96
    assert(st.d_res.valid);
    assert(approx(st.d_res.cdf, 0.975002, 1e-4));
    assert(approx(st.d_res.upper, 0.024998, 1e-4));
    assert(approx(st.d_res.pdf, 0.05844, 1e-4));

    // Inverse mode: Q^-1(1e-3) ~= 3.09023
    st.d_inverse = true;
    st.d_form.set_field(2U, "1e-3");
    st.dist_recompute();
    assert(st.d_res.valid);
    assert(approx(st.d_res.q_inv, 3.090232, 1e-4));
    assert(approx(st.d_res.inv_x, -3.090232, 1e-4));

    // Handoff to Calc
    flint::services::handoff::clear();
    assert(st.dist_send_to_calc());
    assert(st.exit_state == ProbExit::Handoff);
    flint::services::handoff::Handoff p{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Calc, p));
    assert(p.kind == flint::services::handoff::PayloadKind::InsertCalcExpr);
    assert(strstr(p.text, "-3.09023") != nullptr);
}

static void test_continuous_and_discrete_dists() {
    ProbState st;
    st.init(false);

    // Student-t df=10, x=2.228 -> CDF ~= 0.975
    st.dist_open(DistKind::StudentT);
    assert(st.d_res.valid);
    assert(approx(st.d_res.cdf, 0.975, 5e-4));
    st.d_inverse = true;
    st.d_form.set_field(1U, "0.975");
    st.dist_recompute();
    assert(approx(st.d_res.inv_x, 2.22814, 1e-3));

    // Chi-Square df=5, x=11.07 -> CDF ~= 0.95
    st.dist_open(DistKind::ChiSq);
    assert(st.d_res.valid);
    assert(approx(st.d_res.cdf, 0.95, 5e-4));
    st.d_inverse = true;
    st.d_form.set_field(1U, "0.95");
    st.dist_recompute();
    assert(approx(st.d_res.inv_x, 11.0705, 2e-3));

    // F(5, 10) at x=3.3258 -> CDF ~= 0.95
    st.dist_open(DistKind::FDist);
    st.d_form.set_field(2U, "3.3258");
    st.dist_recompute();
    assert(st.d_res.valid);
    assert(approx(st.d_res.cdf, 0.95, 5e-4));

    // Binomial(10, 0.5) at k=5 -> PMF = 252/1024 = 0.24609375, CDF = 638/1024 = 0.623046875
    st.dist_open(DistKind::Binomial);
    assert(st.d_res.valid);
    assert(approx(st.d_res.pdf, 0.24609375, 1e-5));
    assert(approx(st.d_res.cdf, 0.623046875, 1e-5));

    // Poisson(4) at k=3 -> PMF = 4^3 * e^-4 / 6 = 0.195367, CDF = 0.433470
    st.dist_open(DistKind::Poisson);
    assert(st.d_res.valid);
    assert(approx(st.d_res.pdf, 0.195367, 1e-4));
    assert(approx(st.d_res.cdf, 0.433470, 1e-4));

    // Expon(1) at x=1 -> CDF = 1 - e^-1 = 0.632121
    st.dist_open(DistKind::Expon);
    assert(st.d_res.valid);
    assert(approx(st.d_res.cdf, 0.632121, 1e-4));

    // Uniform(0, 10) at x=3 -> PDF=0.1, CDF=0.3
    st.dist_open(DistKind::Uniform);
    assert(st.d_res.valid);
    assert(approx(st.d_res.pdf, 0.1, 1e-6));
    assert(approx(st.d_res.cdf, 0.3, 1e-6));

    // Geom(0.25) at k=3 -> PMF = 0.75^2 * 0.25 = 0.140625, CDF = 1 - 0.75^3 = 0.578125
    st.dist_open(DistKind::Geom);
    assert(st.d_res.valid);
    assert(approx(st.d_res.pdf, 0.140625, 1e-5));
    assert(approx(st.d_res.cdf, 0.578125, 1e-5));
}

static void test_hypothesis_tests() {
    ProbState st;
    st.init(false);

    // 1-Sample Z-Test: xbar=10.5, mu0=10, sig=1.2, n=36 -> z=2.5, p_two ~= 0.01242, reject=true
    st.test_select(HypTestKind::ZTest1);
    assert(st.t_res.valid);
    assert(approx(st.t_res.stat, 2.5, 1e-5));
    assert(approx(st.t_res.p_two, 0.012419, 1e-4));
    assert(st.t_res.reject);
    assert(st.t_res.has_ci && st.t_res.ci_lo < 10.5 && st.t_res.ci_hi > 10.5);

    // 1-Sample t-Test: xbar=10.5, mu0=10, s=1.2, n=16 -> t=1.6667, df=15, p_two ~= 0.1163, reject=false
    st.test_select(HypTestKind::TTest1);
    assert(st.t_res.valid);
    assert(approx(st.t_res.stat, 1.66667, 1e-4));
    assert(approx(st.t_res.df, 15.0, 1e-6));
    assert(approx(st.t_res.p_two, 0.1163, 2e-3));
    assert(!st.t_res.reject);

    // Welch 2-sample t-Test
    st.test_select(HypTestKind::WelchT2);
    assert(st.t_res.valid);
    assert(st.t_res.df > 20.0 && st.t_res.p_two > 0.0 && st.t_res.p_two < 1.0);

    // 1-Prop Z-Test: k=58, n=100, p0=0.5 -> z=1.6, p_two ~= 0.1096
    st.test_select(HypTestKind::PropZ1);
    assert(st.t_res.valid);
    assert(approx(st.t_res.stat, 1.6, 1e-5));
    assert(approx(st.t_res.p_two, 0.1096, 1e-3));

    // Chi-Sq Variance: s=1.4, sig0=1.0, n=16 -> chi2 = 15 * 1.96 = 29.4
    st.test_select(HypTestKind::ChiSqVar);
    assert(st.t_res.valid);
    assert(approx(st.t_res.stat, 29.4, 1e-5));
    assert(st.t_res.reject);
}

static void test_stats_and_regression() {
    ProbState st;
    st.init(false);
    // 1-var default: 10.1,10.3,9.9,10.2,10.0 -> mean=10.1, med=10.1, min=9.9, max=10.3
    assert(st.s_res.valid && !st.s_res.has_xy);
    assert(st.s_res.n == 5);
    assert(approx(st.s_res.mean_x, 10.1, 1e-6));
    assert(approx(st.s_res.med_x, 10.1, 1e-6));
    assert(approx(st.s_res.min_x, 9.9, 1e-6));
    assert(approx(st.s_res.max_x, 10.3, 1e-6));

    // 2-var exact line: y = 2x + 1
    st.s_form.set_field(0U, "1,2,3,4,5");
    st.s_form.set_field(1U, "3,5,7,9,11");
    st.stats_recompute();
    assert(st.s_res.valid && st.s_res.has_xy);
    assert(approx(st.s_res.reg_a, 2.0, 1e-6));
    assert(approx(st.s_res.reg_b, 1.0, 1e-6));
    assert(approx(st.s_res.corr_r, 1.0, 1e-6));
    assert(approx(st.s_res.r2, 1.0, 1e-6));

    flint::services::handoff::clear();
    assert(st.stats_send_to_calc());
    flint::services::handoff::Handoff p{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Calc, p));
    assert(strstr(p.text, "2*x+1") != nullptr);
}

int main() {
    test_normal_and_comm_q();
    test_continuous_and_discrete_dists();
    test_hypothesis_tests();
    test_stats_and_regression();
    printf("test_prob_state: all checks passed\n");
    return 0;
}
