/**
 * @file Core/apps/ee/BlockLayout.hpp
 * @brief Horizontal-spine automatic schematic layout for block diagrams.
 */
#pragma once

#include "BlockReduce.hpp"

#include <stdint.h>

namespace flint::ee {

enum class BranchRouteKind : uint8_t {
    Spine = 0,       // to == from + 1 (horizontal block box on main spine)
    Feedforward,     // to > from + 1  (upper arc above spine)
    Feedback,        // to < from      (lower arc below spine)
    SelfLoop,        // to == from     (compact loop below node)
};

struct BlockNodePos {
    int16_t x = 0;
    int16_t y = 0;
    bool    is_sum = false;
    bool    is_takeoff = false;
};

struct BlockBranchRoute {
    BranchRouteKind kind = BranchRouteKind::Spine;
    uint8_t layer = 0U;   // 1..4 arc track index (0 for spine)
    int16_t x0 = 0;
    int16_t x1 = 0;
    int16_t arc_y = 0;    // horizontal bridge y for upper/lower arcs
};

struct BlockDiagramLayout {
    uint8_t node_count = 0U;
    uint8_t branch_count = 0U;
    int16_t spine_y = 0;
    int16_t total_w = 0;
    BlockNodePos nodes[kBlockMaxNodes]{};
    BlockBranchRoute routes[kBlockMaxBranches]{};
};

// Computes collision-free spine and layered arc coordinates inside a viewport
// of width `view_w` and vertical band `[top_y, bottom_y]`.
inline void block_compute_layout(const BlockGraph &g, int view_w, int top_y, int bottom_y,
                                 BlockDiagramLayout &out) noexcept {
    out = {};
    const uint8_t n = (g.node_count > kBlockMaxNodes) ? kBlockMaxNodes : g.node_count;
    out.node_count = n;
    out.branch_count = g.branch_count;
    if (n < 2U) return;

    const int h = bottom_y - top_y;
    out.spine_y = static_cast<int16_t>(top_y + (h * 46) / 100);
    const int margin = (view_w >= 280) ? 20 : 14;
    const int min_step = (view_w >= 280) ? 48 : 38;
    int step = (view_w - 2 * margin) / static_cast<int>(n - 1U);
    if (step < min_step) step = min_step;
    out.total_w = static_cast<int16_t>(2 * margin + step * static_cast<int>(n - 1U));

    for (uint8_t i = 0U; i < n; ++i) {
        out.nodes[i].x = static_cast<int16_t>(margin + static_cast<int>(i) * step);
        out.nodes[i].y = out.spine_y;
        out.nodes[i].is_sum = (g.in_degree(i) >= 2U);
        out.nodes[i].is_takeoff = (g.out_degree(i) >= 2U);
    }

    // Track interval occupancy per layer (bitmask over node intervals 0..n-1)
    uint16_t upper_occ[4]{};
    uint16_t lower_occ[5]{};

    auto alloc_layer = [](uint16_t *occ, int max_layers, uint8_t a, uint8_t b) -> uint8_t {
        if (a > b) {
            const uint8_t t = a;
            a = b;
            b = t;
        }
        uint16_t span = 0U;
        for (uint8_t k = a; k < b; ++k) span = static_cast<uint16_t>(span | (1U << k));
        if (span == 0U) span = static_cast<uint16_t>(1U << a);
        for (int l = 0; l < max_layers; ++l) {
            if ((occ[l] & span) == 0U) {
                occ[l] = static_cast<uint16_t>(occ[l] | span);
                return static_cast<uint8_t>(l + 1);
            }
        }
        return static_cast<uint8_t>(max_layers);
    };

    const int up_pitch = (h >= 120) ? 14 : 9;
    const int dn_pitch = (h >= 120) ? 14 : 9;

    for (uint8_t i = 0U; i < g.branch_count; ++i) {
        const BlockBranch &b = g.branches[i];
        BlockBranchRoute &r = out.routes[i];
        if (b.from >= n || b.to >= n) continue;
        r.x0 = out.nodes[b.from].x;
        r.x1 = out.nodes[b.to].x;

        if (b.to == static_cast<uint8_t>(b.from + 1U)) {
            r.kind = BranchRouteKind::Spine;
            r.layer = 0U;
            r.arc_y = out.spine_y;
        } else if (b.to > b.from) {
            r.kind = BranchRouteKind::Feedforward;
            r.layer = alloc_layer(upper_occ, 4, b.from, b.to);
            int y = out.spine_y - 6 - static_cast<int>(r.layer) * up_pitch;
            if (y < top_y + 4) y = top_y + 4;
            r.arc_y = static_cast<int16_t>(y);
        } else if (b.to < b.from) {
            r.kind = BranchRouteKind::Feedback;
            r.layer = alloc_layer(lower_occ, 5, b.from, b.to);
            int y = out.spine_y + 6 + static_cast<int>(r.layer) * dn_pitch;
            if (y > bottom_y - 4) y = bottom_y - 4;
            r.arc_y = static_cast<int16_t>(y);
        } else {
            r.kind = BranchRouteKind::SelfLoop;
            r.layer = alloc_layer(lower_occ, 5, b.from, b.from);
            int y = out.spine_y + 6 + static_cast<int>(r.layer) * dn_pitch;
            if (y > bottom_y - 4) y = bottom_y - 4;
            r.arc_y = static_cast<int16_t>(y);
        }
    }
}

}  // namespace flint::ee
