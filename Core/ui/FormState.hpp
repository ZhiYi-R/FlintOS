/**
 * @file Core/ui/FormState.hpp
 * @brief Reusable headless parameter form editor for standalone EE/Math apps.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace flint::ui {

template <size_t MaxFields = 8, size_t FieldCap = 48>
struct FormState {
    static constexpr size_t kMaxFields = MaxFields;
    static constexpr size_t kFieldCap = FieldCap;

    char values[MaxFields][FieldCap]{};
    uint8_t count = 0U;
    uint8_t focus = 0U;
    uint8_t scroll = 0U;
    uint8_t cursor = 0U;

    void reset(uint8_t field_count) noexcept {
        count = (field_count <= MaxFields) ? field_count : static_cast<uint8_t>(MaxFields);
        for (size_t i = 0U; i < MaxFields; ++i) {
            values[i][0] = '\0';
        }
        focus = 0U;
        scroll = 0U;
        cursor = 0U;
    }

    void set_field(uint8_t idx, const char *text) noexcept {
        if (idx >= MaxFields) return;
        if (!text) {
            values[idx][0] = '\0';
        } else {
            size_t n = 0U;
            while (n + 1U < FieldCap && text[n] != '\0') {
                values[idx][n] = text[n];
                ++n;
            }
            values[idx][n] = '\0';
        }
        if (idx == focus) {
            cursor = static_cast<uint8_t>(strlen(values[idx]));
        }
    }

    const char *field(uint8_t idx) const noexcept {
        return (idx < MaxFields) ? values[idx] : "";
    }

    uint8_t active_len() const noexcept {
        return (focus < count) ? static_cast<uint8_t>(strlen(values[focus])) : 0U;
    }

    void ensure_visible(uint8_t vis_rows) noexcept {
        if (vis_rows == 0U) vis_rows = 1U;
        if (count == 0U) {
            focus = 0U;
            scroll = 0U;
            return;
        }
        if (focus >= count) focus = static_cast<uint8_t>(count - 1U);
        if (focus < scroll) scroll = focus;
        if (focus >= static_cast<uint8_t>(scroll + vis_rows)) {
            scroll = static_cast<uint8_t>(focus - vis_rows + 1U);
        }
        const uint8_t max_sc = (count > vis_rows) ? static_cast<uint8_t>(count - vis_rows) : 0U;
        if (scroll > max_sc) scroll = max_sc;
    }

    bool set_focus(uint8_t idx, uint8_t vis_rows = 4U) noexcept {
        if (count == 0U || idx >= count) return false;
        const bool changed = (focus != idx);
        focus = idx;
        cursor = active_len();
        ensure_visible(vis_rows);
        return changed;
    }

    bool focus_up(uint8_t vis_rows = 4U) noexcept {
        if (count == 0U || focus == 0U) return false;
        --focus;
        cursor = active_len();
        ensure_visible(vis_rows);
        return true;
    }

    bool focus_down(uint8_t vis_rows = 4U) noexcept {
        if (count == 0U || focus + 1U >= count) return false;
        ++focus;
        cursor = active_len();
        ensure_visible(vis_rows);
        return true;
    }

    bool cursor_left() noexcept {
        if (cursor == 0U) return false;
        --cursor;
        return true;
    }

    bool cursor_right() noexcept {
        const uint8_t len = active_len();
        if (cursor >= len) return false;
        ++cursor;
        return true;
    }

    bool cursor_home() noexcept {
        if (cursor == 0U) return false;
        cursor = 0U;
        return true;
    }

    bool cursor_end() noexcept {
        const uint8_t len = active_len();
        if (cursor == len) return false;
        cursor = len;
        return true;
    }

    bool clear_active() noexcept {
        if (focus >= count || values[focus][0] == '\0') return false;
        values[focus][0] = '\0';
        cursor = 0U;
        return true;
    }

    bool backspace() noexcept {
        if (focus >= count || cursor == 0U) return false;
        char *buf = values[focus];
        const size_t len = strlen(buf);
        if (cursor > len) cursor = static_cast<uint8_t>(len);
        if (cursor == 0U) return false;
        memmove(buf + cursor - 1U, buf + cursor, len - cursor + 1U);
        --cursor;
        return true;
    }

    bool insert(const char *s) noexcept {
        if (focus >= count || !s || s[0] == '\0') return false;
        char *buf = values[focus];
        const size_t len = strlen(buf);
        const size_t add = strlen(s);
        if (len + add >= FieldCap) return false;
        if (cursor > len) cursor = static_cast<uint8_t>(len);
        memmove(buf + cursor + add, buf + cursor, len - cursor + 1U);
        memcpy(buf + cursor, s, add);
        cursor = static_cast<uint8_t>(cursor + add);
        return true;
    }
};

}  // namespace flint::ui
