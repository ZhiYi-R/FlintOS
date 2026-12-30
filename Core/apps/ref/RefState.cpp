/**
 * @file Core/apps/ref/RefState.cpp
 * @brief Zero-CAS Engineering Reference App state machine implementation.
 */

#include "RefState.hpp"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "CircuitPhasor.hpp"
#include "services/AppHandoff.hpp"

namespace flint::ref {

namespace {
using flint::ee::parse_eng_double;
static constexpr double kC0 = 299792458.0;
}  // namespace

void RefState::init(bool zh) noexcept {
    chinese = zh;
    tab = RefTab::Base;
    exit_state = RefExit::Running;
    tab_picker_open = false;
    tab_picker_sel = 0U;
    dirty = true;

    // Tab 0: Base/Bit defaults
    b_width = BitWidth::U32;
    b_op = BitOp::PassA;
    b_form.reset(2U);
    b_form.set_field(0U, "0xCAFE");
    b_form.set_field(1U, "0x00FF");
    base_recompute();

    // Tab 1: IEEE-754 & UART defaults
    i_uart_mode = false;
    i_fp_form.reset(1U);
    i_fp_form.set_field(0U, "-3.14159");
    i_uart_form.reset(3U);
    i_uart_form.set_field(0U, "72M");
    i_uart_form.set_field(1U, "115200");
    i_uart_form.set_field(2U, "16");
    ieee_recompute();

    // Tab 2: RF/dB defaults
    db_select_tool(DbTool::RfPower);

    // Tab 3: Constants
    c_sel = 0;
    c_scroll = 0;
}

void RefState::open_tab(RefTab next_tab) noexcept {
    tab_picker_open = false;
    tab = next_tab;
    tab_picker_sel = static_cast<uint8_t>(next_tab);
    dirty = true;
}

void RefState::base_recompute() noexcept {
    uint64_t a = 0U, b = 0U;
    b_valid = parse_int64(b_form.field(0U), a);
    if (!b_valid) return;
    if (b_op != BitOp::PassA && b_op != BitOp::NotA) {
        if (!parse_int64(b_form.field(1U), b)) {
            b_valid = false;
            return;
        }
    }
    b_res_u = eval_bit_op(a, b, b_op, b_width);
    b_res_s = sign_extend(b_res_u, b_width);
}

bool RefState::base_send_to_calc() noexcept {
    if (!b_valid) return false;
    char buf[32];
    if (width_signed(b_width)) snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(b_res_s));
    else                       snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(b_res_u));
    flint::services::handoff::send_calc_expr(buf);
    exit_state = RefExit::Handoff;
    return true;
}

void RefState::ieee_recompute() noexcept {
    if (!i_uart_mode) {
        i_fp_valid = false;
        const char *s = i_fp_form.field(0U);
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            uint64_t bits = 0U;
            if (parse_int64(s, bits)) {
                i_fp_info = decode_ieee32_bits(static_cast<uint32_t>(bits));
                i_fp_valid = true;
            }
        } else {
            double v = 0.0;
            if (parse_eng_double(s, v)) {
                i_fp_info = encode_ieee32_val(static_cast<float>(v));
                i_fp_valid = true;
            }
        }
    } else {
        i_uart_valid = false;
        double fclk = 0.0, target = 0.0, ovs = 1.0;
        if (parse_eng_double(i_uart_form.field(0U), fclk) &&
            parse_eng_double(i_uart_form.field(1U), target) &&
            parse_eng_double(i_uart_form.field(2U), ovs) &&
            fclk > 0.0 && target > 0.0 && ovs > 0.0) {
            const double exact = fclk / (target * ovs);
            double r = floor(exact + 0.5);
            if (r < 1.0) r = 1.0;
            if (r > 4294967295.0) r = 4294967295.0;
            i_uart_div = static_cast<uint32_t>(r);
            i_uart_actual = fclk / (static_cast<double>(i_uart_div) * ovs);
            i_uart_err_pct = ((i_uart_actual - target) / target) * 100.0;
            i_uart_valid = true;
        }
    }
}

bool RefState::ieee_send_to_calc() noexcept {
    char buf[48]{};
    if (!i_uart_mode && i_fp_valid) {
        snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(i_fp_info.val));
    } else if (i_uart_mode && i_uart_valid) {
        snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(i_uart_div));
    } else {
        return false;
    }
    flint::services::handoff::send_calc_expr(buf);
    exit_state = RefExit::Handoff;
    return true;
}

