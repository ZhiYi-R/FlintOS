/**
 * @file Ports/sdl2/main_sdl2.cpp
 * @brief Entry point and CLI parser for the FlintOS desktop SDL2 port.
 */
#include <charconv>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

#include "sdl2_runner.hpp"

extern "C" void UI_Task(void *pvParameters);

namespace {

void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  --scale <N>                Window scale factor (default: 3)\n"
            "  --data-dir <dir>           Virtual storage directory (default: ./flintos_data)\n"
            "  --headless-ms <ms>         Auto-quit after <ms> milliseconds\n"
            "  --pgm <path>               Save final 8-bit PGM framebuffer on exit\n"
            "  --ppm <path>               Save final 24-bit PPM framebuffer on exit\n"
            "  --key <ms> <name> <dur>    Inject scripted key press/release event\n"
            "  --touch <ms> <x> <y> <dur> Inject scripted touch down/up event\n",
            prog);
}

bool parse_u32(std::string_view sv, uint32_t &out) noexcept {
    if (sv.empty()) return false;
    const char *begin = sv.data();
    const char *end = begin + sv.size();
    auto [ptr, ec] = std::from_chars(begin, end, out, 10);
    return ec == std::errc{} && ptr == end;
}

}  // namespace

int main(int argc, char **argv) {
    int scale = 3;
    std::string_view data_dir = "./flintos_data";
    uint32_t headless_ms = 0U;
    std::string_view pgm_path{};
    std::string_view ppm_path{};

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--scale" && i + 1 < argc) {
            uint32_t parsed = 0U;
            if (!parse_u32(argv[++i], parsed) || parsed == 0U || parsed > 16U) {
                fprintf(stderr, "Invalid --scale value: %s\n", argv[i]);
                return 1;
            }
            scale = static_cast<int>(parsed);
        } else if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--headless-ms" && i + 1 < argc) {
            if (!parse_u32(argv[++i], headless_ms)) {
                fprintf(stderr, "Invalid --headless-ms value: %s\n", argv[i]);
                return 1;
            }
        } else if (arg == "--pgm" && i + 1 < argc) {
            pgm_path = argv[++i];
        } else if (arg == "--ppm" && i + 1 < argc) {
            ppm_path = argv[++i];
        } else if (arg == "--touch" && i + 4 < argc) {
            uint32_t at_ms = 0U, tx = 0U, ty = 0U, dur_ms = 0U;
            if (!parse_u32(argv[++i], at_ms) || !parse_u32(argv[++i], tx) ||
                !parse_u32(argv[++i], ty) || !parse_u32(argv[++i], dur_ms)) {
                fprintf(stderr, "Invalid --touch arguments\n");
                return 1;
            }
            if (!flint::sdl2::add_script_touch(at_ms, static_cast<int>(tx),
                                               static_cast<int>(ty), dur_ms)) {
                return 1;
            }
        } else if (arg == "--key" && i + 3 < argc) {
            uint32_t at_ms = 0U;
            uint32_t dur_ms = 0U;
            if (!parse_u32(argv[++i], at_ms)) {
                fprintf(stderr, "Invalid --key timestamp: %s\n", argv[i]);
                return 1;
            }
            const std::string_view name(argv[++i]);
            if (!parse_u32(argv[++i], dur_ms)) {
                fprintf(stderr, "Invalid --key duration: %s\n", argv[i]);
                return 1;
            }
            if (!flint::sdl2::add_script_key(at_ms, name, dur_ms)) {
                return 1;
            }
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %.*s\n",
                    static_cast<int>(arg.size()), arg.data());
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!flint::sdl2::init(scale, data_dir, headless_ms)) {
        return 1;
    }

    UI_Task(nullptr);

    if (!pgm_path.empty() && !flint::sdl2::save_pgm(pgm_path)) {
        flint::sdl2::shutdown();
        return 1;
    }
    if (!ppm_path.empty() && !flint::sdl2::save_ppm(ppm_path)) {
        flint::sdl2::shutdown();
        return 1;
    }

    flint::sdl2::shutdown();
    return 0;
}
