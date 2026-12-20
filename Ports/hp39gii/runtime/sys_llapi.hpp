/**
 * @file Ports/hp39gii/runtime/sys_llapi.hpp
 * @brief Inline C++20 typed wrappers around the C LLAPI SWI stubs (sys_llapi.h).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "sys_llapi.h"

namespace ll {

#if defined(__GNUC__)
#define LL_FWD [[gnu::always_inline]] inline
#else
#define LL_FWD inline
#endif

struct Rect {
    std::uint32_t x0, y0, x1, y1;
};

enum class IrqSource : std::uint32_t {
    serial = LL_IRQ_SERIAL,
    keyboard = LL_IRQ_KEYBOARD,
    timer = LL_IRQ_TIMER,
    mmu = LL_IRQ_MMU,
};

struct PhysMemInfo {
    std::uint32_t total_compressed;
    std::uint32_t free;
    std::uint32_t total;
};

LL_FWD void put_char(char c) { ll_put_ch(c); }

LL_FWD void put_str(std::string_view s) {
    ll_put_str2(s.data(), static_cast<std::uint32_t>(s.size()));
}

LL_FWD std::uint32_t time_us() { return ll_get_time_us(); }
LL_FWD std::uint32_t time_ms() { return ll_get_time_ms(); }
LL_FWD void vm_sleep_ms(std::uint32_t ms) { ll_vm_sleep_ms(ms); }

LL_FWD std::uint32_t vm_check_key() { return ll_vm_check_key(); }
LL_FWD std::uint32_t vm_pop_key() { return ll_vm_pop_key(); }
LL_FWD bool vm_is_key_down(std::uint32_t key) { return ll_vm_is_key_down(key) != 0U; }
LL_FWD void set_keyboard(bool enable_report) { ll_set_keyboard(enable_report); }

/// Area bounds (x0, y0, x1, y1) are inclusive.
LL_FWD void disp_flush(std::span<std::uint8_t> vram, Rect area) {
    ll_disp_put_area(vram.data(), area.x0, area.y0, area.x1, area.y1);
}
LL_FWD void disp_flush_4bpp(std::span<const std::uint8_t> fb4bpp, Rect area) {
    ll_disp_put_area_4bpp(fb4bpp.data(), area.x0, area.y0, area.x1, area.y1);
}
LL_FWD void disp_set_contrast(std::uint32_t contrast) {
    ll_disp_set_contrast(contrast);
}
LL_FWD void disp_set_indicator(int indicate_bit, int bat_int) {
    ll_disp_set_indicator(indicate_bit, bat_int);
}

LL_FWD void enable_irq(bool enable) { ll_enable_irq(enable); }
LL_FWD void set_irq_vector(std::uint32_t addr) { ll_set_irq_vector(addr); }
LL_FWD void set_irq_stack(std::uint32_t addr) { ll_set_irq_stack(addr); }
LL_FWD void set_svc_vector(std::uint32_t addr) { ll_set_svc_vector(addr); }
LL_FWD void set_svc_stack(std::uint32_t addr) { ll_set_svc_stack(addr); }

LL_FWD std::uint32_t cpu_slowdown_enable(int mode) { return ll_cpu_slowdown_enable(mode); }
LL_FWD std::uint32_t perf_hint(std::uint32_t op) { return ll_perf_hint(op); }
LL_FWD std::uint32_t perf_status() { return ll_perf_status(); }
LL_FWD std::uint32_t cur_freq() { return ll_get_cur_freq(); }

LL_FWD PhysMemInfo mem_phy_info() {
    std::uint32_t free;
    std::uint32_t total;
    std::uint32_t comp = ll_mem_phy_info(&free, &total);
    return PhysMemInfo{comp, free, total};
}
LL_FWD float mem_comprate() { return ll_mem_comprate(); }
LL_FWD void mem_swap_enable(bool enable) { ll_mem_swap_enable(static_cast<std::uint32_t>(enable)); }
LL_FWD std::uint32_t mem_swap_size() { return ll_mem_swap_size(); }

LL_FWD int flash_page_read(std::uint32_t start_page, std::uint32_t pages,
                           std::span<std::uint8_t> buffer) {
    return ll_flash_page_read(start_page, pages, buffer.data());
}
LL_FWD int flash_page_write(std::uint32_t start_page, std::uint32_t pages,
                            std::span<const std::uint8_t> buffer) {
    return ll_flash_page_write(start_page, pages, const_cast<std::uint8_t *>(buffer.data()));
}
LL_FWD int flash_sync() { return ll_flash_sync(); }
LL_FWD std::uint32_t flash_pages() { return ll_flash_get_pages(); }
LL_FWD std::uint32_t flash_page_size() { return ll_flash_get_page_size(); }

LL_FWD std::uint32_t bat_voltage() { return ll_get_bat_voltage(); }
LL_FWD std::uint32_t core_temp() { return ll_get_core_temp(); }
LL_FWD std::uint32_t charge_status() { return ll_get_charge_status(); }
LL_FWD std::uint32_t rtc_get_sec() { return ll_rtc_get_sec(); }
LL_FWD void rtc_set_sec(std::uint32_t v) { ll_rtc_set_sec(v); }

LL_FWD void system_idle() { ll_system_idle(); }

#undef LL_FWD

} // namespace ll