void RefState::db_select_tool(DbTool t) noexcept {
    u_tool = t;
    u_form.reset(2U);
    if (t == DbTool::RfPower) {
        u_form.set_field(0U, "0");    // dBm
        u_form.set_field(1U, "50");   // Z0 Ohm
    } else if (t == DbTool::Wave) {
        u_form.set_field(0U, "2.4G"); // freq Hz
        u_form.set_field(1U, "1");    // eps_r
    } else if (t == DbTool::DbGain) {
        u_form.set_field(0U, "10");   // linear ratio
        u_form.set_field(1U, "20");   // dB value
    } else {
        u_form.set_field(0U, "25");   // deg C
        u_form.set_field(1U, "45");   // angle deg
    }
    u_form.set_focus(0U);
    db_recompute();
    dirty = true;
}

void RefState::db_recompute() noexcept {
    u_valid = false;
    u_calc_export[0] = '\0';
    double a = 0.0, b = 0.0;
    if (!parse_eng_double(u_form.field(0U), a) || !parse_eng_double(u_form.field(1U), b)) return;

    if (u_tool == DbTool::RfPower) {
        if (!(b > 0.0)) return;
        const double p_w = pow(10.0, (a - 30.0) / 10.0);
        const double vrms = sqrt(p_w * b);
        const double vpp = 2.0 * sqrt(2.0) * vrms;
        const double dbuv = 20.0 * log10(vrms * 1e6);
        u_v0 = p_w;
        u_v1 = vrms;
        u_v2 = vpp;
        u_v3 = dbuv;
        u_valid = isfinite(vrms);
        snprintf(u_calc_export, sizeof(u_calc_export), "%.6g", vrms);
    } else if (u_tool == DbTool::Wave) {
        if (!(a > 0.0 && b > 0.0)) return;
        const double vp = kC0 / sqrt(b);
        const double lam = vp / a;
        u_v0 = lam;
        u_v1 = 0.5 * lam;
        u_v2 = 0.25 * lam;
        u_v3 = vp;
        u_valid = isfinite(lam);
        snprintf(u_calc_export, sizeof(u_calc_export), "%.6g", lam);
    } else if (u_tool == DbTool::DbGain) {
        if (!(a > 0.0)) return;
        u_v0 = 20.0 * log10(a);       // Av -> dB
        u_v1 = 10.0 * log10(a);       // Ap -> dB
        u_v2 = pow(10.0, b / 20.0);   // dB -> Av
        u_v3 = pow(10.0, b / 10.0);   // dB -> Ap
        u_valid = isfinite(u_v0) && isfinite(u_v2);
        snprintf(u_calc_export, sizeof(u_calc_export), "%.6g", u_v0);
    } else {
        u_v0 = a + 273.15;                 // K
        u_v1 = a * 9.0 / 5.0 + 32.0;       // F
        u_v2 = b * (3.14159265358979323846 / 180.0);  // rad
        u_v3 = b * (180.0 / 3.14159265358979323846);  // deg
        u_valid = true;
        snprintf(u_calc_export, sizeof(u_calc_export), "%.6g", u_v0);
    }
}

bool RefState::db_send_to_calc() noexcept {
    if (!u_valid || u_calc_export[0] == '\0') return false;
    flint::services::handoff::send_calc_expr(u_calc_export);
    exit_state = RefExit::Handoff;
    return true;
}

bool RefState::const_send_to_calc() noexcept {
    if (c_sel < 0 || c_sel >= ee_const_count()) return false;
    flint::services::handoff::send_calc_expr(kEeConsts[c_sel].val_str);
    exit_state = RefExit::Handoff;
    return true;
}

const char *RefState::tab_label(RefTab t, bool zh) noexcept {
    switch (t) {
    case RefTab::Base:   return zh ? "进制" : "Base";
    case RefTab::Ieee:   return "FP32";
    case RefTab::DbUnit: return "dB/RF";
    case RefTab::Const:  return zh ? "常数" : "Const";
    default:             return "";
    }
}

const char *RefState::width_label(BitWidth w) noexcept {
    static constexpr const char *kW[8] = {"U8", "S8", "U16", "S16", "U32", "S32", "U64", "S64"};
    return kW[static_cast<uint8_t>(w) & 7U];
}

const char *RefState::bitop_label(BitOp op) noexcept {
    static constexpr const char *kOp[11] = {
        "A", "AND", "OR", "XOR", "NOT", "<<", ">>", "ROL", "ROR", "ADD", "SUB"
    };
    const uint8_t i = static_cast<uint8_t>(op);
    return (i < 11U) ? kOp[i] : "A";
}

const char *RefState::db_tool_label(DbTool t, bool zh) noexcept {
    switch (t) {
    case DbTool::RfPower: return zh ? "dBm/功率/电压" : "dBm/W/Vrms";
    case DbTool::Wave:    return zh ? "频率/波长" : "Freq/Lambda";
    case DbTool::DbGain:  return zh ? "dB 增益互转" : "dB Gain";
    case DbTool::Temp:    return zh ? "温度/角度" : "Temp/Angle";
    default:              return "";
    }
}

}  // namespace flint::ref
