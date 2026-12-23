#include <cassert>

#include "turbo_governor.hpp"

using flint::power::boot_battery_sag;
using flint::power::GovernorInput;
using flint::power::GovernorMode;
using flint::power::kOppTable;
using flint::power::PerfTier;
using flint::power::select_vddd_supply_mode;
using flint::power::SupplyMode;
using flint::power::target_vddd_for;
using flint::power::TurboGovernor;

static void test_opp_table_and_vddd() {
    assert(kOppTable[0].cpu_frac == 33u && kOppTable[0].div_floor == 2u && kOppTable[0].cpu_mhz == 131u);
    assert(kOppTable[1].cpu_frac == 33u && kOppTable[1].div_floor == 1u && kOppTable[1].cpu_mhz == 262u);
    assert(kOppTable[2].cpu_frac == 27u && kOppTable[2].div_floor == 1u && kOppTable[2].cpu_mhz == 320u);

    assert(target_vddd_for(PerfTier::P1_Cruise, false) == 1200u);
    assert(target_vddd_for(PerfTier::P1_Cruise, true) == 1300u);
    assert(target_vddd_for(PerfTier::P2_Interactive, false) == 1300u);
    assert(target_vddd_for(PerfTier::P2_Interactive, true) == 1300u);
    assert(target_vddd_for(PerfTier::P3_Turbo, false) == 1450u);
    assert(target_vddd_for(PerfTier::P3_Turbo, true) == 1450u);
}

static void test_supply_mode_hysteresis() {
    // USB 5V always selects LinReg5V
    assert(select_vddd_supply_mode(true, 1500u, 1200u, SupplyMode::BattBoost) == SupplyMode::LinReg5V);
    assert(select_vddd_supply_mode(true, 0u, 1300u, SupplyMode::BattLinReg) == SupplyMode::LinReg5V);

    // Fresh 1.50 V Alkaline at 1200 mV and 1300 mV uses BattLinReg (DISABLE_FET=1)
    assert(select_vddd_supply_mode(false, 1500u, 1200u, SupplyMode::BattBoost) == SupplyMode::BattLinReg);
    assert(select_vddd_supply_mode(false, 1500u, 1300u, SupplyMode::BattBoost) == SupplyMode::BattLinReg);

    // 1.20 V NiMH at 1200 mV / 1300 mV / 1450 mV uses BattBoost
    assert(select_vddd_supply_mode(false, 1200u, 1200u, SupplyMode::BattBoost) == SupplyMode::BattBoost);
    assert(select_vddd_supply_mode(false, 1200u, 1300u, SupplyMode::BattLinReg) == SupplyMode::BattBoost);
    assert(select_vddd_supply_mode(false, 1500u, 1450u, SupplyMode::BattBoost) == SupplyMode::BattBoost);

    // Hysteresis around target + 100 mV (1300 mV for target=1200 mV): [1285, 1315]
    assert(select_vddd_supply_mode(false, 1315u, 1200u, SupplyMode::BattBoost) == SupplyMode::BattBoost);
    assert(select_vddd_supply_mode(false, 1316u, 1200u, SupplyMode::BattBoost) == SupplyMode::BattLinReg);
    assert(select_vddd_supply_mode(false, 1290u, 1200u, SupplyMode::BattLinReg) == SupplyMode::BattLinReg);
    assert(select_vddd_supply_mode(false, 1285u, 1200u, SupplyMode::BattLinReg) == SupplyMode::BattLinReg);
    assert(select_vddd_supply_mode(false, 1284u, 1200u, SupplyMode::BattLinReg) == SupplyMode::BattBoost);
}

