/**
 * @file Ports/sdl2/pal_sdl2.cpp
 * @brief Native desktop SDL2 Platform Abstraction Layer for FlintOS.
 */
#include "pal/pal.hpp"
#include "pal/touch.hpp"
#include "sdl2_runner.hpp"

#include <SDL.h>
#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

static_assert(flint::pal::to_index(flint::pal::Key::On) == 50U &&
                  flint::pal::kKeyCount >= 51U,
              "Keep Core/pal/input.hpp aligned with pal_sdl2.cpp");

inline constexpr uint32_t kFbStride = flint::pal::display::kStride;
std::array<uint8_t, flint::pal::display::kFramebufferBytes> s_fb{};
std::array<uint32_t, static_cast<size_t>(LCD_PIX_W) * LCD_PIX_H> s_argb{};
std::atomic<bool> s_grayscale{false};

consteval std::array<uint32_t, 16> make_gray4_argb_lut() {
    std::array<uint32_t, 16> lut{};
    for (uint32_t i = 0; i < 16U; ++i) {
        const uint32_t g = i * 17U;
        lut[i] = 0xFF000000U | (g << 16) | (g << 8) | g;
    }
    return lut;
}

inline constexpr auto kGray4ArgbLut = make_gray4_argb_lut();

SDL_Window *s_window = nullptr;
SDL_Renderer *s_renderer = nullptr;
SDL_Texture *s_texture = nullptr;
bool s_sdl_video_ok = false;
std::atomic<bool> s_fb_dirty{false};
std::mutex s_fb_mutex;

std::atomic<bool> s_quit{false};
std::atomic<bool> s_cas_active{false};
std::thread s_cas_thread;
std::recursive_mutex s_crit_mutex;

struct SemState {
    std::mutex m;
    std::condition_variable cv;
    bool signaled = false;
};
std::array<SemState, flint::pal::os::kMaxSemSlots> s_sems;

std::mutex s_input_mutex;
std::deque<flint::pal::KeyEvent> s_key_fifo;
std::array<bool, static_cast<size_t>(flint::pal::Key::Count)> s_key_down{};

struct ScriptKey {
    uint32_t press_ms;
    uint32_t release_ms;
    flint::pal::Key key;
    bool pressed_sent;
    bool released_sent;
};
std::vector<ScriptKey> s_script_keys;
struct ScriptTouch {
    uint32_t down_ms;
    uint32_t up_ms;
    int16_t x;
    int16_t y;
    bool down_sent;
    bool up_sent;
};
std::vector<ScriptTouch> s_script_touches;
std::mutex s_touch_mutex;
std::deque<flint::pal::TouchEvent> s_touch_fifo;
bool s_mouse_down = false;
int s_win_scale = 3;
uint32_t s_headless_ms = 0U;

std::string s_data_dir = "./flintos_data";
bool s_fs_mounted = false;

std::chrono::steady_clock::time_point s_start_time = std::chrono::steady_clock::now();

uint32_t now_ms() {
    auto elapsed = std::chrono::steady_clock::now() - s_start_time;
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

void push_key_event(flint::pal::Key key, bool pressed) {
    const size_t idx = static_cast<size_t>(key);
    if (idx >= s_key_down.size()) {
        return;
    }
    std::lock_guard<std::mutex> lock(s_input_mutex);
    s_key_down[idx] = pressed;
    s_key_fifo.push_back({key, pressed});
}

void push_touch_event(flint::pal::TouchKind kind, int x, int y, uint8_t id = 0U) {
    if (x < 0) x = 0;
    if (x >= LCD_PIX_W) x = LCD_PIX_W - 1;
    if (y < 0) y = 0;
    if (y >= LCD_PIX_H) y = LCD_PIX_H - 1;
    std::lock_guard<std::mutex> lock(s_touch_mutex);
    s_touch_fifo.push_back({kind, static_cast<int16_t>(x), static_cast<int16_t>(y), id});
}

void update_argb_from_fb() {
    std::lock_guard<std::mutex> lock(s_fb_mutex);
    if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
        const auto *src = reinterpret_cast<const uint16_t *>(s_fb.data());
        const bool gray = s_grayscale.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < static_cast<uint32_t>(LCD_PIX_W) * LCD_PIX_H; ++i) {
            const uint16_t px = src[i];
            uint32_t r = ((px >> 11) & 0x1FU) * 255U / 31U;
            uint32_t g = ((px >> 5) & 0x3FU) * 255U / 63U;
            uint32_t b = (px & 0x1FU) * 255U / 31U;
            if (gray) {
                const uint32_t y = (r * 77U + g * 150U + b * 29U) >> 8;
                r = g = b = y;
            }
            s_argb[i] = 0xFF000000U | (r << 16) | (g << 8) | b;
        }
    } else if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp) {
        for (uint32_t y = 0; y < LCD_PIX_H; ++y) {
            const uint8_t *src = &s_fb[y * kFbStride];
            uint32_t *dst = &s_argb[y * LCD_PIX_W];
            for (uint32_t x = 0; x < LCD_PIX_W; ++x) {
                const bool on = (src[x >> 3] & (0x80U >> (x & 7U))) != 0U;
                dst[x] = on ? 0xFFFFFFFFU : 0xFF000000U;
            }
        }
    } else {
        for (uint32_t y = 0; y < LCD_PIX_H; ++y) {
            const uint8_t *src = &s_fb[y * kFbStride];
            uint32_t *dst = &s_argb[y * LCD_PIX_W];
            for (uint32_t x = 0; x < LCD_PIX_W; x += 2U) {
                const uint8_t byte = src[x >> 1];
                dst[x]      = kGray4ArgbLut[byte >> 4];
                dst[x + 1U] = kGray4ArgbLut[byte & 0x0FU];
            }
        }
    }
}

