/**
 * @file Core/services/AppHandoff.hpp
 * @brief Lightweight single-slot cross-app handoff mailbox.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint::services::handoff {

enum class AppId : uint8_t {
    None = 0,
    Calc,
    Surface3D,
    Ee,
    Solver,
    Matrix,
    Prob,
    Ref,
};

enum class PayloadKind : uint8_t {
    None = 0,
    InsertCalcExpr,
    OpenEeSysPlot,
    OpenEeBlock,
    OpenMatrixSlot,
};

struct Handoff {
    AppId target = AppId::None;
    PayloadKind kind = PayloadKind::None;
    uint8_t slot = 0U;
    char text[256]{};
};

void set(const Handoff &h) noexcept;
void send_calc_expr(const char *expr) noexcept;
void send_ee_sysplot(const char *tf_expr) noexcept;
bool take(AppId expected_target, Handoff &out) noexcept;
AppId peek_target() noexcept;
void clear() noexcept;

}  // namespace flint::services::handoff