static void test_auto_hint_lifecycle() {
    TurboGovernor gov;
    gov.init(false, 1350u, PerfTier::P1_Cruise, SupplyMode::BattLinReg);

    // Idle stays at P1 (1200 mV)
    GovernorInput in{};
    in.has_5v = false;
    in.batt_mv = 1350u;
    in.core_temp_c = 25;
    in.busy_pct = 5u;
    auto d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);
    assert(d.target_vddd_mv == 1200u);
    assert(d.supply_mode == SupplyMode::BattLinReg);

    // Interactive pulse jumps immediately to P2 (1300 mV)
    in.interactive_pulse = true;
    d = gov.evaluateFastBoost(in);
    assert(d.target_tier == PerfTier::P2_Interactive);
    assert(d.target_vddd_mv == 1300u);
    assert(d.supply_mode == SupplyMode::BattBoost);

    // After pulse expires (3 ticks) + 20 idle ticks (2.0 s), step down to P1
    in.interactive_pulse = false;
    for (int i = 0; i < 22; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P2_Interactive);
    }
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);

    // Compute hint fast-boosts straight to P3
    in.compute_refs = 1u;
    d = gov.evaluateFastBoost(in);
    assert(d.target_tier == PerfTier::P3_Turbo);
    assert(d.target_vddd_mv == 1450u);

    // Run 1 tick with compute_refs=1, then release: holds 500 ms (5 ticks),
    // then 10 idle ticks -> P2, then 20 idle ticks -> P1
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P3_Turbo);
    in.compute_refs = 0u;
    for (int i = 0; i < 14; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P3_Turbo);
    }
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P2_Interactive);
    for (int i = 0; i < 19; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P2_Interactive);
    }
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);
}

static void test_unhinted_busy_ramp() {
    TurboGovernor gov;
    gov.init(true, 1300u, PerfTier::P1_Cruise, SupplyMode::LinReg5V);

    GovernorInput in{};
    in.has_5v = true;
    in.batt_mv = 1300u;
    in.core_temp_c = 28;
    in.busy_pct = 85u;

    auto d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P2_Interactive);
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P3_Turbo);
}

static void test_battery_turbo_bucket_and_usb_unlimited() {
    TurboGovernor gov;
    gov.init(false, 1400u, PerfTier::P1_Cruise, SupplyMode::BattLinReg);

    GovernorInput in{};
    in.has_5v = false;
    in.batt_mv = 1400u;
    in.core_temp_c = 25;
    in.compute_refs = 1u;

    // Enter P3 immediately via compute hint
    auto d = gov.evaluateFastBoost(in);
    assert(d.target_tier == PerfTier::P3_Turbo);
    assert(gov.bucket() == TurboGovernor::kBucketMax);

    // 79 ticks drain 160 -> 2 (still P3); 80th tick drains 2 -> 0 and throttles to P2 immediately
    for (int i = 0; i < 79; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P3_Turbo);
    }
    d = gov.step100ms(in);
    assert(gov.bucket() == 0u && gov.turbo_throttled());
    assert(d.target_tier == PerfTier::P2_Interactive);
    assert(d.safe_ceiling == PerfTier::P2_Interactive);

    // Recharging at P2 gains +1/tick; must reach >= 40 before P3 re-enables
    for (int i = 0; i < 39; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P2_Interactive);
    }
    d = gov.step100ms(in);
    assert(gov.bucket() >= 40u && !gov.turbo_throttled());
    assert(d.target_tier == PerfTier::P3_Turbo);

    // On USB 5V, P3 runs indefinitely without draining
    in.has_5v = true;
    for (int i = 0; i < 200; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier == PerfTier::P3_Turbo);
        assert(gov.bucket() == TurboGovernor::kBucketMax);
    }
}

static void test_thermal_ceiling_hysteresis() {
    TurboGovernor gov;
    gov.init(true, 1300u, PerfTier::P3_Turbo, SupplyMode::LinReg5V);

    GovernorInput in{};
    in.has_5v = true;
    in.batt_mv = 1300u;
    in.compute_refs = 1u;

    in.core_temp_c = 56;
    auto d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P2_Interactive);
    assert(d.target_tier == PerfTier::P2_Interactive);

    in.core_temp_c = 52;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P2_Interactive);

    in.core_temp_c = 50;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P3_Turbo);
    assert(d.target_tier == PerfTier::P3_Turbo);

    in.core_temp_c = 66;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);

    in.core_temp_c = 62;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);

    in.core_temp_c = 60;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P2_Interactive);
}

