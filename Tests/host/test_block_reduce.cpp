#include <cassert>
#include <cmath>
#include <cstring>

#include "BlockLayout.hpp"
#include "BlockReduce.hpp"
#include "CircuitPhasor.hpp"

using namespace flint::ee;

namespace {

bool approx(double a, double b, double eps = 1e-4) {
    return std::fabs(a - b) <= eps * std::fmax(1.0, std::fabs(b));
}

void test_single_loop() {
    BlockGraph g{};
    assert(block_load_template(0, g));
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(r.path_count == 1U && r.loop_count == 1U && r.pair_count == 0U);
    assert(strcmp(r.paths[0].expr, "G") == 0);
    assert(strcmp(r.loops[0].expr, "-G*H") == 0);
    assert(strcmp(r.delta_expr, "1+G*H") == 0);
    assert(strcmp(r.mason_expr, "G/(1+G*H)") == 0);
    assert(strcmp(r.giac_query, "normal(G/(1+G*H))") == 0);
}

void test_crossed_loops_hu_shousong() {
    // Classic Hu Shousong crossed-feedback block diagram:
    // P1 = G1*G2*G3, L1 = -G1*G2*H1, L2 = -G2*G3*H2, L3 = -G1*G2*G3
    // All loops share node 2, so 0 non-touching pairs.
    BlockGraph g{};
    assert(block_load_template(2, g));
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(r.path_count == 1U);
    assert(r.loop_count == 3U);
    assert(r.pair_count == 0U);
    assert(strcmp(r.paths[0].expr, "G1*G2*G3") == 0);
    assert(strcmp(r.paths[0].cofactor, "1") == 0);
    assert(strstr(r.delta_expr, "G1*G2*H1") != nullptr);
    assert(strstr(r.delta_expr, "G2*G3*H2") != nullptr);
    assert(strstr(r.delta_expr, "G1*G2*G3") != nullptr);
}

void test_disturbance_and_error_transfer() {
    // R(0) -1-> E(1) -G1-> Nsum(2) -G2-> C(3), C -(-H)-> E
    BlockGraph g{};
    assert(block_load_template(3, g));

    // 1. C(s)/R(s) = G1*G2 / (1 + G1*G2*H)
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(strcmp(r.mason_expr, "G1*G2/(1+G1*G2*H)") == 0);

    // 2. Disturbance C(s)/N(s): in_node = 2, out_node = 3 -> G2 / (1 + G1*G2*H)
    g.in_node = 2U;
    g.out_node = 3U;
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(strcmp(r.mason_expr, "G2/(1+G1*G2*H)") == 0);

    // 3. Error E(s)/R(s): in_node = 0, out_node = 1 -> 1 / (1 + G1*G2*H)
    g.in_node = 0U;
    g.out_node = 1U;
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(strcmp(r.mason_expr, "1/(1+G1*G2*H)") == 0);
}

void test_two_non_touching_loops() {
    BlockGraph g{};
    assert(block_load_template(5, g));
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(r.path_count == 1U);
    assert(r.loop_count == 2U);
    assert(r.pair_count == 1U);
    assert(r.pairs[0].a == 0U && r.pairs[0].b == 1U);
    // Delta = 1 + G1*H1 + G3*H2 + G1*H1*G3*H2
    assert(strstr(r.delta_expr, "+G1*H1*G3*H2") != nullptr);
    assert(strcmp(r.paths[0].cofactor, "1") == 0);
}

void test_feedforward_cofactor_and_parallel_merge() {
    // 0->1(1), 1->2(G1), 2->3(G2), 1->3(Gf), 2->2(-L) [self-loop at 2 only!]
    // Path 1: 0->1->2->3 (touches 2 -> cofactor = 1)
    // Path 2: 0->1->3 (avoids 2 -> cofactor = 1 + L!)
    BlockGraph g{};
    g.clear(4U);
    g.add_branch(0, 1, +1, "1");
    g.add_branch(1, 2, +1, "G1");
    g.add_branch(2, 3, +1, "G2");
    g.add_branch(1, 3, +1, "Gf");
    g.add_branch(2, 2, -1, "L");
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(r.path_count == 2U && r.loop_count == 1U);
    assert(strcmp(r.delta_expr, "1+L") == 0);
    bool saw_cofactor = false;
    for (uint8_t k = 0U; k < r.path_count; ++k) {
        if (strcmp(r.paths[k].expr, "Gf") == 0) {
            assert(strcmp(r.paths[k].cofactor, "1+L") == 0);
            saw_cofactor = true;
        }
    }
    assert(saw_cofactor);

    // Parallel branches between 1->2 merge into (Ga+Gb).
    g.clear(3U);
    g.add_branch(0, 1, +1, "1");
    g.add_branch(1, 2, +1, "Ga");
    g.add_branch(1, 2, -1, "Gb");
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::Ok);
    assert(r.merged_parallel_count == 1U);
    assert(strcmp(r.mason_expr, "Ga-Gb") == 0);
}

