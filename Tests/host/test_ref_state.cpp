/**
 * @file Tests/host/test_ref_state.cpp
 * @brief Unit tests for standalone Ref App (Base/Bit, IEEE-754/UART, dB/RF, Constants).
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "RefState.hpp"
#include "services/AppHandoff.hpp"

using namespace flint::ref;

static bool approx(double a, double b, double tol = 1e-3) {
    return fabs(a - b) <= tol;
}

static void test_base_and_bit_ops() {
    RefState st;
    st.init(false);
    // Default U32 PassA 0xCAFE = 51966
    assert(st.b_valid);
    assert(st.b_res_u == 0xCAFEU);

    // U8 AND: 0xCA & 0x0F = 0x0A
    st.b_width = BitWidth::U8;
    st.b_op = BitOp::And;
    st.b_form.set_field(0U, "0xCA");
    st.b_form.set_field(1U, "0x0F");
    st.base_recompute();
    assert(st.b_valid && st.b_res_u == 0x0AU);

    // S8 arithmetic right shift: 0x80 (-128) >> 1 = 0xC0 (-64)
    st.b_width = BitWidth::S8;
    st.b_op = BitOp::Shr;
    st.b_form.set_field(0U, "0b1000_0000");
    st.b_form.set_field(1U, "1");
    st.base_recompute();
    assert(st.b_valid && st.b_res_u == 0xC0U && st.b_res_s == -64);

    // U8 ROL: 0x81 rol 1 = 0x03
    st.b_width = BitWidth::U8;
    st.b_op = BitOp::Rol;
    st.b_form.set_field(0U, "0x81");
    st.b_form.set_field(1U, "1");
    st.base_recompute();
    assert(st.b_valid && st.b_res_u == 0x03U);

    // U8 ROR: 0x81 ror 1 = 0xC0
    st.b_op = BitOp::Ror;
    st.base_recompute();
    assert(st.b_valid && st.b_res_u == 0xC0U);

    // S64 negative decimal
    st.b_width = BitWidth::S64;
    st.b_op = BitOp::PassA;
    st.b_form.set_field(0U, "-42");
    st.base_recompute();
    assert(st.b_valid && st.b_res_s == -42);

    flint::services::handoff::clear();
    assert(st.base_send_to_calc());
    flint::services::handoff::Handoff p{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Calc, p));
    assert(strcmp(p.text, "-42") == 0);
}

static void test_ieee754_and_uart() {
    RefState st;
    st.init(false);

    // Default -3.14159 -> sign=1, exp_raw=128 (exp=+1)
    assert(st.i_fp_valid);
    assert(st.i_fp_info.sign == 1U);
    assert(st.i_fp_info.exp_raw == 128U);
    assert(st.i_fp_info.exp_unbiased == 1);

    // Decode hex 0x3F800000 -> +1.0
    st.i_fp_form.set_field(0U, "0x3F800000");
    st.ieee_recompute();
    assert(st.i_fp_valid);
    assert(approx(static_cast<double>(st.i_fp_info.val), 1.0, 1e-6));
    assert(strcmp(st.i_fp_info.cls, "Normal") == 0);

    // Decode NaN / Inf
    st.i_fp_form.set_field(0U, "0x7F800000");
    st.ieee_recompute();
    assert(strcmp(st.i_fp_info.cls, "Inf") == 0);

    // UART divider: 72MHz / (115200 * 16) = 39.0625 -> div=39, err ~= +0.160%
    st.i_uart_mode = true;
    st.ieee_recompute();
    assert(st.i_uart_valid);
    assert(st.i_uart_div == 39U);
    assert(fabs(st.i_uart_err_pct) < 0.2);
}

static void test_rf_db_and_constants() {
    RefState st;
    st.init(false);

    // 0 dBm into 50 Ohm -> 1 mW, Vrms = sqrt(0.05) = 0.223607 V, dBuV = 106.99
    st.db_select_tool(DbTool::RfPower);
    assert(st.u_valid);
    assert(approx(st.u_v0, 1e-3, 1e-6));
    assert(approx(st.u_v1, 0.223607, 1e-4));
    assert(approx(st.u_v3, 106.99, 0.05));

    // 2.4 GHz in free space -> lambda ~= 0.12491 m
    st.db_select_tool(DbTool::Wave);
    assert(st.u_valid);
    assert(approx(st.u_v0, 0.124914, 1e-4));
    assert(approx(st.u_v2, 0.031228, 1e-4));

    // dB gain: 10x -> +20 dB (Av), +10 dB (Ap); 20 dB -> 10x (Av), 100x (Ap)
    st.db_select_tool(DbTool::DbGain);
    assert(st.u_valid);
    assert(approx(st.u_v0, 20.0, 1e-5));
    assert(approx(st.u_v1, 10.0, 1e-5));
    assert(approx(st.u_v2, 10.0, 1e-5));
    assert(approx(st.u_v3, 100.0, 1e-4));

    // Constants -> Calc handoff
    assert(ee_const_count() == 16);
    st.c_sel = 0;  // c = 2.99792458e8
    flint::services::handoff::clear();
    assert(st.const_send_to_calc());
    flint::services::handoff::Handoff p{};
    assert(flint::services::handoff::take(flint::services::handoff::AppId::Calc, p));
    assert(strcmp(p.text, "2.99792458e8") == 0);
}

int main() {
    test_base_and_bit_ops();
    test_ieee754_and_uart();
    test_rf_db_and_constants();
    printf("test_ref_state: all checks passed\n");
    return 0;
}
