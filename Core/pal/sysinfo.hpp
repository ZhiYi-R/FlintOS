/**
 * @file Core/pal/sysinfo.hpp
 * @brief Platform memory telemetry, Giac slab pool, and event pump
 */
#pragma once

#include <stdint.h>

namespace flint {
namespace pal {
namespace sysinfo {

struct MemStats {
    uint32_t heap_used_bytes;
    uint32_t heap_total_bytes;
    uint32_t onchip_heap_bytes;
    uint32_t swap_heap_bytes;
    uint32_t zram_used_bytes;
    uint32_t zram_total_bytes;
    float zram_comp_rate;
    bool swap_enabled;
    bool swap_active;
};

struct CasSlabRegion {
    void *tab16;
    void *tab24;
    void *tab32;
    void *tab48;
};

void get_mem_stats(MemStats &out);
void set_swap_enabled(bool enable);
CasSlabRegion get_cas_slab();
void poll_events();

}  // namespace sysinfo
}  // namespace pal
}  // namespace flint
