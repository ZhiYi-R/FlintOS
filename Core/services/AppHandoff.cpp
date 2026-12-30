/**
 * @file Core/services/AppHandoff.cpp
 * @brief Single-slot cross-app handoff mailbox implementation (~260 B static BSS).
 */

#include "services/AppHandoff.hpp"

#include <string.h>

namespace flint::services::handoff {
namespace {

Handoff g_handoff{};

void copy_text(char *dst, size_t cap, const char *src) noexcept {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    const size_t n = strnlen(src, cap - 1U);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

}  // namespace

void set(const Handoff &h) noexcept {
    g_handoff = h;
    g_handoff.text[sizeof(g_handoff.text) - 1U] = '\0';
}

void send_calc_expr(const char *expr) noexcept {
    Handoff h{};
    h.target = AppId::Calc;
    h.kind = PayloadKind::InsertCalcExpr;
    copy_text(h.text, sizeof(h.text), expr);
    set(h);
}

void send_ee_sysplot(const char *tf_expr) noexcept {
    Handoff h{};
    h.target = AppId::Ee;
    h.kind = PayloadKind::OpenEeSysPlot;
    copy_text(h.text, sizeof(h.text), tf_expr);
    set(h);
}

bool take(AppId expected_target, Handoff &out) noexcept {
    if (g_handoff.target == AppId::None || g_handoff.target != expected_target) {
        return false;
    }
    out = g_handoff;
    clear();
    return true;
}

AppId peek_target() noexcept {
    return g_handoff.target;
}

void clear() noexcept {
    g_handoff = {};
}

}  // namespace flint::services::handoff