void present_if_dirty() {
    if (!s_sdl_video_ok || s_renderer == nullptr || s_texture == nullptr) {
        s_fb_dirty.store(false, std::memory_order_relaxed);
        return;
    }
    if (!s_fb_dirty.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    update_argb_from_fb();
    SDL_UpdateTexture(s_texture, nullptr, s_argb.data(), LCD_PIX_W * static_cast<int>(sizeof(uint32_t)));
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, nullptr, nullptr);
    SDL_RenderPresent(s_renderer);
}

constexpr flint::pal::Key map_sdl_key(SDL_Keycode sym) noexcept {
    using K = flint::pal::Key;
    switch (sym) {
    case SDLK_F1: return K::F1;
    case SDLK_F2: return K::F2;
    case SDLK_F3: return K::F3;
    case SDLK_F4: return K::F4;
    case SDLK_F5: return K::F5;
    case SDLK_F6: return K::F6;
#if defined(FLINT_SDL2_PRIME) && FLINT_SDL2_PRIME
    case SDLK_F7: return K::Menu;
    case SDLK_F8: return K::Help;
    case SDLK_F9: return K::Cas;
    case SDLK_F10: return K::Template;
    case SDLK_SPACE: return K::Space;
    case SDLK_e: return K::Eex;
#endif
    case SDLK_UP: return K::Up;
    case SDLK_RIGHT: return K::Right;
    case SDLK_LEFT: return K::Left;
    case SDLK_DOWN: return K::Down;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return K::Enter;
    case SDLK_BACKSPACE:
    case SDLK_DELETE: return K::Backspace;
    case SDLK_ESCAPE: return K::On;
    case SDLK_HOME: return K::Home;
    case SDLK_TAB: return K::Apps;
    case SDLK_PAGEUP: return K::Views;
    case SDLK_0:
    case SDLK_KP_0: return K::Num0;
    case SDLK_1:
    case SDLK_KP_1: return K::Num1;
    case SDLK_2:
    case SDLK_KP_2: return K::Num2;
    case SDLK_3:
    case SDLK_KP_3: return K::Num3;
    case SDLK_4:
    case SDLK_KP_4: return K::Num4;
    case SDLK_5:
    case SDLK_KP_5: return K::Num5;
    case SDLK_6:
    case SDLK_KP_6: return K::Num6;
    case SDLK_7:
    case SDLK_KP_7: return K::Num7;
    case SDLK_8:
    case SDLK_KP_8: return K::Num8;
    case SDLK_9:
    case SDLK_KP_9: return K::Num9;
    case SDLK_PERIOD:
    case SDLK_KP_PERIOD: return K::Dot;
    case SDLK_PLUS:
    case SDLK_EQUALS:
    case SDLK_KP_PLUS: return K::Plus;
    case SDLK_MINUS:
    case SDLK_KP_MINUS: return K::Subtraction;
    case SDLK_ASTERISK:
    case SDLK_KP_MULTIPLY: return K::Multiplication;
    case SDLK_SLASH:
    case SDLK_KP_DIVIDE: return K::Division;
    case SDLK_LEFTPAREN:
    case SDLK_LEFTBRACKET: return K::LeftBracket;
    case SDLK_RIGHTPAREN:
    case SDLK_RIGHTBRACKET: return K::RightBracket;
    case SDLK_COMMA: return K::Comma;
    case SDLK_CARET: return K::Xy;
    case SDLK_x: return K::XtPhiN;
    case SDLK_s: return K::Sin;
    case SDLK_c: return K::Cos;
    case SDLK_t: return K::Tan;
    case SDLK_l: return K::Ln;
    case SDLK_g: return K::Log;
    case SDLK_m: return K::Math;
    case SDLK_v: return K::Vars;
    case SDLK_a: return K::Alpha;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return K::Shift;
    case SDLK_n: return K::Num;
    case SDLK_p: return K::Plot;
    case SDLK_y: return K::Symb;
    case SDLK_b: return K::Abc;
    case SDLK_q: return K::X2;
    case SDLK_UNDERSCORE: return K::Negative;
    default: return K::None;
    }
}

constexpr char ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

constexpr bool ascii_ieq(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
    }
    return true;
}

struct KeyNameEntry {
    std::string_view name;
    flint::pal::Key key;
};

