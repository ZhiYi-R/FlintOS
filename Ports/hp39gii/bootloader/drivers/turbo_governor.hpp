/**
 * @file Ports/hp39gii/bootloader/drivers/turbo_governor.hpp
 * @brief STMP3770 Turbo DVFS governor.
 *
 * Operating points strictly respect STMP3770datasheet.pdf Tables 2-6 (p. 43-45),
 * Table 1100 (p. 847), Table 1111 (p. 866-867), and Table 1129 (p. 878-879):
 *   - P1 Cruise:      CPUFRAC=33, DIV=2 -> 131 MHz / 65 MHz HCLK, 1200 mV batt / 1300 mV USB
 *   - P2 Interactive: CPUFRAC=33, DIV=1 -> 262 MHz / 131 MHz HCLK, 1300 mV
 *   - P3 Turbo:       CPUFRAC=27, DIV=1 -> 320 MHz / 160 MHz HCLK, 1450 mV
 */
#pragma once

#include <array>
#include <cstdint>

namespace flint::power {

enum class PerfTier : uint8_t {
    P1_Cruise = 0,
    P2_Interactive = 1,
    P3_Turbo = 2,
};

enum class GovernorMode : uint8_t {
    Max = 0,   // ' ' -> hold safe_ceiling (still obeys battery/thermal/BO walls & WFI)
    Auto = 1,  // 'S' -> dynamic Turbo boost with hint + busy% + hysteresis
    Eco = 2,   // 'L' -> lock P1 Cruise (1200 mV batt / 1300 mV USB)
};

enum class SupplyMode : uint8_t {
    LinReg5V = 0,   // USB 5V linear regulator (ENABLE_DCDC=0, DISABLE_FET=1)
    BattBoost = 1,  // Mode 1 battery DC-DC boost (DISABLE_FET=0, LINREG_FROM_BATT=0)
    BattLinReg = 2, // Mode 1 battery linear drop when BATT > VDDD+100mV (DISABLE_FET=1, LINREG_FROM_BATT=1)
};

struct OppPoint {
    uint8_t cpu_frac;
    uint8_t div_floor;
    uint16_t cpu_mhz;
    uint16_t hclk_mhz;
    uint16_t batt_vddd_mv;
    uint16_t usb_vddd_mv;
    uint8_t bo_offset;
};

inline constexpr std::array<OppPoint, 3> kOppTable{{
    // P1 Cruise: 480 * 18 / (33 * 2) = 130.91 MHz (HCLK 65.45 MHz)
    {33u, 2u, 131u, 65u, 1200u, 1300u, 4u},
    // P2 Interactive: 480 * 18 / (33 * 1) = 261.82 MHz (HCLK 130.91 MHz)
    {33u, 1u, 262u, 131u, 1300u, 1300u, 4u},
    // P3 Turbo: 480 * 18 / (27 * 1) = 320.00 MHz (HCLK 160.00 MHz)
    {27u, 1u, 320u, 160u, 1450u, 1450u, 4u},
}};

// Compile-time STMP3770 datasheet safety invariants
static_assert(kOppTable[0].batt_vddd_mv <= 1450u && kOppTable[0].usb_vddd_mv <= 1450u);
static_assert(kOppTable[1].batt_vddd_mv <= 1450u && kOppTable[1].usb_vddd_mv <= 1450u);
static_assert(kOppTable[2].batt_vddd_mv <= 1450u && kOppTable[2].usb_vddd_mv <= 1450u);
static_assert(kOppTable[0].usb_vddd_mv >= 1300u && kOppTable[1].usb_vddd_mv >= 1300u &&
              kOppTable[2].usb_vddd_mv >= 1300u);
static_assert(kOppTable[0].cpu_frac >= 18u && kOppTable[0].cpu_frac <= 35u);
static_assert(kOppTable[1].cpu_frac >= 18u && kOppTable[1].cpu_frac <= 35u);
static_assert(kOppTable[2].cpu_frac >= 18u && kOppTable[2].cpu_frac <= 35u);
static_assert(kOppTable[0].cpu_frac == kOppTable[1].cpu_frac,
              "P1 and P2 share CPUFRAC=33 so P1<->P2 is a glitchless DIV_CPU toggle");
static_assert((480u * 18u) / (kOppTable[0].cpu_frac * kOppTable[0].div_floor) <= 205u);
static_assert((480u * 18u) / (kOppTable[1].cpu_frac * kOppTable[1].div_floor) <= 261u);
static_assert((480u * 18u) / (kOppTable[2].cpu_frac * kOppTable[2].div_floor) <= 320u);
static_assert(kOppTable[0].hclk_mhz <= 144u && kOppTable[1].hclk_mhz <= 196u &&
              kOppTable[2].hclk_mhz <= 205u);
static_assert(kOppTable[0].bo_offset == 4u && kOppTable[1].bo_offset == 4u &&
              kOppTable[2].bo_offset == 4u);

inline constexpr const OppPoint &opp_for(PerfTier tier) noexcept {
    const auto idx = static_cast<uint8_t>(tier);
    return kOppTable[(idx < kOppTable.size()) ? idx : 0u];
}

inline constexpr uint16_t target_vddd_for(PerfTier tier, bool has_5v) noexcept {
    const OppPoint &opp = opp_for(tier);
    return has_5v ? opp.usb_vddd_mv : opp.batt_vddd_mv;
}

inline constexpr PerfTier min_tier(PerfTier a, PerfTier b) noexcept {
    return (static_cast<uint8_t>(a) < static_cast<uint8_t>(b)) ? a : b;
}

// Early-boot battery sag detector: a loaded rail >=64 mV below open-circuit
// voltage indicates high battery ESR (aging cell / poor contact).
inline constexpr bool boot_battery_sag(uint32_t ocv, uint32_t load) noexcept {
    return load >= 400u && ocv >= load && ocv - load >= 64u;
}

/**
 * Select STMP3770 Mode 1 VDDD supply topology (Table 1111, p. 866-867).
 * With ±15 mV hysteresis around (target_vddd_mv + 100 mV):
 *   - On USB 5V: LinReg5V
 *   - On battery with BATT > target + 115 mV (or >= target + 85 mV if already BattLinReg): BattLinReg
 *   - Otherwise: BattBoost
 */
inline constexpr SupplyMode select_vddd_supply_mode(bool has_5v, uint32_t batt_mv,
                                                    uint32_t target_vddd_mv,
                                                    SupplyMode prev) noexcept {
    if (has_5v) {
        return SupplyMode::LinReg5V;
    }
    if (batt_mv < 400u) {
        return SupplyMode::BattBoost;
    }
    if (batt_mv > target_vddd_mv + 115u) {
        return SupplyMode::BattLinReg;
    }
    if (prev == SupplyMode::BattLinReg && batt_mv >= target_vddd_mv + 85u) {
        return SupplyMode::BattLinReg;
    }
    return SupplyMode::BattBoost;
}

struct GovernorInput {
    bool has_5v = false;
    bool charging = false;
    uint32_t batt_mv = 1200u;
    int32_t core_temp_c = 25;
    uint8_t busy_pct = 0u;
    uint32_t compute_refs = 0u;
    bool interactive_pulse = false;
    bool bo_occurred = false;
    bool bo_cooldown_active = false;
    PerfTier boot_battery_cap = PerfTier::P3_Turbo;
};

struct GovernorDecision {
    PerfTier target_tier = PerfTier::P1_Cruise;
    PerfTier safe_ceiling = PerfTier::P2_Interactive;
    uint16_t target_vddd_mv = 1200u;
    SupplyMode supply_mode = SupplyMode::BattBoost;
};

class TurboGovernor {
public:
    static constexpr uint32_t kBattPresentMinMv = 400u;
    static constexpr uint32_t kBattInitHighMv = 1220u;
    static constexpr uint32_t kBattInitMidMv = 1080u;
    static constexpr uint32_t kBattDownMidMv = 1180u;
    static constexpr uint32_t kBattDownLowMv = 1050u;
    static constexpr uint32_t kBattUpMidMv = 1130u;
    static constexpr uint32_t kBattUpHighMv = 1260u;

