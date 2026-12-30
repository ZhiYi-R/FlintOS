/**
 * @file Core/apps/ee/BlockReduce.cpp
 * @brief Deterministic Mason's Gain Formula and node-equation fallback reducer.
 */

#include "BlockReduce.hpp"

#include <ctype.h>
#include <new>
#include <stdio.h>
#include <string.h>

namespace flint::ee {

namespace {

void copy_str(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    const size_t n = strnlen(src, cap - 1U);
    memcpy(dst, src, n);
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

void trim_copy(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (*src && isspace(static_cast<unsigned char>(*src))) ++src;
    size_t len = strlen(src);
    while (len > 0U && isspace(static_cast<unsigned char>(src[len - 1U]))) --len;
    if (len >= cap) len = cap - 1U;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool is_outer_paren_wrapped(const char *s, size_t len) noexcept {
    if (len < 2U || s[0] != '(' || s[len - 1U] != ')') return false;
    int depth = 0;
    for (size_t i = 0U; i < len; ++i) {
        if (s[i] == '(') ++depth;
        else if (s[i] == ')') {
            --depth;
            if (depth == 0 && i + 1U < len) return false;
        }
    }
    return depth == 0;
}

// True if expression contains top-level '+' or '-' (outside parentheses)
// so multiplying it requires wrapping in parentheses.
bool needs_mul_parens(const char *s) noexcept {
    int depth = 0;
    for (size_t i = 0U; s[i] != '\0'; ++i) {
        const char c = s[i];
        if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if (c == ')' || c == ']' || c == '}') {
            if (depth > 0) --depth;
        } else if (depth == 0 && (c == '+' || c == '-')) {
            if (i > 0U) return true;
        }
    }
    return false;
}

// True if expression contains top-level '/' (so multiplying by another fraction
// or inverting benefits from parentheses for clarity).
bool has_top_level_div(const char *s) noexcept {
    int depth = 0;
    for (size_t i = 0U; s[i] != '\0'; ++i) {
        if (s[i] == '(') ++depth;
        else if (s[i] == ')' && depth > 0) --depth;
        else if (depth == 0 && s[i] == '/') return true;
    }
    return false;
}

// Strips leading unary +/- if it applies to the whole expression (not e.g. "-a+b").
void normalize_factor(const char *raw, int8_t ext_sign, int8_t &out_sign, char *out_mag, size_t cap) noexcept {
    char tmp[kBlockTermCap];
    trim_copy(tmp, sizeof(tmp), raw);
    out_sign = (ext_sign < 0) ? -1 : 1;

    if (tmp[0] == '\0') {
        copy_str(out_mag, cap, "1");
        return;
    }

    // Peel matching outer parentheses repeatedly.
    size_t len = strlen(tmp);
    while (is_outer_paren_wrapped(tmp, len)) {
        memmove(tmp, tmp + 1U, len - 2U);
        len -= 2U;
        tmp[len] = '\0';
        trim_copy(tmp, sizeof(tmp), tmp);
        len = strlen(tmp);
    }

    if ((tmp[0] == '-' || tmp[0] == '+') && !needs_mul_parens(tmp + 1U)) {
        if (tmp[0] == '-') out_sign = static_cast<int8_t>(-out_sign);
        trim_copy(out_mag, cap, tmp + 1U);
    } else {
        copy_str(out_mag, cap, tmp);
    }

    if (out_mag[0] == '\0') copy_str(out_mag, cap, "1");
}

bool is_zero_literal(const char *s) noexcept {
    return strcmp(s, "0") == 0 || strcmp(s, "0.0") == 0;
}

bool is_one_literal(const char *s) noexcept {
    return strcmp(s, "1") == 0 || strcmp(s, "1.0") == 0;
}

bool format_signed_expr(int8_t sign, const char *mag, char *out, size_t cap) noexcept {
    if (!out || cap == 0U) return false;
    out[0] = '\0';
    if (is_zero_literal(mag)) {
        return append_str(out, cap, "0");
    }
    if (sign < 0) {
        if (needs_mul_parens(mag)) {
            return append_str(out, cap, "-(") && append_str(out, cap, mag) && append_str(out, cap, ")");
        }
        return append_str(out, cap, "-") && append_str(out, cap, mag);
    }
    return append_str(out, cap, mag);
}

struct ProductAcc {
    int8_t sign = 1;
    bool   is_zero = false;
    bool   has_factor = false;
    char   mag[kBlockTermCap]{};

    bool mul(int8_t s, const char *m) noexcept {
        if (is_zero) return true;
        if (is_zero_literal(m)) {
            is_zero = true;
            sign = 1;
            copy_str(mag, sizeof(mag), "0");
            return true;
        }
        if (s < 0) sign = static_cast<int8_t>(-sign);
        if (is_one_literal(m)) {
            return true;
        }
        const bool wrap = has_factor && (needs_mul_parens(m) || has_top_level_div(m));
        if (has_factor) {
            if ((needs_mul_parens(mag) || has_top_level_div(mag)) &&
                !is_outer_paren_wrapped(mag, strlen(mag))) {
                char prev[kBlockTermCap];
                copy_str(prev, sizeof(prev), mag);
                mag[0] = '\0';
                if (!append_str(mag, sizeof(mag), "(") ||
                    !append_str(mag, sizeof(mag), prev) ||
                    !append_str(mag, sizeof(mag), ")")) {
                    return false;
                }
            }
            if (!append_str(mag, sizeof(mag), "*")) return false;
        }
        if (wrap) {
            if (!append_str(mag, sizeof(mag), "(") ||
                !append_str(mag, sizeof(mag), m) ||
                !append_str(mag, sizeof(mag), ")")) {
                return false;
            }
        } else {
            if (!append_str(mag, sizeof(mag), m)) return false;
        }
        has_factor = true;
        return true;
    }

    const char *final_mag() noexcept {
        if (is_zero) return "0";
        if (!has_factor) copy_str(mag, sizeof(mag), "1");
        return mag;
    }
};

struct MergedEdge {
    uint8_t from = 0U;
    uint8_t to = 0U;
    int8_t  sign = 1;
    char    mag[kBlockTermCap]{};
};

struct SolverCtx {
    MergedEdge edges[kBlockMaxBranches]{};
    char num[kBlockExprCap]{};
    char merge_sum[kBlockTermCap]{};
    char merge_first[kBlockTermCap]{};
    char merge_m[kBlockTermCap]{};
    ProductAcc prod{};
    ProductAcc delta_stack[kBlockMaxNodes + 1]{};
    uint8_t edge_count = 0U;
    uint8_t node_count = 0U;
    uint8_t in_node = 0U;
    uint8_t out_node = 0U;
    BlockSolveResult *res = nullptr;
    bool overflow = false;
    bool too_many_loops = false;

    uint8_t cur_nodes[kBlockMaxNodes]{};
    uint8_t cur_edges[kBlockMaxNodes]{};

    bool merge_edges(const BlockGraph &g, uint8_t &merged_parallel_count) noexcept {
        edge_count = 0U;
        merged_parallel_count = 0U;
        bool used[kBlockMaxBranches]{};

        for (uint8_t i = 0U; i < g.branch_count; ++i) {
            if (used[i]) continue;
            const uint8_t u = g.branches[i].from;
            const uint8_t v = g.branches[i].to;
            if (u >= g.node_count || v >= g.node_count) continue;

            merge_sum[0] = '\0';
            merge_first[0] = '\0';
            int8_t first_sign = 1;
            uint8_t group_cnt = 0U;

            for (uint8_t j = i; j < g.branch_count; ++j) {
                if (used[j] || g.branches[j].from != u || g.branches[j].to != v) continue;
                used[j] = true;

                int8_t s = 1;
                normalize_factor(g.branches[j].gain, g.branches[j].sign, s, merge_m, sizeof(merge_m));
                if (is_zero_literal(merge_m)) continue;

                if (group_cnt == 0U) {
                    first_sign = s;
                    copy_str(merge_first, sizeof(merge_first), merge_m);
                    if (!format_signed_expr(s, merge_m, merge_sum, sizeof(merge_sum))) return false;
                } else {
                    const bool wrap = needs_mul_parens(merge_m);
                    if (!append_str(merge_sum, sizeof(merge_sum), (s > 0) ? "+" : "-")) return false;
                    if (wrap) {
                        if (!append_str(merge_sum, sizeof(merge_sum), "(") ||
                            !append_str(merge_sum, sizeof(merge_sum), merge_m) ||
                            !append_str(merge_sum, sizeof(merge_sum), ")")) {
                            return false;
                        }
                    } else if (!append_str(merge_sum, sizeof(merge_sum), merge_m)) {
                        return false;
                    }
                }
                ++group_cnt;
            }

            if (group_cnt == 0U) continue;
            if (group_cnt > 1U) {
                merged_parallel_count = static_cast<uint8_t>(merged_parallel_count + (group_cnt - 1U));
                edges[edge_count].from = u;
                edges[edge_count].to = v;
                edges[edge_count].sign = 1;
                copy_str(edges[edge_count].mag, sizeof(edges[edge_count].mag), merge_sum);
            } else {
                edges[edge_count].from = u;
                edges[edge_count].to = v;
                edges[edge_count].sign = first_sign;
                copy_str(edges[edge_count].mag, sizeof(edges[edge_count].mag), merge_first);
            }
            ++edge_count;
        }
        return true;
    }

    void dfs_paths(uint8_t u, uint16_t visited, uint8_t depth) noexcept {
        if (overflow) return;
        if (u == out_node) {
            if (res->path_count >= kBlockMaxPaths) {
                overflow = true;
                return;
            }
            MasonPath &p = res->paths[res->path_count];
            p = {};
            p.node_mask = visited;
            p.node_len = depth;
            memcpy(p.nodes, cur_nodes, depth);
            prod = {};
            for (uint8_t i = 0U; i + 1U < depth; ++i) {
                const MergedEdge &e = edges[cur_edges[i]];
                if (!prod.mul(e.sign, e.mag)) {
                    overflow = true;
                    return;
                }
            }
            p.sign = prod.sign;
            copy_str(p.mag, sizeof(p.mag), prod.final_mag());
            if (!format_signed_expr(p.sign, p.mag, p.expr, sizeof(p.expr))) {
                overflow = true;
                return;
            }
            ++res->path_count;
            return;
        }

        for (uint8_t ei = 0U; ei < edge_count; ++ei) {
            if (edges[ei].from != u) continue;
            const uint8_t v = edges[ei].to;
            if ((visited & (1U << v)) != 0U) continue;
            if (depth >= kBlockMaxNodes) continue;
            cur_nodes[depth] = v;
            cur_edges[depth - 1U] = ei;
            dfs_paths(v, static_cast<uint16_t>(visited | (1U << v)), static_cast<uint8_t>(depth + 1U));
            if (overflow) return;
        }
    }

    void dfs_loops(uint8_t start, uint8_t u, uint16_t visited, uint8_t depth) noexcept {
        if (overflow || too_many_loops) return;
        for (uint8_t ei = 0U; ei < edge_count; ++ei) {
            if (edges[ei].from != u) continue;
            const uint8_t v = edges[ei].to;
            if (v < start) continue;
            if (v == start) {
                if (res->loop_count >= kBlockMaxLoops) {
                    too_many_loops = true;
                    return;
                }
                MasonLoop &lp = res->loops[res->loop_count];
                lp = {};
                lp.node_mask = visited;
                lp.node_len = depth;
                memcpy(lp.nodes, cur_nodes, depth);
                prod = {};
                for (uint8_t i = 0U; i + 1U < depth; ++i) {
                    const MergedEdge &e = edges[cur_edges[i]];
                    if (!prod.mul(e.sign, e.mag)) {
                        overflow = true;
                        return;
                    }
                }
                if (!prod.mul(edges[ei].sign, edges[ei].mag)) {
                    overflow = true;
                    return;
                }
                lp.sign = prod.sign;
                copy_str(lp.mag, sizeof(lp.mag), prod.final_mag());
                if (!format_signed_expr(lp.sign, lp.mag, lp.expr, sizeof(lp.expr))) {
                    overflow = true;
                    return;
                }
                ++res->loop_count;
                continue;
            }
            if ((visited & (1U << v)) != 0U) continue;
            if (depth >= kBlockMaxNodes) continue;
            cur_nodes[depth] = v;
            cur_edges[depth - 1U] = ei;
            dfs_loops(start, v, static_cast<uint16_t>(visited | (1U << v)), static_cast<uint8_t>(depth + 1U));
            if (overflow || too_many_loops) return;
        }
    }

    // Recursively appends Mason determinant terms (-1)^order * prod(L_i) for all
    // mutually non-touching loop subsets avoiding forbidden_mask.
    void build_delta_terms(uint8_t start_idx, uint8_t order, uint16_t used_mask,
                           uint16_t forbidden_mask,
                           char *out, size_t cap, bool record_stats) noexcept {
        if (overflow || order >= kBlockMaxNodes) return;
        for (uint8_t i = start_idx; i < res->loop_count; ++i) {
            const uint16_t lm = res->loops[i].node_mask;
            if ((lm & forbidden_mask) != 0U || (lm & used_mask) != 0U) continue;

            ProductAcc &next = delta_stack[order + 1U];
            next = delta_stack[order];
            if (!next.mul(res->loops[i].sign, res->loops[i].mag)) {
                overflow = true;
                return;
            }
            const uint8_t next_order = static_cast<uint8_t>(order + 1U);
            const int8_t term_sign = ((next_order & 1U) != 0U)
                                         ? static_cast<int8_t>(-next.sign)
                                         : next.sign;
            const char *m = next.final_mag();

            if (record_stats) {
                if (next_order == 2U) {
                    if (res->pair_count < 255U) ++res->pair_count;
                } else if (next_order == 3U) {
                    if (res->triple_count < 255U) ++res->triple_count;
                }
            }

            if (!is_zero_literal(m)) {
                if (!append_str(out, cap, (term_sign >= 0) ? "+" : "-")) {
                    overflow = true;
                    return;
                }
                const bool wrap = needs_mul_parens(m);
                if (wrap) {
                    if (!append_str(out, cap, "(") ||
                        !append_str(out, cap, m) ||
                        !append_str(out, cap, ")")) {
                        overflow = true;
                        return;
                    }
                } else {
                    if (!append_str(out, cap, m)) {
                        overflow = true;
                        return;
                    }
                }
            }

            build_delta_terms(static_cast<uint8_t>(i + 1U), next_order,
                              static_cast<uint16_t>(used_mask | lm),
                              forbidden_mask, out, cap, record_stats);
            if (overflow) return;
        }
    }

    bool build_delta(uint16_t forbidden_mask, char *out, size_t cap, bool record_stats) noexcept {
        copy_str(out, cap, "1");
        delta_stack[0] = {};
        build_delta_terms(0U, 0U, 0U, forbidden_mask, out, cap, record_stats);
        return !overflow;
    }
};

// Fallback for dense graphs (> kBlockMaxLoops): emit exact Giac linsolve query
// for x_0..x_{N-1} with unit excitation at in_node, extracting x_{out_node}.
bool build_node_eq_query(const MergedEdge *edges, uint8_t edge_count,
                         uint8_t node_count, uint8_t in_node, uint8_t out_node,
                         char *out, size_t cap) noexcept {
    // Build: normal(linsolve([eq0,eq1,...],[__n0,__n1,...])[out_node])
    copy_str(out, cap, "normal(linsolve([");
    for (uint8_t v = 0U; v < node_count; ++v) {
        if (v > 0U && !append_str(out, cap, ",")) return false;
        char lhs[16];
        snprintf(lhs, sizeof(lhs), "__n%u=", static_cast<unsigned>(v));
        if (!append_str(out, cap, lhs)) return false;

        bool any = false;
        if (v == in_node) {
            if (!append_str(out, cap, "1")) return false;
            any = true;
        }
        for (uint8_t ei = 0U; ei < edge_count; ++ei) {
            if (edges[ei].to != v) continue;
            const char *m = edges[ei].mag;
            if (is_zero_literal(m)) continue;
            if (any) {
                if (!append_str(out, cap, (edges[ei].sign >= 0) ? "+" : "-")) return false;
            } else if (edges[ei].sign < 0) {
                if (!append_str(out, cap, "-")) return false;
            }
            if (!is_one_literal(m)) {
                const bool wrap = needs_mul_parens(m) || has_top_level_div(m);
                if (wrap) {
                    if (!append_str(out, cap, "(") || !append_str(out, cap, m) || !append_str(out, cap, ")*")) {
                        return false;
                    }
                } else {
                    if (!append_str(out, cap, m) || !append_str(out, cap, "*")) return false;
                }
            }
            char src_var[12];
            snprintf(src_var, sizeof(src_var), "__n%u", static_cast<unsigned>(edges[ei].from));
            if (!append_str(out, cap, src_var)) return false;
            any = true;
        }
        if (!any && !append_str(out, cap, "0")) return false;
    }

    if (!append_str(out, cap, "],[")) return false;
    for (uint8_t v = 0U; v < node_count; ++v) {
        if (v > 0U && !append_str(out, cap, ",")) return false;
        char var[12];
        snprintf(var, sizeof(var), "__n%u", static_cast<unsigned>(v));
        if (!append_str(out, cap, var)) return false;
    }
    char tail[24];
    snprintf(tail, sizeof(tail), "])[%u])", static_cast<unsigned>(out_node));
    return append_str(out, cap, tail);
}

static constexpr BlockTemplateInfo kTemplates[] = {
    {
        "Single Loop", "单闭环负反馈",
        "Classic G(s) with feedback H(s)", "经典单回路负反馈 G/(1+GH)"
    },
    {
        "Nested Loops", "嵌套双闭环",
        "Inner local loop + outer main feedback", "内局部负反馈 + 主负反馈"
    },
    {
        "Crossed Loops", "交错双反馈",
        "Hu Shousong crossed feedback exam classic", "胡寿松经典交错反馈大题"
    },
    {
        "Disturbance N", "带扰动输入闭环",
        "Switch R->N (node 3) for C/N or E/R", "可切输入节点3求扰动 C/N 或误差 E/R"
    },
    {
        "Feedforward", "前馈+反馈复合",
        "Forward path G1*G2 + feedforward Gf", "主通道 + 前馈补偿 + 主反馈"
    },
    {
        "2 Non-Touching", "双互不接触回路",
        "Two disjoint loops showing L1*L2 term", "两独立不接触回路(含L1*L2项)"
    },
    {
        "3-Order s-TF", "三阶具体s域闭环",
        "Concrete s-domain loop ready for Bode/RL", "具体s域传函,化简后直通Bode/根轨迹"
    },
    {
        "Self-Loop SFG", "含自环信号流图",
        "Signal flow graph with self-loop at node 2", "含节点自环的标准信号流图"
    },
};

}  // namespace

void BlockGraph::clear(uint8_t nodes) noexcept {
    node_count = (nodes < 2U) ? 2U : ((nodes > kBlockMaxNodes) ? kBlockMaxNodes : nodes);
    branch_count = 0U;
    in_node = 0U;
    out_node = static_cast<uint8_t>(node_count - 1U);
    memset(branches, 0, sizeof(branches));
}

bool BlockGraph::add_branch(uint8_t from, uint8_t to, int8_t sign, const char *gain) noexcept {
    if (branch_count >= kBlockMaxBranches) return false;
    if (from >= kBlockMaxNodes || to >= kBlockMaxNodes) return false;
    if (from + 1U > node_count) node_count = static_cast<uint8_t>(from + 1U);
    if (to + 1U > node_count) node_count = static_cast<uint8_t>(to + 1U);
    BlockBranch &b = branches[branch_count++];
    b.from = from;
    b.to = to;
    b.sign = (sign < 0) ? -1 : 1;
    trim_copy(b.gain, sizeof(b.gain), (gain && gain[0]) ? gain : "1");
    if (b.gain[0] == '\0') copy_str(b.gain, sizeof(b.gain), "1");
    return true;
}

bool BlockGraph::remove_branch(int idx) noexcept {
    if (idx < 0 || idx >= static_cast<int>(branch_count)) return false;
    for (int i = idx; i + 1 < static_cast<int>(branch_count); ++i) {
        branches[i] = branches[i + 1];
    }
    --branch_count;
    return true;
}

uint8_t BlockGraph::in_degree(uint8_t node) const noexcept {
    uint8_t d = 0U;
    for (uint8_t i = 0U; i < branch_count; ++i) {
        if (branches[i].to == node) ++d;
    }
    return d;
}

uint8_t BlockGraph::out_degree(uint8_t node) const noexcept {
    uint8_t d = 0U;
    for (uint8_t i = 0U; i < branch_count; ++i) {
        if (branches[i].from == node) ++d;
    }
    return d;
}

int block_template_count() noexcept {
    return static_cast<int>(sizeof(kTemplates) / sizeof(kTemplates[0]));
}

const BlockTemplateInfo *block_template_info(int idx) noexcept {
    if (idx < 0 || idx >= block_template_count()) return nullptr;
    return &kTemplates[idx];
}

bool block_load_template(int idx, BlockGraph &out) noexcept {
    switch (idx) {
    case 0:  // Single Loop: R(0) -> E(1) -> C(2), C -> E (-H)
        out.clear(3U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G");
        out.add_branch(2, 1, -1, "H");
        return true;

    case 1:  // Nested Loops: 0 -> 1 -> 2 -> 3 -> 4, inner 3->2 (-H1), outer 4->1 (-H2)
        out.clear(5U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(3, 4, +1, "G3");
        out.add_branch(3, 2, -1, "H1");
        out.add_branch(4, 1, -1, "H2");
        return true;

    case 2:  // Crossed Loops (Hu Shousong classic):
             // 0 -1-> 1 -G1-> 2 -G2-> 3 -G3-> 4, 3 -(-H1)-> 1, 4 -(-H2)-> 2, 4 -(-1)-> 1
        out.clear(5U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(3, 4, +1, "G3");
        out.add_branch(3, 1, -1, "H1");
        out.add_branch(4, 2, -1, "H2");
        out.add_branch(4, 1, -1, "1");
        return true;

    case 3:  // Disturbance loop: R(0)->E(1)-G1->Nsum(2)-G2->C(3), C->E(-H)
             // Set in_node=2 for C/N, out_node=1 for E/R!
        out.clear(4U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(3, 1, -1, "H");
        return true;

    case 4:  // Feedforward + Feedback: 0->1-G1->2-G2->3, 1-Gf->3, 3-(-H)->1
        out.clear(4U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(1, 3, +1, "Gf");
        out.add_branch(3, 1, -1, "H");
        return true;

    case 5:  // Two Disjoint Loops: 0->1-G1->2-G2->3-G3->4-G4->5, 2-(-H1)->1, 4-(-H2)->3
        out.clear(6U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(3, 4, +1, "G3");
        out.add_branch(4, 5, +1, "G4");
        out.add_branch(2, 1, -1, "H1");
        out.add_branch(4, 3, -1, "H2");
        return true;

    case 6:  // Concrete 3rd-order s-domain loop (ready for Bode/RLocus!)
        out.clear(4U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "10/(s+1)");
        out.add_branch(2, 3, +1, "1/(s*(s+4))");
        out.add_branch(3, 2, -1, "0.5*s");
        out.add_branch(3, 1, -1, "1");
        return true;

    case 7:  // Self-loop SFG: 0->1-G1->2-G2->3, 1->1(-L1), 3->2(-H2)
        out.clear(4U);
        out.add_branch(0, 1, +1, "1");
        out.add_branch(1, 2, +1, "G1");
        out.add_branch(2, 3, +1, "G2");
        out.add_branch(1, 1, -1, "L1");
        out.add_branch(3, 2, -1, "H2");
        return true;

    default:
        return false;
    }
}

void block_solve(const BlockGraph &graph, BlockSolveResult &out) noexcept {
    out = {};
    if (graph.node_count < 2U || graph.node_count > kBlockMaxNodes ||
        graph.in_node >= graph.node_count || graph.out_node >= graph.node_count ||
        graph.branch_count == 0U) {
        out.status = BlockSolveStatus::InvalidGraph;
        return;
    }

    // Heap-allocate workspace so UI_Task (4 KiB stack on HP 39gII) stays shallow.
    SolverCtx *ctx = new (std::nothrow) SolverCtx();
    if (!ctx) {
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }

    if (!ctx->merge_edges(graph, out.merged_parallel_count)) {
        delete ctx;
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }

    ctx->node_count = graph.node_count;
    ctx->in_node = graph.in_node;
    ctx->out_node = graph.out_node;
    ctx->res = &out;

    // 1. Enumerate simple forward paths from in_node to out_node.
    ctx->cur_nodes[0] = graph.in_node;
    ctx->dfs_paths(graph.in_node, static_cast<uint16_t>(1U << graph.in_node), 1U);
    if (ctx->overflow) {
        delete ctx;
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }
    if (out.path_count == 0U) {
        delete ctx;
        out.status = BlockSolveStatus::NoPath;
        copy_str(out.mason_expr, sizeof(out.mason_expr), "0");
        copy_str(out.giac_query, sizeof(out.giac_query), "0");
        return;
    }

    // 2. Enumerate all elementary directed cycles (including self-loops).
    for (uint8_t s = 0U; s < graph.node_count && !ctx->too_many_loops && !ctx->overflow; ++s) {
        ctx->cur_nodes[0] = s;
        ctx->dfs_loops(s, s, static_cast<uint16_t>(1U << s), 1U);
    }

    if (ctx->too_many_loops) {
        const bool ok = build_node_eq_query(ctx->edges, ctx->edge_count, graph.node_count,
                                            graph.in_node, graph.out_node,
                                            out.giac_query, sizeof(out.giac_query));
        delete ctx;
        if (!ok) {
            out.status = BlockSolveStatus::ExprOverflow;
            return;
        }
        copy_str(out.mason_expr, sizeof(out.mason_expr), "(I-A)^-1 node eq");
        out.status = BlockSolveStatus::NodeEqFallback;
        return;
    }
    if (ctx->overflow) {
        delete ctx;
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }

    // Record displayable non-touching loop pairs for step-by-step inspection.
    uint8_t shown = 0U;
    for (uint8_t i = 0U; i < out.loop_count; ++i) {
        for (uint8_t j = static_cast<uint8_t>(i + 1U); j < out.loop_count; ++j) {
            if ((out.loops[i].node_mask & out.loops[j].node_mask) == 0U) {
                if (shown < kBlockMaxPairsShown) {
                    out.pairs[shown++] = {i, j};
                }
            }
        }
    }

    // 3. Build characteristic determinant Delta and path cofactors Delta_k.
    if (!ctx->build_delta(0U, out.delta_expr, sizeof(out.delta_expr), true)) {
        delete ctx;
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }

    ctx->num[0] = '\0';
    for (uint8_t k = 0U; k < out.path_count; ++k) {
        MasonPath &p = out.paths[k];
        if (!ctx->build_delta(p.node_mask, p.cofactor, sizeof(p.cofactor), false)) {
            delete ctx;
            out.status = BlockSolveStatus::ExprOverflow;
            return;
        }

        // Append signed P_k * Delta_k to numerator.
        ctx->prod = {};
        if (!ctx->prod.mul(p.sign, p.mag) || !ctx->prod.mul(1, p.cofactor)) {
            delete ctx;
            out.status = BlockSolveStatus::ExprOverflow;
            return;
        }
        const char *m = ctx->prod.final_mag();
        if (k > 0U) {
            if (!append_str(ctx->num, sizeof(ctx->num), (ctx->prod.sign >= 0) ? "+" : "-")) {
                delete ctx;
                out.status = BlockSolveStatus::ExprOverflow;
                return;
            }
            const bool wrap = needs_mul_parens(m);
            if (wrap) {
                if (!append_str(ctx->num, sizeof(ctx->num), "(") ||
                    !append_str(ctx->num, sizeof(ctx->num), m) ||
                    !append_str(ctx->num, sizeof(ctx->num), ")")) {
                    delete ctx;
                    out.status = BlockSolveStatus::ExprOverflow;
                    return;
                }
            } else if (!append_str(ctx->num, sizeof(ctx->num), m)) {
                delete ctx;
                out.status = BlockSolveStatus::ExprOverflow;
                return;
            }
        } else {
            if (!format_signed_expr(ctx->prod.sign, m, ctx->num, sizeof(ctx->num))) {
                delete ctx;
                out.status = BlockSolveStatus::ExprOverflow;
                return;
            }
        }
    }

    // 4. Assemble final Mason expression and Giac normal() query.
    if (strcmp(out.delta_expr, "1") == 0) {
        copy_str(out.mason_expr, sizeof(out.mason_expr), ctx->num);
    } else {
        const bool wrap_num = needs_mul_parens(ctx->num) || has_top_level_div(ctx->num);
        const bool wrap_den = needs_mul_parens(out.delta_expr) || has_top_level_div(out.delta_expr);
        bool ok = true;
        if (wrap_num) ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), "(");
        ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), ctx->num);
        if (wrap_num) ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), ")");
        ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), "/");
        if (wrap_den) ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), "(");
        ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), out.delta_expr);
        if (wrap_den) ok = ok && append_str(out.mason_expr, sizeof(out.mason_expr), ")");
        if (!ok) {
            delete ctx;
            out.status = BlockSolveStatus::ExprOverflow;
            return;
        }
    }

    delete ctx;
    if (!append_str(out.giac_query, sizeof(out.giac_query), "normal(") ||
        !append_str(out.giac_query, sizeof(out.giac_query), out.mason_expr) ||
        !append_str(out.giac_query, sizeof(out.giac_query), ")")) {
        out.status = BlockSolveStatus::ExprOverflow;
        return;
    }

    out.status = BlockSolveStatus::Ok;
}

}  // namespace flint::ee
