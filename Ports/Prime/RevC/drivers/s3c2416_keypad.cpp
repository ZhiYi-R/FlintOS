/**
 * @file Ports/Prime/RevC/drivers/s3c2416_keypad.cpp
 * @brief HP Prime Rev.C verified 8x8 anti-ghosting matrix keypad driver (GPD0..7 / GPG0..7).
 */
#include "s3c2416_keypad.hpp"
#include "s3c2416_regs.hpp"

#include <stdint.h>

namespace flint::prime_revc::keypad {

namespace {

using K = flint::pal::Key;

// Exact HP Prime Rev.C / G1 matrix mapping [col GPD0..7][row GPG0..7] -> logical FlintOS Key.
// Matches Emu_G1_Linux front.c matrix[51] (row=GPD, col=GPG) and newRPL target_prime1/keyboard.c.
// Row 0 is the dedicated ON line (GPG0); col 6 row 4 is top-right Esc (K::Esc).
constexpr K kMatrix[8][8] = {
    /* col 0 */ { K::On, K::Eex,            K::Backspace,     K::Negative,       K::Num,    K::Num9,          K::Comma,          K::Enter },
    /* col 1 */ { K::On, K::Num0,           K::XtPhiN,        K::X2,             K::Plot,   K::Cas,           K::Num8,           K::Right },
    /* col 2 */ { K::On, K::Division,       K::Template,      K::Log,            K::Symb,   K::Menu,          K::Num7,           K::None },
    /* col 3 */ { K::On, K::Multiplication, K::Alpha,         K::Ln,             K::Home,   K::Views,         K::Num6,           K::None },
    /* col 4 */ { K::On, K::Subtraction,    K::Abc,           K::Tan,            K::Apps,   K::Up,            K::Num5,           K::None },
    /* col 5 */ { K::On, K::Plus,           K::Vars,          K::Cos,            K::Down,   K::Num1,          K::Num4,           K::None },
    /* col 6 */ { K::On, K::Space,          K::Sin,           K::Shift,          K::Esc,    K::Dot,           K::Num3,           K::None },
    /* col 7 */ { K::On, K::Left,           K::Math,          K::Xy,             K::LeftBracket, K::Help,     K::Num2,           K::None },
};

constexpr uint32_t kFifoSize = 32U;
constexpr uint32_t kDebounceCount = 16U;
constexpr uint32_t kDebounceGuard = 512U;

flint::pal::KeyEvent s_fifo[kFifoSize]{};
uint32_t s_head = 0U;
uint32_t s_tail = 0U;
bool s_prev[8][8]{};
bool s_down[static_cast<size_t>(K::Count)]{};

void push(K key, bool pressed) {
    if (key == K::None) return;
    s_down[static_cast<size_t>(key)] = pressed;
    const uint32_t next = (s_head + 1U) % kFifoSize;
    if (next == s_tail) return;
    s_fifo[s_head] = {key, pressed};
    s_head = next;
}

uint32_t sample_debounced(uint32_t mask) {
    uint32_t stable = 0U;
    uint32_t last = regs::GPGDAT & mask;
    for (uint32_t guard = 0U; guard < kDebounceGuard && stable < kDebounceCount; ++guard) {
        const uint32_t cur = regs::GPGDAT & mask;
        if (cur == last) {
            ++stable;
        } else {
            stable = 0U;
            last = cur;
        }
    }
    return last;
}

}  // namespace

void init() {
    // Configure GPD0..7 as outputs, GPG0..7 as inputs with pull-downs.
    regs::GPDCON = (regs::GPDCON & ~0x0000FFFFUL) | 0x00005555UL;
    regs::GPDDAT |= 0xFFUL;
    regs::GPDUDP &= ~0x0000FFFFUL;
    regs::GPGCON &= ~0x0000FFFFUL;
    regs::GPGUDP = (regs::GPGUDP & ~0x0000FFFFUL) | 0x00005555UL;
    drain();
}

void scan() {
    regs::GPGCON &= ~0x0000FFFFUL;  // inputs during matrix scan
    for (int col = 0; col < 8; ++col) {
        // Drive only active column HIGH; float remaining columns as pull-down inputs.
        const uint32_t col_bit = 1UL << col;
        regs::GPDDAT = (regs::GPDDAT & ~0xFFUL) | col_bit;
        regs::GPDUDP = (regs::GPDUDP & ~0x0000FFFFUL) | (0x5555UL ^ (1UL << (2 * col)));
        regs::GPDCON = (regs::GPDCON & ~0x0000FFFFUL) | (1UL << (2 * col));

        const uint32_t rows = sample_debounced(0xFEUL);
        for (int row = 1; row < 8; ++row) {
            const bool pressed = (rows & (1UL << row)) != 0U;
            if (pressed != s_prev[col][row]) {
                s_prev[col][row] = pressed;
                push(kMatrix[col][row], pressed);
            }
        }
    }

    // Restore idle drive state.
    regs::GPDCON = (regs::GPDCON & ~0x0000FFFFUL) | 0x00005555UL;
    regs::GPDDAT |= 0xFFUL;
    regs::GPDUDP &= ~0x0000FFFFUL;

    // Dedicated ON key on GPG0 (active high), tracked independently of Esc (col 6, row 4).
    const bool on_pressed = (sample_debounced(0x01UL) & 0x01UL) != 0U;
    if (on_pressed != s_prev[0][0]) {
        s_prev[0][0] = on_pressed;
        push(K::On, on_pressed);
    }
}

bool pop_event(flint::pal::KeyEvent &out) {
    if (s_tail == s_head) return false;
    out = s_fifo[s_tail];
    s_tail = (s_tail + 1U) % kFifoSize;
    return true;
}

bool is_key_down(flint::pal::Key key) {
    const size_t idx = static_cast<size_t>(key);
    return (idx < static_cast<size_t>(K::Count)) && s_down[idx];
}

void drain() {
    s_tail = s_head;
}

}  // namespace flint::prime_revc::keypad