    static constexpr int32_t kTempHighCapC = 55;
    static constexpr int32_t kTempHighRecC = 50;
    static constexpr int32_t kTempCritCapC = 65;
    static constexpr int32_t kTempCritRecC = 60;

    static constexpr uint16_t kBucketMax = 160u;       // 8.0 s at -2/tick while P3 on battery
    static constexpr uint16_t kBucketReenable = 40u;   // 2.0 s hysteresis before re-enabling P3
    static constexpr uint8_t kBucketDrainP3 = 2u;
    static constexpr uint8_t kBucketGainP2 = 1u;
    static constexpr uint8_t kBucketGainP1 = 2u;

    static constexpr uint8_t kInteractiveHoldTicks = 3u;  // 300 ms
    static constexpr uint8_t kPostComputeHoldTicks = 5u;  // 500 ms
    static constexpr uint8_t kDownP3ToP2Ticks = 10u;      // 1.0 s idle
    static constexpr uint8_t kDownP2ToP1Ticks = 20u;      // 2.0 s idle
    static constexpr uint8_t kVdddDownCooldownTicks = 5u; // 500 ms min between downward VDDD steps

    static constexpr PerfTier initial_batt_tier(bool has_5v, uint32_t batt_mv) noexcept {
        if (has_5v || batt_mv >= kBattInitHighMv) {
            return PerfTier::P3_Turbo;
        }
        if (batt_mv >= kBattInitMidMv || batt_mv < kBattPresentMinMv) {
            return PerfTier::P2_Interactive;
        }
        return PerfTier::P1_Cruise;
    }

