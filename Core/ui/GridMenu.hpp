/**
 * @file Core/ui/GridMenu.hpp
 * @brief Reusable headless 2xN numbered grid menu navigation state.
 */
#pragma once

#include <stdint.h>

namespace flint::ui {

struct GridMenuState {
    uint8_t cols = 5U;
    uint8_t rows = 2U;
    uint8_t count = 0U;
    uint8_t sel = 0U;

    constexpr void configure(uint8_t c, uint8_t r, uint8_t n) noexcept {
        cols = (c > 0U) ? c : 1U;
        rows = (r > 0U) ? r : 1U;
        count = n;
        if (count == 0U) {
            sel = 0U;
        } else if (sel >= count) {
            sel = static_cast<uint8_t>(count - 1U);
        }
    }

    constexpr uint8_t page_size() const noexcept {
        return static_cast<uint8_t>(cols * rows);
    }

    constexpr uint8_t page_count() const noexcept {
        const uint8_t ps = page_size();
        if (count == 0U || ps == 0U) return 1U;
        return static_cast<uint8_t>((count + ps - 1U) / ps);
    }

    constexpr uint8_t page() const noexcept {
        const uint8_t ps = page_size();
        return (ps > 0U) ? static_cast<uint8_t>(sel / ps) : 0U;
    }

    constexpr uint8_t page_start() const noexcept {
        return static_cast<uint8_t>(page() * page_size());
    }

    constexpr uint8_t page_end() const noexcept {
        const uint8_t end = static_cast<uint8_t>(page_start() + page_size());
        return (end < count) ? end : count;
    }

    constexpr void reset() noexcept { sel = 0U; }

    constexpr bool set_sel(uint8_t idx) noexcept {
        if (count == 0U || idx >= count || idx == sel) return false;
        sel = idx;
        return true;
    }

    constexpr bool move_left() noexcept {
        if (count == 0U) return false;
        const uint8_t local = static_cast<uint8_t>(sel - page_start());
        if ((local % cols) == 0U) {
            if (page() == 0U) return false;
            const uint8_t target = static_cast<uint8_t>(sel - page_size() + (cols - 1U));
            sel = (target < count) ? target : static_cast<uint8_t>(count - 1U);
            return true;
        }
        --sel;
        return true;
    }

    constexpr bool move_right() noexcept {
        if (count == 0U) return false;
        const uint8_t local = static_cast<uint8_t>(sel - page_start());
        if ((local % cols) + 1U >= cols) {
            if (page() + 1U >= page_count()) return false;
            const uint8_t next_base = static_cast<uint8_t>((page() + 1U) * page_size());
            const uint8_t row = static_cast<uint8_t>(local / cols);
            const uint8_t target = static_cast<uint8_t>(next_base + row * cols);
            sel = (target < count) ? target : static_cast<uint8_t>(count - 1U);
            return true;
        }
        if (sel + 1U >= count) return false;
        ++sel;
        return true;
    }

    constexpr bool move_up() noexcept {
        if (count == 0U) return false;
        const uint8_t local = static_cast<uint8_t>(sel - page_start());
        if (local < cols) return false;
        sel = static_cast<uint8_t>(sel - cols);
        return true;
    }

    constexpr bool move_down() noexcept {
        if (count == 0U) return false;
        const uint8_t local = static_cast<uint8_t>(sel - page_start());
        const uint8_t next_local = static_cast<uint8_t>(local + cols);
        if (next_local >= page_size()) return false;
        const uint8_t target = static_cast<uint8_t>(page_start() + next_local);
        if (target >= count) return false;
        sel = target;
        return true;
    }

    constexpr bool next_page() noexcept {
        if (page() + 1U >= page_count()) return false;
        sel = static_cast<uint8_t>((page() + 1U) * page_size());
        return true;
    }

    constexpr bool prev_page() noexcept {
        if (page() == 0U) return false;
        sel = static_cast<uint8_t>((page() - 1U) * page_size());
        return true;
    }

    // Maps physical digit 1..9 -> slot 0..8, digit 0 -> slot 9 on current page.
    constexpr int digit_to_index(int digit) const noexcept {
        if (count == 0U || digit < 0 || digit > 9) return -1;
        const uint8_t slot = (digit == 0) ? 9U : static_cast<uint8_t>(digit - 1);
        if (slot >= page_size()) return -1;
        const uint8_t idx = static_cast<uint8_t>(page_start() + slot);
        return (idx < count) ? static_cast<int>(idx) : -1;
    }

    static constexpr char slot_digit_char(uint8_t local_slot) noexcept {
        if (local_slot < 9U) return static_cast<char>('1' + local_slot);
        if (local_slot == 9U) return '0';
        return ' ';
    }
};

}  // namespace flint::ui