inline constexpr KeyNameEntry kKeyNames[] = {
    {"f1", flint::pal::Key::F1},
    {"f2", flint::pal::Key::F2},
    {"f3", flint::pal::Key::F3},
    {"f4", flint::pal::Key::F4},
    {"f5", flint::pal::Key::F5},
    {"f6", flint::pal::Key::F6},
    {"up", flint::pal::Key::Up},
    {"right", flint::pal::Key::Right},
    {"left", flint::pal::Key::Left},
    {"down", flint::pal::Key::Down},
    {"symb", flint::pal::Key::Symb},
    {"num", flint::pal::Key::Num},
    {"home", flint::pal::Key::Home},
    {"plot", flint::pal::Key::Plot},
    {"views", flint::pal::Key::Views},
    {"xtphin", flint::pal::Key::XtPhiN},
    {"x", flint::pal::Key::XtPhiN},
    {"vars", flint::pal::Key::Vars},
    {"apps", flint::pal::Key::Apps},
    {"abc", flint::pal::Key::Abc},
    {"backspace", flint::pal::Key::Backspace},
    {"bksp", flint::pal::Key::Backspace},
    {"del", flint::pal::Key::Backspace},
    {"sin", flint::pal::Key::Sin},
    {"math", flint::pal::Key::Math},
    {"tan", flint::pal::Key::Tan},
    {"ln", flint::pal::Key::Ln},
    {"log", flint::pal::Key::Log},
    {"x2", flint::pal::Key::X2},
    {"sq", flint::pal::Key::X2},
    {"cos", flint::pal::Key::Cos},
    {"leftbracket", flint::pal::Key::LeftBracket},
    {"lparen", flint::pal::Key::LeftBracket},
    {"(", flint::pal::Key::LeftBracket},
    {"rightbracket", flint::pal::Key::RightBracket},
    {"rparen", flint::pal::Key::RightBracket},
    {")", flint::pal::Key::RightBracket},
    {"division", flint::pal::Key::Division},
    {"div", flint::pal::Key::Division},
    {"/", flint::pal::Key::Division},
    {"comma", flint::pal::Key::Comma},
    {",", flint::pal::Key::Comma},
    {"xy", flint::pal::Key::Xy},
    {"pow", flint::pal::Key::Xy},
    {"^", flint::pal::Key::Xy},
    {"num0", flint::pal::Key::Num0},
    {"0", flint::pal::Key::Num0},
    {"num1", flint::pal::Key::Num1},
    {"1", flint::pal::Key::Num1},
    {"num2", flint::pal::Key::Num2},
    {"2", flint::pal::Key::Num2},
    {"num3", flint::pal::Key::Num3},
    {"3", flint::pal::Key::Num3},
    {"num4", flint::pal::Key::Num4},
    {"4", flint::pal::Key::Num4},
    {"num5", flint::pal::Key::Num5},
    {"5", flint::pal::Key::Num5},
    {"num6", flint::pal::Key::Num6},
    {"6", flint::pal::Key::Num6},
    {"num7", flint::pal::Key::Num7},
    {"7", flint::pal::Key::Num7},
    {"num8", flint::pal::Key::Num8},
    {"8", flint::pal::Key::Num8},
    {"num9", flint::pal::Key::Num9},
    {"9", flint::pal::Key::Num9},
    {"multiplication", flint::pal::Key::Multiplication},
    {"mul", flint::pal::Key::Multiplication},
    {"*", flint::pal::Key::Multiplication},
    {"alpha", flint::pal::Key::Alpha},
    {"subtraction", flint::pal::Key::Subtraction},
    {"sub", flint::pal::Key::Subtraction},
    {"-", flint::pal::Key::Subtraction},
    {"shift", flint::pal::Key::Shift},
    {"plus", flint::pal::Key::Plus},
    {"add", flint::pal::Key::Plus},
    {"+", flint::pal::Key::Plus},
    {"dot", flint::pal::Key::Dot},
    {".", flint::pal::Key::Dot},
    {"negative", flint::pal::Key::Negative},
    {"neg", flint::pal::Key::Negative},
    {"enter", flint::pal::Key::Enter},
    {"help", flint::pal::Key::Help},
    {"cas", flint::pal::Key::Cas},
    {"menu", flint::pal::Key::Menu},
    {"template", flint::pal::Key::Template},
    {"templ", flint::pal::Key::Template},
    {"eex", flint::pal::Key::Eex},
    {"space", flint::pal::Key::Space},
    {"prime_esc", flint::pal::Key::Esc},
};

constexpr flint::pal::Key parse_key_name(std::string_view name) noexcept {
    if (ascii_ieq(name, "on") || ascii_ieq(name, "esc")) {
        return flint::pal::Key::On;
    }
    for (const auto &entry : kKeyNames) {
        if (ascii_ieq(name, entry.name)) {
            return entry.key;
        }
    }
    return flint::pal::Key::None;
}

static_assert(parse_key_name("Enter") == flint::pal::Key::Enter);
static_assert(parse_key_name("SHIFT") == flint::pal::Key::Shift);
static_assert(parse_key_name("XtPhiN") == flint::pal::Key::XtPhiN);
static_assert(parse_key_name("ESC") == flint::pal::Key::On);
static_assert(parse_key_name("bogus") == flint::pal::Key::None);