    constexpr explicit TurboGovernor(GovernorMode mode = GovernorMode::Auto,
                                     PerfTier initial_tier = PerfTier::P1_Cruise,
                                     SupplyMode initial_supply = SupplyMode::BattBoost) noexcept
        : mode_(mode),
          active_tier_(initial_tier),
          batt_cap_(initial_tier),
          safe_ceiling_(initial_tier),
          supply_mode_(initial_supply) {}

    constexpr void init(bool has_5v, uint32_t batt_mv, PerfTier applied_tier,
                        SupplyMode applied_supply) noexcept {
        batt_cap_ = initial_batt_tier(has_5v, batt_mv);
        thermal_cap_ = PerfTier::P3_Turbo;
        bucket_ = kBucketMax;
        turbo_throttled_ = false;
        bo_locked_on_batt_ = false;
        active_tier_ = applied_tier;
        safe_ceiling_ = batt_cap_;
        supply_mode_ = applied_supply;
        interactive_hold_ = 0u;
        post_compute_hold_ = 0u;
        up_busy_ = 0u;
        down_idle_ = 0u;
        vddd_down_cooldown_ = 0u;
    }

    constexpr GovernorMode mode() const noexcept { return mode_; }
    constexpr void set_mode(GovernorMode mode) noexcept { mode_ = mode; }

    constexpr PerfTier active_tier() const noexcept { return active_tier_; }
    constexpr PerfTier safe_ceiling() const noexcept { return safe_ceiling_; }
    constexpr SupplyMode supply_mode() const noexcept { return supply_mode_; }
    constexpr uint16_t bucket() const noexcept { return bucket_; }
    constexpr bool turbo_throttled() const noexcept { return turbo_throttled_; }
    constexpr bool bo_locked_on_batt() const noexcept { return bo_locked_on_batt_; }

