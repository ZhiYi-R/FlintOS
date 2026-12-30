/**
 * @file Core/apps/ee/BlockReduce.hpp
 * @brief Symbolic & s-domain block diagram / signal-flow-graph simplifier
 *        using Mason's Gain Formula with node-equation fallback.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

namespace flint::ee {

static constexpr int kBlockMaxNodes       = 12;
static constexpr int kBlockMaxBranches    = 24;
static constexpr int kBlockMaxPaths       = 16;
static constexpr int kBlockMaxLoops       = 24;
static constexpr int kBlockMaxPairsShown  = 16;
static constexpr int kBlockGainCap        = 48;
static constexpr int kBlockTermCap        = 160;
static constexpr int kBlockExprCap        = 512;

struct BlockBranch {
    uint8_t from = 0U;
    uint8_t to = 1U;
    int8_t  sign = 1;                  // +1 or -1
    char    gain[kBlockGainCap]{};     // e.g. "G1", "H2", "1", "K/(s*(s+2))"
};

struct BlockGraph {
    uint8_t node_count = 0U;           // 2..kBlockMaxNodes (0-based internally, shown as 1..N)
    uint8_t branch_count = 0U;         // 0..kBlockMaxBranches
    uint8_t in_node = 0U;              // input node (default 0 = R)
    uint8_t out_node = 1U;             // output node (default N-1 = C)
    BlockBranch branches[kBlockMaxBranches]{};

    void clear(uint8_t nodes = 2U) noexcept;
    bool add_branch(uint8_t from, uint8_t to, int8_t sign, const char *gain) noexcept;
    bool remove_branch(int idx) noexcept;
    uint8_t in_degree(uint8_t node) const noexcept;
    uint8_t out_degree(uint8_t node) const noexcept;
};

struct MasonPath {
    uint16_t node_mask = 0U;
    uint8_t  node_len = 0U;
    uint8_t  nodes[kBlockMaxNodes]{};
    int8_t   sign = 1;
    char     mag[kBlockTermCap]{};     // unsigned magnitude expression
    char     expr[kBlockTermCap]{};    // signed path gain expression
    char     cofactor[kBlockTermCap]{}; // Delta_k expression
};

struct MasonLoop {
    uint16_t node_mask = 0U;
    uint8_t  node_len = 0U;
    uint8_t  nodes[kBlockMaxNodes]{};  // closed cycle vertices (start..last)
    int8_t   sign = 1;
    char     mag[kBlockTermCap]{};     // unsigned magnitude expression
    char     expr[kBlockTermCap]{};    // signed loop gain expression
};

struct NonTouchingPair {
    uint8_t a = 0U;                    // loop index a
    uint8_t b = 0U;                    // loop index b
};

enum class BlockSolveStatus : uint8_t {
    Ok = 0,
    NoPath,
    NodeEqFallback,                    // > kBlockMaxLoops: solved via Giac node equations
    InvalidGraph,
    ExprOverflow,
};

struct BlockSolveResult {
    BlockSolveStatus status = BlockSolveStatus::InvalidGraph;
    uint8_t path_count = 0U;
    uint8_t loop_count = 0U;
    uint8_t pair_count = 0U;           // total non-touching loop pairs
    uint8_t triple_count = 0U;         // total non-touching loop triples
    uint8_t merged_parallel_count = 0U;
    MasonPath paths[kBlockMaxPaths]{};
    MasonLoop loops[kBlockMaxLoops]{};
    NonTouchingPair pairs[kBlockMaxPairsShown]{};
    char delta_expr[kBlockExprCap]{};
    char mason_expr[kBlockExprCap]{};      // human-readable (sum P_k*D_k)/(Delta)
    char giac_query[kBlockExprCap]{};      // Giac normal(...) or linsolve(...) query
};

struct BlockTemplateInfo {
    const char *name_en;
    const char *name_zh;
    const char *desc_en;
    const char *desc_zh;
};

int block_template_count() noexcept;
const BlockTemplateInfo *block_template_info(int idx) noexcept;
bool block_load_template(int idx, BlockGraph &out) noexcept;

// Runs deterministic Mason's Gain Formula (or builds Giac node-equation fallback).
// Allocates zero heap memory; caller should own BlockSolveResult on heap on HP 39gII.
void block_solve(const BlockGraph &graph, BlockSolveResult &out) noexcept;

}  // namespace flint::ee