static void test_brownout_lock_and_usb_recovery() {
    TurboGovernor gov;
    gov.init(false, 1350u, PerfTier::P3_Turbo, SupplyMode::BattBoost);

    GovernorInput in{};
    in.has_5v = false;
    in.batt_mv = 1350u;
    in.core_temp_c = 25;
    in.compute_refs = 1u;
    in.bo_occurred = true;
    in.bo_cooldown_active = true;

    auto d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P2_Interactive);
    assert(d.target_tier == PerfTier::P2_Interactive);
    assert(gov.bo_locked_on_batt());
    assert(gov.bucket() == 0u);

    // Even after cooldown clears on battery, P3 remains locked out
    in.bo_occurred = false;
    in.bo_cooldown_active = false;
    for (int i = 0; i < 60; ++i) {
        d = gov.step100ms(in);
        assert(d.target_tier <= PerfTier::P2_Interactive);
    }

    // Reconnecting USB 5V clears the brownout lock
    in.has_5v = true;
    d = gov.step100ms(in);
    assert(!gov.bo_locked_on_batt());
    assert(d.target_tier == PerfTier::P3_Turbo);
}

static void test_eco_and_max_modes() {
    TurboGovernor gov(GovernorMode::Eco);
    gov.init(false, 1450u, PerfTier::P1_Cruise, SupplyMode::BattLinReg);

    GovernorInput in{};
    in.has_5v = false;
    in.batt_mv = 1450u;
    in.core_temp_c = 25;
    in.compute_refs = 1u;

    auto d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);
    assert(d.target_vddd_mv == 1200u);

    in.has_5v = true;
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);
    assert(d.target_vddd_mv == 1300u);

    gov.set_mode(GovernorMode::Max);
    d = gov.evaluateFastBoost(in);
    assert(d.target_tier == PerfTier::P3_Turbo);
    assert(d.target_vddd_mv == 1450u);

    // Max still obeys thermal ceiling
    in.core_temp_c = 70;
    d = gov.step100ms(in);
    assert(d.target_tier == PerfTier::P1_Cruise);
}

static void test_usb_charging_caps_to_p1() {
    TurboGovernor gov(GovernorMode::Max);
    gov.init(true, 1300u, PerfTier::P1_Cruise, SupplyMode::LinReg5V);

    GovernorInput in{};
    in.has_5v = true;
    in.batt_mv = 1300u;
    in.core_temp_c = 25;
    in.compute_refs = 1u;
    in.charging = false;

    auto d = gov.evaluateFastBoost(in);
    assert(d.target_tier == PerfTier::P3_Turbo);

    in.charging = true;
    d = gov.evaluateFastBoost(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);

    gov.set_mode(GovernorMode::Auto);
    d = gov.evaluateFastBoost(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);

    in.charging = false;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P3_Turbo);
    assert(d.target_tier == PerfTier::P3_Turbo);
}

static void test_boot_battery_sag_and_cap() {
    // Sag detector: >=64 mV drop under a >=400 mV load reading.
    assert(!boot_battery_sag(1264u, 1201u));
    assert(boot_battery_sag(1264u, 1200u));
    assert(!boot_battery_sag(1264u, 0u));

    // Fresh Max governor on battery honours the latched boot cap.
    TurboGovernor gov(GovernorMode::Max);
    gov.init(false, 1300u, PerfTier::P1_Cruise, SupplyMode::BattLinReg);
    GovernorInput in{};
    in.has_5v = false;
    in.batt_mv = 1300u;
    in.core_temp_c = 25;
    in.compute_refs = 1u;
    in.boot_battery_cap = PerfTier::P1_Cruise;
    auto d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P1_Cruise);
    assert(d.target_tier == PerfTier::P1_Cruise);

    // Valid USB (not charging) lifts the boot cap entirely.
    in.has_5v = true;
    in.charging = false;
    d = gov.step100ms(in);
    assert(d.safe_ceiling == PerfTier::P3_Turbo);
}

int main() {
    test_opp_table_and_vddd();
    test_supply_mode_hysteresis();
    test_auto_hint_lifecycle();
    test_unhinted_busy_ramp();
    test_battery_turbo_bucket_and_usb_unlimited();
    test_thermal_ceiling_hysteresis();
    test_brownout_lock_and_usb_recovery();
    test_eco_and_max_modes();
    test_usb_charging_caps_to_p1();
    test_boot_battery_sag_and_cap();
    return 0;
}