    constexpr void sync_applied_tier(PerfTier applied_tier, SupplyMode applied_supply) noexcept {
        active_tier_ = applied_tier;
        supply_mode_ = applied_supply;
    }

    constexpr GovernorDecision step100ms(const GovernorInput &in) noexcept {
        update_safe_ceiling(in, /*advance_bucket=*/true);

        if (vddd_down_cooldown_ > 0u) {
            vddd_down_cooldown_--;
        }

        // Consume hold tokens after capturing whether they keep this tick active.
        bool interactive_held = false;
        if (in.interactive_pulse) {
            interactive_hold_ = kInteractiveHoldTicks;
            interactive_held = true;
        } else if (interactive_hold_ > 0u) {
            interactive_held = true;
            interactive_hold_--;
        }

        PerfTier desired = active_tier_;

        if (mode_ == GovernorMode::Eco) {
            desired = PerfTier::P1_Cruise;
            up_busy_ = 0u;
            down_idle_ = 0u;
            post_compute_hold_ = 0u;
        } else if (mode_ == GovernorMode::Max) {
            desired = safe_ceiling_;
            up_busy_ = 0u;
            down_idle_ = 0u;
            post_compute_hold_ = 0u;
        } else {
            // Auto (Turbo) mode
            if (in.compute_refs > 0u) {
                desired = PerfTier::P3_Turbo;
                post_compute_hold_ = kPostComputeHoldTicks;
                down_idle_ = 0u;
                up_busy_ = 0u;
            } else {
                const bool post_compute_held = (post_compute_hold_ > 0u);
                if (post_compute_held) {
                    post_compute_hold_--;
                }

                if (in.busy_pct >= 70u) {
                    if (up_busy_ < 255u) {
                        up_busy_++;
                    }
                    down_idle_ = 0u;
                    if (up_busy_ >= 2u) {
                        desired = PerfTier::P3_Turbo;
                    } else if (active_tier_ < PerfTier::P2_Interactive) {
                        desired = PerfTier::P2_Interactive;
                    }
                } else {
                    up_busy_ = 0u;
                    if (interactive_held || post_compute_held || in.busy_pct >= 35u) {
                        down_idle_ = 0u;
                        if (active_tier_ < PerfTier::P2_Interactive) {
                            desired = PerfTier::P2_Interactive;
                        }
                    } else if (in.busy_pct < 20u) {
                        if (down_idle_ < 255u) {
                            down_idle_++;
                        }
                        if (active_tier_ == PerfTier::P3_Turbo && down_idle_ >= kDownP3ToP2Ticks) {
                            desired = PerfTier::P2_Interactive;
                            down_idle_ = 0u;
                        } else if (active_tier_ == PerfTier::P2_Interactive &&
                                   down_idle_ >= kDownP2ToP1Ticks) {
                            desired = PerfTier::P1_Cruise;
                            down_idle_ = 0u;
                        }
                    } else {
                        down_idle_ = 0u;
                    }
                }
            }
        }

        // Enforce ceiling (emergency drops bypass downward VDDD cooldown).
        const bool emergency_drop = (static_cast<uint8_t>(active_tier_) >
                                     static_cast<uint8_t>(safe_ceiling_));
        PerfTier target = min_tier(desired, safe_ceiling_);

        // Prohibit upward transitions during brownout cooldown.
        if (in.bo_cooldown_active &&
            static_cast<uint8_t>(target) > static_cast<uint8_t>(active_tier_)) {
            target = active_tier_;
        }

        // Rate-limit voluntary downward VDDD changes (never blocks emergency ceiling drop).
        const uint16_t cur_vddd = target_vddd_for(active_tier_, in.has_5v);
        const uint16_t next_vddd = target_vddd_for(target, in.has_5v);
        if (!emergency_drop && next_vddd < cur_vddd && vddd_down_cooldown_ > 0u) {
            target = active_tier_;
        }

        if (target_vddd_for(target, in.has_5v) < cur_vddd) {
            vddd_down_cooldown_ = kVdddDownCooldownTicks;
        }

        const uint16_t final_vddd = target_vddd_for(target, in.has_5v);
        const SupplyMode final_supply =
            select_vddd_supply_mode(in.has_5v, in.batt_mv, final_vddd, supply_mode_);

        active_tier_ = target;
        supply_mode_ = final_supply;
        return GovernorDecision{target, safe_ceiling_, final_vddd, final_supply};
    }