bool mkdir_p(const std::string &path) {
    if (path.empty()) return false;
    std::string cur;
    if (path[0] == '/') {
        cur = "/";
    }
    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        size_t j = i;
        while (j < path.size() && path[j] != '/') ++j;
        if (!cur.empty() && cur.back() != '/') cur.push_back('/');
        cur.append(path, i, j - i);
        if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
            return false;
        }
        i = j;
    }
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool resolve_vfs_path(const char *path, std::string &out) {
    if (!path) return false;
    std::string rel;
    size_t i = 0;
    while (path[i] == '/') ++i;
    while (path[i] != '\0') {
        size_t j = i;
        while (path[j] != '\0' && path[j] != '/') ++j;
        const size_t len = j - i;
        if (len == 2 && path[i] == '.' && path[i + 1] == '.') {
            return false;  // block path traversal
        }
        if (!(len == 1 && path[i] == '.') && len > 0) {
            if (!rel.empty()) rel.push_back('/');
            rel.append(path + i, len);
        }
        i = j;
        while (path[i] == '/') ++i;
    }
    out = s_data_dir;
    if (!rel.empty()) {
        if (!out.empty() && out.back() != '/') out.push_back('/');
        out += rel;
    }
    return true;
}

constexpr flint::pal::fs::Status map_errno(int err) noexcept {
    switch (err) {
    case 0:      return flint::pal::fs::Status::Ok;
    case ENOENT:
    case ENOTDIR: return flint::pal::fs::Status::NoFile;
    case EACCES:
    case EPERM:
    case EROFS:  return flint::pal::fs::Status::Denied;
    case EINVAL: return flint::pal::fs::Status::Invalid;
    default:     return flint::pal::fs::Status::IoError;
    }
}

flint::pal::fs::Status remove_tree(const std::string &abs_path) {
    struct stat st{};
    if (::lstat(abs_path.c_str(), &st) != 0) {
        return map_errno(errno);
    }
    if (!S_ISDIR(st.st_mode)) {
        return (::unlink(abs_path.c_str()) == 0)
            ? flint::pal::fs::Status::Ok
            : map_errno(errno);
    }
    DIR *dp = ::opendir(abs_path.c_str());
    if (!dp) {
        return map_errno(errno);
    }
    while (struct dirent *de = ::readdir(dp)) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        std::string child = abs_path + "/" + de->d_name;
        flint::pal::fs::Status r = remove_tree(child);
        if (r != flint::pal::fs::Status::Ok) {
            ::closedir(dp);
            return r;
        }
    }
    ::closedir(dp);
    return (::rmdir(abs_path.c_str()) == 0)
        ? flint::pal::fs::Status::Ok
        : map_errno(errno);
}

struct DirState {
    DIR *dp;
    std::string base_path;
};

}  // namespace

// flint::pal implementation

