/**
 * @file Ports/sdl2/sdl2_runner.hpp
 * @brief Host runner interface shared between main_sdl2.cpp and pal_sdl2.cpp.
 */
#pragma once

#include <stdint.h>
#include <string_view>

namespace flint::sdl2 {

bool add_script_key(uint32_t at_ms, std::string_view key_name, uint32_t dur_ms);
bool init(int scale, std::string_view data_dir, uint32_t headless_ms);
bool save_pgm(std::string_view path);
void shutdown();

}  // namespace flint::sdl2