    /**
     * Upward-only fast evaluation on immediate hint/mode wakeup.
     * Does not advance 100 ms timers or drain the Turbo energy bucket.
     */
    constexpr GovernorDecision evaluateFastBoost(const GovernorInput &in) noexcept {
        update_safe_ceiling(in, /*advance_bucket=*/false);

        if (in.interactive_pulse) {
            interactive_hold_ = kInteractiveHoldTicks;
        }

        PerfTier desired = active_tier_;
        if (mode_ == GovernorMode::Eco) {
            desired = PerfTier::P1_Cruise;
        } else if (mode_ == GovernorMode::Max) {
            desired = safe_ceiling_;
        } else {
            if (in.compute_refs > 0u) {
                desired = PerfTier::P3_Turbo;
                post_compute_hold_ = kPostComputeHoldTicks;
                down_idle_ = 0u;
            } else if (in.interactive_pulse && active_tier_ < PerfTier::P2_Interactive) {
                desired = PerfTier::P2_Interactive;
                down_idle_ = 0u;
            }
        }

        PerfTier target = min_tier(desired, safe_ceiling_);
        if (in.bo_cooldown_active &&
            static_cast<uint8_t>(target) > static_cast<uint8_t>(active_tier_)) {
            target = active_tier_;
        }
        // Fast boost is upward-only unless safe_ceiling_ forced a clamp or Eco was chosen.
        if (mode_ != GovernorMode::Eco &&
            static_cast<uint8_t>(active_tier_) <= static_cast<uint8_t>(safe_ceiling_) &&
            static_cast<uint8_t>(target) < static_cast<uint8_t>(active_tier_)) {
            target = active_tier_;
        }

        const uint16_t final_vddd = target_vddd_for(target, in.has_5v);
        const SupplyMode final_supply =
            select_vddd_supply_mode(in.has_5v, in.batt_mv, final_vddd, supply_mode_);

        active_tier_ = target;
        supply_mode_ = final_supply;
        return GovernorDecision{target, safe_ceiling_, final_vddd, final_supply};
    }

private:
    constexpr void update_safe_ceiling(const GovernorInput &in, bool advance_bucket) noexcept {
        // 1. Battery voltage ceiling with hysteresis
        if (in.has_5v) {
            bo_locked_on_batt_ = false;
            batt_cap_ = PerfTier::P3_Turbo;
        } else if (in.batt_mv >= kBattPresentMinMv) {
            if (batt_cap_ == PerfTier::P3_Turbo) {
                if (in.batt_mv < kBattDownLowMv) {
                    batt_cap_ = PerfTier::P1_Cruise;
                } else if (in.batt_mv < kBattDownMidMv) {
                    batt_cap_ = PerfTier::P2_Interactive;
                }
            } else if (batt_cap_ == PerfTier::P2_Interactive) {
                if (in.batt_mv < kBattDownLowMv) {
                    batt_cap_ = PerfTier::P1_Cruise;
                } else if (in.batt_mv >= kBattUpHighMv &&
                           !in.bo_cooldown_active &&
                           !bo_locked_on_batt_) {
                    batt_cap_ = PerfTier::P3_Turbo;
                }
            } else {
                if (in.batt_mv >= kBattUpMidMv && !in.bo_cooldown_active) {
                    batt_cap_ = PerfTier::P2_Interactive;
                }
            }
        }

        // 2. Brownout lock on battery
        if (in.bo_occurred && !in.has_5v) {
            bucket_ = 0u;
            turbo_throttled_ = true;
            bo_locked_on_batt_ = true;
            if (batt_cap_ == PerfTier::P3_Turbo) {
                batt_cap_ = PerfTier::P2_Interactive;
            } else if (batt_cap_ == PerfTier::P2_Interactive) {
                batt_cap_ = PerfTier::P1_Cruise;
            }
        }

        // 3. Battery Turbo energy bucket (PL2 -> PL1)
        if (in.has_5v) {
            bucket_ = kBucketMax;
            turbo_throttled_ = false;
        } else if (advance_bucket) {
            if (active_tier_ == PerfTier::P3_Turbo) {
                if (bucket_ > kBucketDrainP3) {
                    bucket_ = static_cast<uint16_t>(bucket_ - kBucketDrainP3);
                } else {
                    bucket_ = 0u;
                    turbo_throttled_ = true;
                }
            } else if (!in.bo_cooldown_active) {
                const uint16_t gain = (active_tier_ == PerfTier::P1_Cruise)
                                          ? kBucketGainP1
                                          : kBucketGainP2;
                const uint32_t next_b = static_cast<uint32_t>(bucket_) + gain;
                bucket_ = (next_b >= kBucketMax) ? kBucketMax : static_cast<uint16_t>(next_b);
                if (turbo_throttled_ && bucket_ >= kBucketReenable) {
                    turbo_throttled_ = false;
                }
            }
        }

        const PerfTier bucket_cap = (in.has_5v || (!turbo_throttled_ && !bo_locked_on_batt_))
                                        ? PerfTier::P3_Turbo
                                        : PerfTier::P2_Interactive;

        // 4. Thermal ceiling with 5°C hysteresis
        if (in.core_temp_c > kTempCritCapC) {
            thermal_cap_ = PerfTier::P1_Cruise;
        } else if (thermal_cap_ == PerfTier::P1_Cruise) {
            if (in.core_temp_c <= kTempCritRecC) {
                thermal_cap_ = (in.core_temp_c > kTempHighCapC)
                                   ? PerfTier::P2_Interactive
                                   : PerfTier::P3_Turbo;
            }
        } else if (in.core_temp_c > kTempHighCapC) {
            thermal_cap_ = PerfTier::P2_Interactive;
        } else if (thermal_cap_ == PerfTier::P2_Interactive) {
            if (in.core_temp_c <= kTempHighRecC) {
                thermal_cap_ = PerfTier::P3_Turbo;
            }
        }

        PerfTier cap = min_tier(min_tier(batt_cap_, bucket_cap), thermal_cap_);
        if (bo_locked_on_batt_ && cap == PerfTier::P3_Turbo) {
            cap = PerfTier::P2_Interactive;
        }
        // HP 39GII USB charging safety cap: keep system at Eco (P1) while charging.
        if (in.charging) {
            cap = PerfTier::P1_Cruise;
        }
        // Early-boot battery sag cap: latched by Power::noteBootLoad, battery only.
        if (!in.has_5v) {
            cap = min_tier(cap, in.boot_battery_cap);
        }
        safe_ceiling_ = cap;
    }

    GovernorMode mode_;
    PerfTier active_tier_;
    PerfTier batt_cap_;
    PerfTier thermal_cap_ = PerfTier::P3_Turbo;
    PerfTier safe_ceiling_;
    SupplyMode supply_mode_;
    uint16_t bucket_ = kBucketMax;
    bool turbo_throttled_ = false;
    bool bo_locked_on_batt_ = false;
    uint8_t interactive_hold_ = 0u;
    uint8_t post_compute_hold_ = 0u;
    uint8_t up_busy_ = 0u;
    uint8_t down_idle_ = 0u;
    uint8_t vddd_down_cooldown_ = 0u;
};

}  // namespace flint::power
