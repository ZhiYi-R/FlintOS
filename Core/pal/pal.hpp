/**
 * @file Core/pal/pal.hpp
 * @brief FlintOS Platform Abstraction Layer umbrella header.
 *
 * To port FlintOS to a new board (e.g. modded HP 39gs with 2 MB Flash + SD NAND),
 * create Ports/<board>/pal/ implementing every function declared in:
 *   - pal/caps.hpp     (consteval constexpr struct Caps & DisplaySpec from pal_config.hpp)
 *   - pal/display.hpp  (DisplaySpec: PixelFormat/Layout/Palette/flush_x_align, fb, IndicatorState)
 *   - pal/input.hpp    (scan-code -> flint::pal::Key mapping & queue)
 *   - pal/keymap.hpp   (constexpr keypad legends, CalcAction, shortcut hints)
 *   - pal/os.hpp       (ms ticks, sleep, critical section, BinarySem/SemSlot, CAS worker)
 *   - pal/fs.hpp       (opaque VFS over FatFs/LittleFS/SD/POSIX; C++11-compatible)
 *   - pal/power.hpp    (battery, clock, temp, RTC, power-save, reboot/off)
 *   - pal/sysinfo.hpp  (memory stats, optional swap/ZRAM, optional CAS slab pool)
 *
 * All interfaces use static link-time polymorphism (zero virtual tables).
 * Note: C++11 Giac ABI TUs include only fs.hpp, os.hpp, power.hpp, and sysinfo.hpp.
 */
#pragma once

#include "caps.hpp"
#include "display.hpp"
#include "fs.hpp"
#include "input.hpp"
#include "keymap.hpp"
#include "os.hpp"
#include "power.hpp"
#include "sysinfo.hpp"
