#include <cassert>
#include <cstdint>
#include <limits>

#include "Ports/hp39gii/bootloader/Llapi/flash_range.h"

int main() {
    constexpr uint32_t start = 4096;
    constexpr uint32_t total = 12000;

    assert(flash_data_range_valid(0, 1, start, total));
    assert(flash_data_range_valid(7903, 1, start, total));
    assert(flash_data_range_valid(7902, 2, start, total));
    assert(!flash_data_range_valid(7903, 2, start, total));
    assert(!flash_data_range_valid(UINT32_MAX, 2, start, total));
    assert(!flash_data_range_valid(0, UINT32_MAX, start, total));
    assert(flash_data_range_valid(0, 0, start, total));
    assert(!flash_data_range_valid(0, 1, start, start));
    assert(flash_data_range_valid(0, 1, start, UINT32_MAX));
}