void test_dense_graph_node_eq_fallback_and_no_path() {
    // Disconnected output -> NoPath
    BlockGraph g{};
    g.clear(3U);
    g.add_branch(0, 1, +1, "G");
    BlockSolveResult r{};
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::NoPath);

    // Complete directed graph on 5 nodes has > 24 elementary cycles -> NodeEqFallback
    g.clear(5U);
    for (uint8_t u = 0U; u < 5U; ++u) {
        for (uint8_t v = 0U; v < 5U; ++v) {
            if (u != v && g.branch_count < kBlockMaxBranches) {
                g.add_branch(u, v, +1, "a");
            }
        }
    }
    block_solve(g, r);
    assert(r.status == BlockSolveStatus::NodeEqFallback);
    assert(strncmp(r.giac_query, "normal(linsolve([", 17) == 0);
}

void test_block_layout() {
    BlockGraph g{};
    assert(block_load_template(2, g));  // Crossed loops (3 overlapping feedbacks)
    BlockDiagramLayout lay{};
    block_compute_layout(g, 256, 16, 108, lay);
    assert(lay.node_count == 5U && lay.branch_count == 7U);
    assert(lay.nodes[1].is_sum);
    assert(lay.nodes[3].is_takeoff);
    // Overlapping feedback arcs must receive distinct layers so they don't collide.
    uint8_t l4 = lay.routes[4].layer;
    uint8_t l5 = lay.routes[5].layer;
    uint8_t l6 = lay.routes[6].layer;
    assert(l4 >= 1U && l5 >= 1U && l6 >= 1U);
    assert(l4 != l5 && l4 != l6 && l5 != l6);
}

void test_circuit_phasor_rlc_transline() {
    // 1. Phasor parsing & parallel impedance
    Cplx a{}, b{}, p{};
    assert(parse_phasor("30+40j", a) && approx(cplx_mag(a), 50.0));
    assert(parse_phasor("10<60", b) && approx(b.re, 5.0) && approx(b.im, 8.66025));
    assert(parse_phasor("-j10k", p) && approx(p.re, 0.0) && approx(p.im, -10000.0));
    assert(cplx_parallel({100.0, 0.0}, {100.0, 0.0}, p) && approx(p.re, 50.0) && approx(p.im, 0.0));

    // 2. Series RLC: R=100, L=10mH, C=1uF -> f0=1591.549 Hz, X0=100, Q=1, BW=1591.549 Hz
    auto rlc = compute_rlc(100.0, 10e-3, 1e-6, false);
    assert(rlc.valid);
    assert(approx(rlc.f0, 1591.5494, 1e-3));
    assert(approx(rlc.x0, 100.0));
    assert(approx(rlc.q, 1.0));
    assert(approx(rlc.bw, 1591.5494, 1e-3));
    assert(approx(rlc.f_hi - rlc.f_lo, rlc.bw, 1e-3));

    // 3. Transmission line: Z0=50, ZL=100+0j -> Gamma=1/3, VSWR=2.0
    // At quarter-wave l=0.25*lambda -> Zin = Z0^2 / ZL = 2500 / 100 = 25 Ohm!
    auto tl = compute_trans_line(50.0, {100.0, 0.0}, 0.25);
    assert(tl.valid && !tl.zin_open);
    assert(approx(tl.gamma_mag, 1.0 / 3.0));
    assert(approx(tl.vswr, 2.0));
    assert(approx(tl.zin.re, 25.0) && approx(tl.zin.im, 0.0));
}

}  // namespace

int main() {
    test_single_loop();
    test_crossed_loops_hu_shousong();
    test_disturbance_and_error_transfer();
    test_two_non_touching_loops();
    test_feedforward_cofactor_and_parallel_merge();
    test_dense_graph_node_eq_fallback_and_no_path();
    test_block_layout();
    test_circuit_phasor_rlc_transline();
    return 0;
}
