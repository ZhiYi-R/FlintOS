/**
 * @file Core/apps/ref/RefState.hpp
 * @brief Standalone Engineering Reference App (Base/Bit, IEEE-754/UART, dB/RF/Units, Constants).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "RefMath.hpp"
#include "ui/FormState.hpp"

namespace flint::ref {

enum class RefTab : uint8_t {
    Base   = 0,  // DEC/HEX/OCT/BIN + bit ops (8..64 bit)
    Ieee   = 1,  // IEEE-754 FP32 codec & UART/Timer divider
    DbUnit = 2,  // dBm/W/Vrms/Vpp, Freq/Wavelength, dB gain, Temp/Angle
    Const  = 3,  // EE & Physics constants table
    Count  = 4,
};

enum class RefExit : uint8_t {
    Running = 0,
    Home,
    Handoff,
    Shutdown,
};

enum class DbTool : uint8_t {
    RfPower = 0,  // dBm + Z0 -> mW, Vrms, Vpp, dBuV
    Wave    = 1,  // f + eps_r -> lambda, lam/2, lam/4, vp
    DbGain  = 2,  // ratio -> 20log10(Av), 10log10(Ap) & inv dB
    Temp    = 3,  // C -> K, F; deg -> rad; eV -> J
    Count   = 4,
};

struct RefState {
    RefTab tab = RefTab::Base;
    RefExit exit_state = RefExit::Running;
    bool tab_picker_open = false;
    uint8_t tab_picker_sel = 0U;
    bool chinese = false;
    bool dirty = true;

    // --- Tab 0: Base & Bit Ops ---
    BitWidth b_width = BitWidth::U32;
    BitOp b_op = BitOp::And;
    flint::ui::FormState<2, 24> b_form{};  // A, B
    bool b_valid = false;
    uint64_t b_res_u = 0U;
    int64_t b_res_s = 0;

    // --- Tab 1: IEEE-754 & UART/Timer Divider ---
    bool i_uart_mode = false;
    flint::ui::FormState<1, 24> i_fp_form{};
    bool i_fp_valid = false;
    Ieee32Info i_fp_info{};
    flint::ui::FormState<3, 20> i_uart_form{};  // F_clk, Target, Oversample
    bool i_uart_valid = false;
    uint32_t i_uart_div = 1U;
    double i_uart_actual = 0.0;
    double i_uart_err_pct = 0.0;

    // --- Tab 2: dB / RF / Unit Converter ---
    DbTool u_tool = DbTool::RfPower;
    flint::ui::FormState<2, 20> u_form{};
    bool u_valid = false;
    double u_v0 = 0.0, u_v1 = 0.0, u_v2 = 0.0, u_v3 = 0.0;
    char u_calc_export[48]{};

    // --- Tab 3: Constants ---
    int c_sel = 0;
    int c_scroll = 0;

    void init(bool zh) noexcept;
    void open_tab(RefTab next_tab) noexcept;

    void base_recompute() noexcept;
    bool base_send_to_calc() noexcept;

    void ieee_recompute() noexcept;
    bool ieee_send_to_calc() noexcept;

    void db_select_tool(DbTool t) noexcept;
    void db_recompute() noexcept;
    bool db_send_to_calc() noexcept;

    bool const_send_to_calc() noexcept;

    static const char *tab_label(RefTab t, bool zh) noexcept;
    static const char *width_label(BitWidth w) noexcept;
    static const char *bitop_label(BitOp op) noexcept;
    static const char *db_tool_label(DbTool t, bool zh) noexcept;
};

}  // namespace flint::ref