namespace flint::pal {

namespace display {

uint8_t *framebuffer() {
    return s_fb.data();
}

void flush_rect(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {
    s_fb_dirty.store(true, std::memory_order_release);
    present_if_dirty();
}

void set_contrast(uint32_t) {}
void set_grayscale(bool enabled) {
    s_grayscale.store(enabled, std::memory_order_release);
    s_fb_dirty.store(true, std::memory_order_release);
}
void set_indicators(IndicatorState) {}

}  // namespace display

namespace input {

bool pop_event(KeyEvent &out) {
    std::lock_guard<std::mutex> lock(s_input_mutex);
    if (s_key_fifo.empty()) {
        return false;
    }
    out = s_key_fifo.front();
    s_key_fifo.pop_front();
    return true;
}

bool is_key_down(Key key) {
    const size_t idx = static_cast<size_t>(key);
    if (idx >= s_key_down.size()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_input_mutex);
    return s_key_down[idx];
}

void drain() {
    std::lock_guard<std::mutex> lock(s_input_mutex);
    s_key_fifo.clear();
}

}  // namespace input

namespace os {

uint32_t ticks_ms() {
    return now_ms();
}

void sleep_ms(uint32_t ms) {
    if (ms > 0U) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

void yield_tick() {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

void enter_critical() {
    s_crit_mutex.lock();
}

void exit_critical() {
    s_crit_mutex.unlock();
}

bool sem_init(BinarySem &sem, SemSlot slot) {
    if (!is_valid_slot(slot)) {
        sem.handle = nullptr;
        return false;
    }
    SemState &slot_ref = s_sems[static_cast<size_t>(slot)];
    {
        std::lock_guard<std::mutex> lock(slot_ref.m);
        slot_ref.signaled = false;
    }
    sem.handle = &slot_ref;
    return true;
}

void sem_destroy(BinarySem &sem) {
    if (sem.handle) {
        SemState *slot = static_cast<SemState *>(sem.handle);
        {
            std::lock_guard<std::mutex> lock(slot->m);
            slot->signaled = true;
        }
        slot->cv.notify_all();
    }
    sem.handle = nullptr;
}

void sem_give(BinarySem &sem) {
    if (!sem.handle) return;
    SemState *slot = static_cast<SemState *>(sem.handle);
    {
        std::lock_guard<std::mutex> lock(slot->m);
        slot->signaled = true;
    }
    slot->cv.notify_one();
}

bool sem_take(BinarySem &sem) {
    if (!sem.handle) return false;
    SemState *slot = static_cast<SemState *>(sem.handle);
    std::unique_lock<std::mutex> lock(slot->m);
    slot->cv.wait(lock, [slot]() {
        return slot->signaled || s_quit.load(std::memory_order_acquire);
    });
    if (!slot->signaled) {
        return false;
    }
    slot->signaled = false;
    return true;
}

bool start_cas_worker(void (*entry)(void *), void *arg) {
    if (s_cas_thread.joinable()) {
        return false;
    }
    s_cas_active.store(true, std::memory_order_release);
    s_cas_thread = std::thread([entry, arg]() {
        entry(arg);
        s_cas_active.store(false, std::memory_order_release);
    });
    return true;
}

void join_cas_worker() {
    if (s_cas_thread.joinable()) {
        s_cas_thread.join();
    }
    s_cas_active.store(false, std::memory_order_release);
}

void cas_worker_finish() {
    // Returning lets std::thread terminate cleanly so join_cas_worker() completes.
}

void *try_borrow_cas_scratch(size_t) {
    return nullptr;
}

void release_cas_scratch() {}

uint32_t task_count() {
    return s_cas_active.load(std::memory_order_acquire) ? 2U : 1U;
}

void print_task_stats() {}
void check_ui_suspend_point() {}

}  // namespace os

namespace fs {

bool is_mounted() {
    return s_fs_mounted;
}

Status mount() {
    if (mkdir_p(s_data_dir)) {
        s_fs_mounted = true;
        return Status::Ok;
    }
    s_fs_mounted = false;
    return Status::IoError;
}

Status format() {
    return Status::Denied;
}

Status sync_storage() {
    ::sync();
    return Status::Ok;
}

Status open(File &f, const char *path, OpenMode mode) {
    f.handle = nullptr;
    std::string abs;
    if (!resolve_vfs_path(path, abs)) {
        return Status::Invalid;
    }
    const char *flags = (mode == OpenMode::WriteCreate) ? "wb" : "rb";
    FILE *fp = ::fopen(abs.c_str(), flags);
    if (!fp) {
        return map_errno(errno);
    }
    f.handle = fp;
    return Status::Ok;
}

Status read(File &f, void *buf, uint32_t len, uint32_t *out_read) {
    if (out_read) *out_read = 0U;
    if (!f.handle) return Status::Invalid;
    FILE *fp = static_cast<FILE *>(f.handle);
    size_t n = ::fread(buf, 1, len, fp);
    if (out_read) *out_read = static_cast<uint32_t>(n);
    if (n < len && ::ferror(fp)) {
        return Status::IoError;
    }
    return Status::Ok;
}

Status write(File &f, const void *buf, uint32_t len, uint32_t *out_written) {
    if (out_written) *out_written = 0U;
    if (!f.handle) return Status::Invalid;
    FILE *fp = static_cast<FILE *>(f.handle);
    size_t n = ::fwrite(buf, 1, len, fp);
    if (out_written) *out_written = static_cast<uint32_t>(n);
    if (n < len && ::ferror(fp)) {
        return Status::IoError;
    }
    return Status::Ok;
}

Status seek(File &f, uint32_t offset) {
    if (!f.handle) return Status::Invalid;
    return (::fseek(static_cast<FILE *>(f.handle), static_cast<long>(offset), SEEK_SET) == 0)
        ? Status::Ok
        : map_errno(errno);
}

uint32_t size(const File &f) {
    if (!f.handle) return 0U;
    struct stat st{};
    if (::fstat(::fileno(static_cast<FILE *>(f.handle)), &st) != 0 || st.st_size < 0) {
        return 0U;
    }
    return static_cast<uint32_t>(st.st_size);
}

Status sync(File &f) {
    if (!f.handle) return Status::Invalid;
    FILE *fp = static_cast<FILE *>(f.handle);
    if (::fflush(fp) != 0) {
        return map_errno(errno);
    }
    if (::fsync(::fileno(fp)) != 0) {
        return map_errno(errno);
    }
    return Status::Ok;
}

Status close(File &f) {
    if (!f.handle) return Status::Ok;
    FILE *fp = static_cast<FILE *>(f.handle);
    f.handle = nullptr;
    return (::fclose(fp) == 0) ? Status::Ok : map_errno(errno);
}

bool exists(const char *path) {
    std::string abs;
    if (!resolve_vfs_path(path, abs)) return false;
    struct stat st{};
    return ::stat(abs.c_str(), &st) == 0;
}

Status remove(const char *path) {
    std::string abs;
    if (!resolve_vfs_path(path, abs)) return Status::Invalid;
    return (::unlink(abs.c_str()) == 0) ? Status::Ok : map_errno(errno);
}

Status remove_recursive(const char *path) {
    std::string abs;
    if (!resolve_vfs_path(path, abs)) return Status::Invalid;
    if (abs == s_data_dir) return Status::Denied;
    return remove_tree(abs);
}

Status mkdir(const char *path) {
    std::string abs;
    if (!resolve_vfs_path(path, abs)) return Status::Invalid;
    return (::mkdir(abs.c_str(), 0755) == 0) ? Status::Ok : map_errno(errno);
}

Status rename(const char *from, const char *to) {
    std::string abs_from;
    std::string abs_to;
    if (!resolve_vfs_path(from, abs_from) || !resolve_vfs_path(to, abs_to)) return Status::Invalid;
    struct stat st{};
    if (::lstat(abs_to.c_str(), &st) == 0) return Status::Denied;
    return (::rename(abs_from.c_str(), abs_to.c_str()) == 0) ? Status::Ok : map_errno(errno);
}

Status opendir(Dir &d, const char *path) {
    d.handle = nullptr;
    std::string abs;
    if (!resolve_vfs_path(path, abs)) return Status::Invalid;
    DIR *dp = ::opendir(abs.c_str());
    if (!dp) {
        return map_errno(errno);
    }
    DirState *ds = new (std::nothrow) DirState{dp, abs};
    if (!ds) {
        ::closedir(dp);
        return Status::IoError;
    }
    d.handle = ds;
    return Status::Ok;
}

Status readdir(Dir &d, Entry &out, bool *has_entry) {
    if (has_entry) *has_entry = false;
    if (!d.handle) return Status::Invalid;
    DirState *ds = static_cast<DirState *>(d.handle);
    for (;;) {
        errno = 0;
        struct dirent *de = ::readdir(ds->dp);
        if (!de) {
            return (errno == 0) ? Status::Ok : map_errno(errno);
        }
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        strncpy(out.name, de->d_name, sizeof(out.name) - 1U);
        out.name[sizeof(out.name) - 1U] = '\0';
        std::string full = ds->base_path + "/" + de->d_name;
        struct stat st{};
        if (::stat(full.c_str(), &st) == 0) {
            out.is_dir = S_ISDIR(st.st_mode);
            out.size = out.is_dir ? 0U : static_cast<uint32_t>(std::max<off_t>(0, st.st_size));
        } else {
            out.is_dir = false;
            out.size = 0U;
        }
        if (has_entry) *has_entry = true;
        return Status::Ok;
    }
}

Status closedir(Dir &d) {
    if (!d.handle) return Status::Ok;
    DirState *ds = static_cast<DirState *>(d.handle);
    d.handle = nullptr;
    int rc = ::closedir(ds->dp);
    delete ds;
    return (rc == 0) ? Status::Ok : map_errno(errno);
}

Status get_space(SpaceInfo &out) {
    out = {0U, 0U};
    if (!s_fs_mounted) return Status::NoFilesystem;
    struct statvfs st{};
    if (::statvfs(s_data_dir.c_str(), &st) != 0) {
        return map_errno(errno);
    }
    const uint64_t total_kb = (static_cast<uint64_t>(st.f_blocks) * st.f_frsize) / 1024U;
    const uint64_t free_kb = (static_cast<uint64_t>(st.f_bavail) * st.f_frsize) / 1024U;
    out.total_kb = static_cast<uint32_t>(std::min<uint64_t>(total_kb, UINT32_MAX));
    out.free_kb = static_cast<uint32_t>(std::min<uint64_t>(free_kb, UINT32_MAX));
    return Status::Ok;
}

}  // namespace fs

namespace power {

BatteryStatus battery_status() { return {0U, true, false}; }
uint32_t cpu_freq_mhz() { return 0U; }
int32_t core_temp_c() { return 0; }

uint32_t rtc_get_sec() {
    time_t now = ::time(nullptr);
    struct tm lt{};
    if (!::localtime_r(&now, &lt)) {
        return 0U;
    }
    return static_cast<uint32_t>(lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec);
}

void rtc_set_sec(uint32_t) {}
void set_power_policy(PowerPolicy) {}
void set_usb_charge(bool) {}
void perf_hint_acquire(PerfHint) {}
void perf_hint_release(PerfHint) {}
void perf_pulse_interactive() {}
PerfStatus perf_status() { return {}; }
size_t format_perf_detail(char *buf, size_t buf_size) {
    if (buf != nullptr && buf_size > 0U) buf[0] = '\0';
    return 0U;
}

void reboot() {
    s_quit.store(true, std::memory_order_release);
}

bool power_off() {
    s_quit.store(true, std::memory_order_release);
    return true;
}

bool standby() { return false; }

bool should_quit() {
    return s_quit.load(std::memory_order_acquire);
}

}  // namespace power

namespace sysinfo {

void get_mem_stats(MemStats &out) {
    out = {};
#if defined(__GLIBC__)
    struct mallinfo2 mi = mallinfo2();
    out.heap_used_bytes = static_cast<uint32_t>(std::min<size_t>(mi.uordblks, UINT32_MAX));
#endif
    out.heap_total_bytes = 0U;  // Unbounded host heap
}

void set_swap_enabled(bool) {}

size_t format_heap_detail(char *buf, size_t buf_size) {
    if (buf != nullptr && buf_size > 0U) buf[0] = '\0';
    return 0U;
}

CasSlabRegion get_cas_slab() {
    return {nullptr, nullptr, nullptr, nullptr};
}

void poll_events() {
    const uint32_t t = now_ms();

    for (auto &sk : s_script_keys) {
        if (!sk.pressed_sent && t >= sk.press_ms) {
            sk.pressed_sent = true;
            push_key_event(sk.key, true);
        }
        if (!sk.released_sent && t >= sk.release_ms) {
            sk.released_sent = true;
            push_key_event(sk.key, false);
        }
    }

    for (auto &st : s_script_touches) {
        if (!st.down_sent && t >= st.down_ms) {
            st.down_sent = true;
            push_touch_event(flint::pal::TouchKind::Down, st.x, st.y);
        }
        if (!st.up_sent && t >= st.up_ms) {
            st.up_sent = true;
            push_touch_event(flint::pal::TouchKind::Up, st.x, st.y);
        }
    }

    if (s_sdl_video_ok) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                s_quit.store(true, std::memory_order_release);
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                flint::pal::Key k = map_sdl_key(ev.key.keysym.sym);
                if (k != flint::pal::Key::None) {
                    push_key_event(k, true);
                }
            } else if (ev.type == SDL_KEYUP) {
                flint::pal::Key k = map_sdl_key(ev.key.keysym.sym);
                if (k != flint::pal::Key::None) {
                    push_key_event(k, false);
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                s_mouse_down = true;
                push_touch_event(flint::pal::TouchKind::Down,
                                 ev.button.x / s_win_scale, ev.button.y / s_win_scale);
            } else if (ev.type == SDL_MOUSEMOTION && s_mouse_down) {
                push_touch_event(flint::pal::TouchKind::Move,
                                 ev.motion.x / s_win_scale, ev.motion.y / s_win_scale);
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                s_mouse_down = false;
                push_touch_event(flint::pal::TouchKind::Up,
                                 ev.button.x / s_win_scale, ev.button.y / s_win_scale);
            }
        }
        present_if_dirty();
    }

    if (s_headless_ms > 0U && t >= s_headless_ms) {
        s_quit.store(true, std::memory_order_release);
    }
}

}  // namespace sysinfo

namespace touch {

bool pop_event(TouchEvent &out) {
    std::lock_guard<std::mutex> lock(s_touch_mutex);
    if (s_touch_fifo.empty()) return false;
    out = s_touch_fifo.front();
    s_touch_fifo.pop_front();
    return true;
}

void drain() {
    std::lock_guard<std::mutex> lock(s_touch_mutex);
    s_touch_fifo.clear();
}

}  // namespace touch

}  // namespace flint::pal

// Host runner helpers called by main_sdl2.cpp

namespace flint::sdl2 {

bool add_script_key(uint32_t at_ms, std::string_view key_name, uint32_t dur_ms) {
    const flint::pal::Key k = parse_key_name(key_name);
    if (k == flint::pal::Key::None) {
        fprintf(stderr, "flintos-sdl2: unknown key name '%.*s'\n",
                static_cast<int>(key_name.size()), key_name.data() ? key_name.data() : "");
        return false;
    }
    s_script_keys.push_back({at_ms, at_ms + dur_ms, k, false, false});
    return true;
}

bool add_script_touch(uint32_t at_ms, int x, int y, uint32_t dur_ms) {
    if (x < 0 || x >= LCD_PIX_W || y < 0 || y >= LCD_PIX_H) {
        fprintf(stderr, "flintos-sdl2: touch (%d,%d) out of bounds %dx%d\n",
                x, y, LCD_PIX_W, LCD_PIX_H);
        return false;
    }
    s_script_touches.push_back({at_ms, at_ms + dur_ms,
                                static_cast<int16_t>(x), static_cast<int16_t>(y), false, false});
    return true;
}

bool init(int scale, std::string_view data_dir, uint32_t headless_ms) {
    s_fb.fill(0xFFU);
    s_start_time = std::chrono::steady_clock::now();
    s_headless_ms = headless_ms;
    s_quit.store(false, std::memory_order_release);
    if (!data_dir.empty()) {
        s_data_dir.assign(data_dir);
    }
    if (!mkdir_p(s_data_dir)) {
        fprintf(stderr, "flintos-sdl2: warning: cannot create data dir '%s'\n", s_data_dir.c_str());
        s_fs_mounted = false;
    } else {
        s_fs_mounted = true;
    }

    if (scale < 1) scale = 1;
    s_win_scale = scale;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        if (headless_ms > 0U) {
            s_sdl_video_ok = false;
            return true;
        }
        fprintf(stderr, "flintos-sdl2: SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    char win_title[64];
    snprintf(win_title, sizeof(win_title), "FlintOS (%s)", flint::pal::caps().platform_name);
    s_window = SDL_CreateWindow(
        win_title,
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        LCD_PIX_W * scale,
        LCD_PIX_H * scale,
        SDL_WINDOW_SHOWN
    );
    if (!s_window) {
        if (headless_ms > 0U) {
            s_sdl_video_ok = false;
            return true;
        }
        fprintf(stderr, "flintos-sdl2: SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_renderer) {
        s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!s_renderer) {
        if (headless_ms > 0U) {
            SDL_DestroyWindow(s_window);
            s_window = nullptr;
            s_sdl_video_ok = false;
            return true;
        }
        fprintf(stderr, "flintos-sdl2: SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(s_window);
        s_window = nullptr;
        SDL_Quit();
        return false;
    }

    s_texture = SDL_CreateTexture(
        s_renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        LCD_PIX_W,
        LCD_PIX_H
    );
    if (!s_texture) {
        SDL_DestroyRenderer(s_renderer);
        SDL_DestroyWindow(s_window);
        s_renderer = nullptr;
        s_window = nullptr;
        if (headless_ms > 0U) {
            s_sdl_video_ok = false;
            return true;
        }
        fprintf(stderr, "flintos-sdl2: SDL_CreateTexture failed: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    s_sdl_video_ok = true;
    s_fb_dirty.store(true, std::memory_order_release);
    present_if_dirty();
    return true;
}

bool save_pgm(std::string_view path) {
    if (path.empty()) return false;
    const std::string path_str(path);
    FILE *fp = ::fopen(path_str.c_str(), "wb");
    if (!fp) {
        fprintf(stderr, "flintos-sdl2: failed to open '%s' for PGM output\n", path_str.c_str());
        return false;
    }
    fprintf(fp, "P5\n%u %u\n255\n", static_cast<unsigned>(LCD_PIX_W), static_cast<unsigned>(LCD_PIX_H));
    std::array<uint8_t, LCD_PIX_W> row{};
    std::lock_guard<std::mutex> lock(s_fb_mutex);
    for (uint32_t y = 0; y < LCD_PIX_H; ++y) {
        const uint8_t *src = &s_fb[y * kFbStride];
        if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
            const auto *s16 = reinterpret_cast<const uint16_t *>(src);
            for (uint32_t x = 0; x < LCD_PIX_W; ++x) {
                const uint16_t px = s16[x];
                const uint32_t r = ((px >> 11) & 0x1FU) * 255U / 31U;
                const uint32_t g = ((px >> 5) & 0x3FU) * 255U / 63U;
                const uint32_t b = (px & 0x1FU) * 255U / 31U;
                row[x] = static_cast<uint8_t>((r * 77U + g * 150U + b * 29U) >> 8);
            }
        } else if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp) {
            for (uint32_t x = 0; x < LCD_PIX_W; ++x) {
                row[x] = (src[x >> 3] & (0x80U >> (x & 7U))) ? 255U : 0U;
            }
        } else {
            for (uint32_t x = 0; x < LCD_PIX_W; x += 2U) {
                const uint8_t byte = src[x >> 1];
                row[x]      = static_cast<uint8_t>((byte >> 4) * 17U);
                row[x + 1U] = static_cast<uint8_t>((byte & 0x0FU) * 17U);
            }
        }
        ::fwrite(row.data(), 1, row.size(), fp);
    }
    ::fclose(fp);
    return true;
}

bool save_ppm(std::string_view path) {
    if (path.empty()) return false;
    const std::string path_str(path);
    FILE *fp = ::fopen(path_str.c_str(), "wb");
    if (!fp) {
        fprintf(stderr, "flintos-sdl2: failed to open '%s' for PPM output\n", path_str.c_str());
        return false;
    }
    fprintf(fp, "P6\n%u %u\n255\n", static_cast<unsigned>(LCD_PIX_W), static_cast<unsigned>(LCD_PIX_H));
    std::array<uint8_t, static_cast<size_t>(LCD_PIX_W) * 3U> row{};
    std::lock_guard<std::mutex> lock(s_fb_mutex);
    for (uint32_t y = 0; y < LCD_PIX_H; ++y) {
        const uint8_t *src = &s_fb[y * kFbStride];
        for (uint32_t x = 0; x < LCD_PIX_W; ++x) {
            uint8_t r = 0, g = 0, b = 0;
            if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Rgb565) {
                const uint16_t px = reinterpret_cast<const uint16_t *>(src)[x];
                r = static_cast<uint8_t>(((px >> 11) & 0x1FU) * 255U / 31U);
                g = static_cast<uint8_t>(((px >> 5) & 0x3FU) * 255U / 63U);
                b = static_cast<uint8_t>((px & 0x1FU) * 255U / 31U);
                if (s_grayscale.load(std::memory_order_relaxed)) {
                    const uint8_t y = static_cast<uint8_t>((r * 77U + g * 150U + b * 29U) >> 8);
                    r = g = b = y;
                }
            } else if constexpr (flint::pal::display::kFormat == flint::pal::PixelFormat::Mono1bpp) {
                const uint8_t v = (src[x >> 3] & (0x80U >> (x & 7U))) ? 255U : 0U;
                r = g = b = v;
            } else {
                const uint8_t byte = src[x >> 1];
                const uint8_t v = static_cast<uint8_t>(((x & 1U) ? (byte & 0x0FU) : (byte >> 4)) * 17U);
                r = g = b = v;
            }
            row[x * 3U + 0U] = r;
            row[x * 3U + 1U] = g;
            row[x * 3U + 2U] = b;
        }
        ::fwrite(row.data(), 1, row.size(), fp);
    }
    ::fclose(fp);
    return true;
}

void shutdown() {
    s_quit.store(true, std::memory_order_release);
    for (auto &slot : s_sems) {
        {
            std::lock_guard<std::mutex> lock(slot.m);
            slot.signaled = true;
        }
        slot.cv.notify_all();
    }
    if (s_cas_thread.joinable()) {
        s_cas_thread.join();
    }
    if (s_texture) { SDL_DestroyTexture(s_texture); s_texture = nullptr; }
    if (s_renderer) { SDL_DestroyRenderer(s_renderer); s_renderer = nullptr; }
    if (s_window) { SDL_DestroyWindow(s_window); s_window = nullptr; }
    if (s_sdl_video_ok) {
        SDL_Quit();
        s_sdl_video_ok = false;
    }
}

}  // namespace flint::sdl2
