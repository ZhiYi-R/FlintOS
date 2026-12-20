/**
 * @file Ports/hp39gii/bootloader/Llapi/flash_range.h
 * @brief Bounds checks for the System-visible flash data partition.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

static inline bool flash_data_range_valid(uint32_t first_page, uint32_t page_count,
                                          uint32_t data_start, uint32_t total_pages) {
    if ((page_count == 0u) || (total_pages <= data_start)) {
        return page_count == 0u;
    }

    const uint32_t data_pages = total_pages - data_start;
    return (first_page <= data_pages) && (page_count <= data_pages - first_page);
}
