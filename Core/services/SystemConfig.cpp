/**
 * @file Core/services/SystemConfig.cpp
 * @brief Persistent dual-slot system configuration.
 */

#include "SystemConfig.h"
#include "pal/caps.hpp"
#include "pal/display.hpp"
#include "pal/fs.hpp"
#include "pal/os.hpp"
#include "pal/power.hpp"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace pfs = flint::pal::fs;
namespace pos = flint::pal::os;
inline constexpr auto kContrast = flint::pal::display::kSpec.contrast;

static SystemConfig g_config = {};
static pos::BinarySem g_config_lock{};
static bool g_config_lock_inited = false;
static bool g_config_needs_sync = false;
static bool g_config_slot_known = false;
static uint32_t g_last_generation = 0U;
static int g_last_slot = -1;
static char g_config_io_buf[512];

static void config_lock(void) {
    if (!g_config_lock_inited) {
        pos::CriticalGuard guard;
        if (!g_config_lock_inited) {
            if (pos::sem_init(g_config_lock, pos::SemSlot::SystemConfig)) {
                pos::sem_give(g_config_lock);
                g_config_lock_inited = true;
            }
        }
    }
    if (g_config_lock_inited) {
        (void)pos::sem_take(g_config_lock);
    }
}

static void config_unlock(void) {
    if (g_config_lock_inited) {
        pos::sem_give(g_config_lock);
    }
}

static int find_json_value(const char *json, const char *key, char *value, int max_len) {
    if (json == NULL || key == NULL || value == NULL || max_len <= 1) {
        return -1;
    }

    char search_key[64];
    int key_len = snprintf(search_key, sizeof(search_key), "\"%s\"", key);
    if (key_len <= 0 || static_cast<size_t>(key_len) >= sizeof(search_key)) {
        return -1;
    }

    const char *key_pos = strstr(json, search_key);
    if (key_pos == NULL) {
        return -1;
    }

    const char *value_start = key_pos + static_cast<size_t>(key_len);
    while (isspace(static_cast<unsigned char>(*value_start))) {
        value_start++;
    }
    if (*value_start++ != ':') {
        return -1;
    }
    while (*value_start != '\0' && isspace(static_cast<unsigned char>(*value_start))) {
        value_start++;
    }

    if (*value_start == '"') {
        value_start++;
        const char *value_end = strchr(value_start, '"');
        if (value_end == NULL) {
            return -1;
        }
        size_t len = static_cast<size_t>(value_end - value_start);
        if (len >= static_cast<size_t>(max_len)) {
            return -1;
        }
        memcpy(value, value_start, len);
        value[len] = '\0';
        return 0;
    } else {
        const char *value_end = value_start;
        while (*value_end != '\0' &&
               *value_end != ',' &&
               *value_end != '}' &&
               *value_end != ']' &&
               !isspace(static_cast<unsigned char>(*value_end))) {
            value_end++;
        }
        size_t len = static_cast<size_t>(value_end - value_start);
        if (len == 0U || len >= static_cast<size_t>(max_len)) {
            return -1;
        }
        memcpy(value, value_start, len);
        value[len] = '\0';
        return 0;
    }
}

static bool valid_display_digits(long n) {
    return n == 0 || n == 6 || n == 9 || n == 12 || n == 13;
}

static pfs::Status read_config_file(const char *path, SystemConfig *config, uint32_t *generation) {
    pfs::File file{};
    pfs::Status res = pfs::open(file, path, pfs::OpenMode::Read);
    if (res != pfs::Status::Ok) {
        return res;
    }

    uint32_t size = pfs::size(file);
    uint32_t bytes_read = 0;
    if (size > 0 && size < sizeof(g_config_io_buf)) {
        res = pfs::read(file, g_config_io_buf, size, &bytes_read);
    }
    pfs::Status close_res = pfs::close(file);
    if (res != pfs::Status::Ok || close_res != pfs::Status::Ok) {
        return res != pfs::Status::Ok ? res : close_res;
    }
    if (bytes_read == 0 || bytes_read != size ||
        memchr(g_config_io_buf, '\0', bytes_read) != NULL) {
        return pfs::Status::Invalid;
    }
    g_config_io_buf[bytes_read] = '\0';

    const char *json = g_config_io_buf;
    while (isspace(static_cast<unsigned char>(*json))) {
        ++json;
    }
    while (bytes_read > 0 && isspace(static_cast<unsigned char>(g_config_io_buf[bytes_read - 1]))) {
        --bytes_read;
    }
    if (bytes_read < 2 || *json != '{' || g_config_io_buf[bytes_read - 1] != '}') {
        return pfs::Status::Invalid;
    }

    char value[32];
    *generation = 0;
    bool versioned = find_json_value(json, "generation", value, sizeof(value)) == 0;
    if (!versioned && strstr(json, "\"generation\"") != NULL) {
        return pfs::Status::Invalid;
    }
    if (versioned) {
        char *end = NULL;
        errno = 0;
        unsigned long number = strtoul(value, &end, 10);
        if (!isdigit(static_cast<unsigned char>(value[0])) || *end != '\0' ||
            errno == ERANGE || number > UINT32_MAX) {
            return pfs::Status::Invalid;
        }
        *generation = static_cast<uint32_t>(number);
    }

    unsigned fields = 0;
    unsigned core_fields = 0;
    if (find_json_value(json, "language", value, sizeof(value)) == 0) {
        char *end = NULL;
        long lang = strtol(value, &end, 10);
        if (end == value || *end != '\0') {
            return pfs::Status::Invalid;
        }
        config->language = (lang == LANG_CHINESE) ? LANG_CHINESE : LANG_ENGLISH;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "power_save", value, sizeof(value)) == 0) {
        if (value[0] == '\0' || value[1] != '\0') {
            return pfs::Status::Invalid;
        }
        char mode = value[0];
        config->power_save = (mode == ' ' || mode == 'S' || mode == 'L') ? mode : DEFAULT_POWER_SAVE;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "enable_charge", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return pfs::Status::Invalid;
        }
        if constexpr (flint::pal::caps().has_usb_charge) {
            config->enable_charge = (strcmp(value, "true") == 0);
        } else {
            config->enable_charge = false;
        }
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "enable_mem_swap", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return pfs::Status::Invalid;
        }
        config->enable_mem_swap = strcmp(value, "true") == 0;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "auto_khicas", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return pfs::Status::Invalid;
        }
        config->auto_start = (strcmp(value, "true") == 0) ? AUTO_START_CALC : AUTO_START_OFF;
        ++fields;
    } else if (strstr(json, "\"auto_khicas\"") != NULL) {
        return pfs::Status::Invalid;
    }
    if (find_json_value(json, "auto_start", value, sizeof(value)) == 0) {
        char *end = NULL;
        long mode = strtol(value, &end, 10);
        if (end == value || *end != '\0' || mode < 0 || mode > 2) {
            return pfs::Status::Invalid;
        }
        config->auto_start = (mode == AUTO_START_OFF) ? AUTO_START_OFF : AUTO_START_CALC;
        ++fields;
    } else if (strstr(json, "\"auto_start\"") != NULL) {
        return pfs::Status::Invalid;
    }
    if (find_json_value(json, "contrast", value, sizeof(value)) == 0) {
        char *end = NULL;
        long c = strtol(value, &end, 10);
        if (end != value && *end == '\0' && c >= kContrast.min && c <= kContrast.max) {
            config->contrast = static_cast<int>(c);
        }
    }
    if (find_json_value(json, "auto_off_min", value, sizeof(value)) == 0) {
        char *end = NULL;
        long m = strtol(value, &end, 10);
        if (end != value && *end == '\0' && (m == 0 || m == 5 || m == 10 || m == 15)) {
            config->auto_off_min = static_cast<int>(m);
        }
    }
    if (find_json_value(json, "calc_deg", value, sizeof(value)) == 0) {
        config->calc_deg = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "calc_approx", value, sizeof(value)) == 0) {
        config->calc_approx = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "calc_pretty", value, sizeof(value)) == 0) {
        config->calc_pretty = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "calc_natural", value, sizeof(value)) == 0) {
        config->calc_natural = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "calc_digits", value, sizeof(value)) == 0) {
        char *end = NULL;
        long n = strtol(value, &end, 10);
        if (end != value && *end == '\0' && valid_display_digits(n)) {
            config->calc_digits = static_cast<uint8_t>(n);
        }
    }
    if (find_json_value(json, "calc_scientific", value, sizeof(value)) == 0) {
        config->calc_scientific = strcmp(value, "true") == 0;
    }
    if (find_json_value(json, "grayscale", value, sizeof(value)) == 0) {
        config->grayscale = (strcmp(value, "true") == 0);
    }

    return fields != 0 && (!versioned || (core_fields == 4 && fields >= 4)) ? pfs::Status::Ok : pfs::Status::Invalid;
}

static const char *const config_slots[] = {CONFIG_FILE_PATH, CONFIG_BACKUP_FILE_PATH};

static pfs::Status read_config_slots(SystemConfig *config, uint32_t *generation, int *latest_slot) {
    int slot = -1;
    uint32_t latest = 0;
    pfs::Status error = pfs::Status::Ok;

    for (int i = 0; i < 2; ++i) {
        SystemConfig candidate = g_config;
        uint32_t number = 0;
        pfs::Status res = read_config_file(config_slots[i], &candidate, &number);
        if (res == pfs::Status::Ok) {
            uint32_t distance = number - latest;
            if (slot < 0 || (distance != 0 && distance < UINT32_C(0x80000000))) {
                latest = number;
                slot = i;
                if (config != NULL) {
                    *config = candidate;
                }
            }
        } else if (res != pfs::Status::NoFile && res != pfs::Status::Invalid) {
            error = res;
        }
    }
    *latest_slot = slot;
    *generation = latest;
    return error;
}

extern "C" {

void config_reset_to_default(void) {
    config_lock();
    g_config.language = DEFAULT_LANGUAGE;
    g_config.power_save = DEFAULT_POWER_SAVE;
    g_config.enable_charge = DEFAULT_ENABLE_CHARGE;
    g_config.charging = false;
    g_config.enable_mem_swap = DEFAULT_ENABLE_MEM_SWAP;
    g_config.mem_swap = false;
    g_config.auto_start = DEFAULT_AUTO_START;
    g_config.contrast = kContrast.def;
    g_config.auto_off_min = DEFAULT_AUTO_OFF_MIN;
    g_config.calc_deg = DEFAULT_CALC_DEG;
    g_config.calc_approx = DEFAULT_CALC_APPROX;
    g_config.calc_pretty = DEFAULT_CALC_PRETTY;
    g_config.calc_natural = DEFAULT_CALC_NATURAL;
    g_config.calc_digits = 0;
    g_config.calc_scientific = false;
    g_config.grayscale = DEFAULT_GRAYSCALE;
    g_config.dirty = false;
    config_unlock();
}

void config_init(void) {
    config_reset_to_default();
    config_load();
}

void config_load(void) {
    if (!pfs::is_mounted()) {
        return;
    }

    config_lock();
    SystemConfig config = g_config;
    uint32_t generation = 0;
    int slot = -1;
    pfs::Status res = read_config_slots(&config, &generation, &slot);
    /* Recover a staged .tmp config file left by an interrupted save. */
    if (slot >= 0 || (res == pfs::Status::Ok && read_config_file(CONFIG_TMP_FILE_PATH, &config, &generation) == pfs::Status::Ok)) {
        config.dirty = false;
        g_config = config;
        g_last_generation = generation;
        g_last_slot = slot;
        g_config_slot_known = true;
    } else if (res == pfs::Status::Ok) {
        /* Migrate legacy ExistOS config if no FlintOS config exists yet. */
        uint32_t legacy_gen = 0;
        if (read_config_file(LEGACY_CONFIG_FILE_PATH, &config, &legacy_gen) == pfs::Status::Ok ||
            read_config_file(LEGACY_CONFIG_BACKUP_FILE_PATH, &config, &legacy_gen) == pfs::Status::Ok) {
            config.dirty = true;
            g_config = config;
            g_last_generation = 0;
            g_last_slot = -1;
            g_config_slot_known = false;
        }
    }
    config_unlock();
}

void config_save(void) {
    if (!pfs::is_mounted()) {
        return;
    }

    config_lock();
    if (!g_config.dirty) {
        config_unlock();
        return;
    }

    if (g_config_needs_sync && pfs::sync_storage() != pfs::Status::Ok) {
        config_unlock();
        return;
    }
    uint32_t generation = g_last_generation;
    int slot = g_last_slot;
    if (!g_config_slot_known) {
        if (read_config_slots(NULL, &generation, &slot) != pfs::Status::Ok) {
            config_unlock();
            return;
        }
        g_last_generation = generation;
        g_last_slot = slot;
        g_config_slot_known = true;
    }

    bool persist_charge = false;
    if constexpr (flint::pal::caps().has_usb_charge) {
        persist_charge = g_config.enable_charge;
    }

    int json_len = snprintf(
        g_config_io_buf,
        sizeof(g_config_io_buf),
        "{\n"
        "  \"generation\": %" PRIu32 ",\n"
        "  \"language\": %d,\n"
        "  \"power_save\": \"%c\",\n"
        "  \"enable_charge\": %s,\n"
        "  \"enable_mem_swap\": %s,\n"
        "  \"auto_start\": %d,\n"
        "  \"contrast\": %d,\n"
        "  \"auto_off_min\": %d,\n"
        "  \"calc_deg\": %s,\n"
        "  \"calc_approx\": %s,\n"
        "  \"calc_pretty\": %s,\n"
        "  \"calc_natural\": %s,\n"
        "  \"calc_digits\": %u,\n"
        "  \"calc_scientific\": %s,\n"
        "  \"grayscale\": %s\n"
        "}\n",
        generation + 1U,
        g_config.language,
        g_config.power_save,
        persist_charge ? "true" : "false",
        g_config.enable_mem_swap ? "true" : "false",
        g_config.auto_start,
        g_config.contrast,
        g_config.auto_off_min,
        g_config.calc_deg ? "true" : "false",
        g_config.calc_approx ? "true" : "false",
        g_config.calc_pretty ? "true" : "false",
        g_config.calc_natural ? "true" : "false",
        static_cast<unsigned>(g_config.calc_digits),
        g_config.calc_scientific ? "true" : "false",
        g_config.grayscale ? "true" : "false"
    );

    if (json_len <= 0 || static_cast<size_t>(json_len) >= sizeof(g_config_io_buf)) {
        config_unlock();
        return;
    }

    int next_slot = (slot == 0) ? 1 : 0;
    const char *path = config_slots[next_slot];
    g_config_needs_sync = true;
    pfs::File file{};
    pfs::Status res = pfs::open(file, path, pfs::OpenMode::WriteCreate);
    if (res != pfs::Status::Ok) {
        config_unlock();
        return;
    }

    uint32_t bytes_written = 0;
    res = pfs::write(file, g_config_io_buf, static_cast<uint32_t>(json_len), &bytes_written);
    if (res == pfs::Status::Ok && bytes_written == static_cast<uint32_t>(json_len)) {
        res = pfs::sync(file);
    }
    pfs::Status close_res = pfs::close(file);

    if (res == pfs::Status::Ok && close_res == pfs::Status::Ok && bytes_written == static_cast<uint32_t>(json_len)) {
        g_config_needs_sync = false;
        g_config.dirty = false;
        g_last_generation = generation + 1U;
        g_last_slot = next_slot;
    }
    config_unlock();
}

void config_flush_if_dirty(void) {
    config_save();
}

SystemConfig *config_get(void) {
    return &g_config;
}

int config_get_language(void) {
    config_lock();
    int v = g_config.language;
    config_unlock();
    return v;
}

void config_set_language(int lang) {
    int normalized = (lang == LANG_CHINESE) ? LANG_CHINESE : LANG_ENGLISH;
    config_lock();
    if (g_config.language != normalized) {
        g_config.language = normalized;
        g_config.dirty = true;
    }
    config_unlock();
}

char config_get_power_save(void) {
    config_lock();
    char v = g_config.power_save;
    config_unlock();
    return v;
}

void config_set_power_save(char mode) {
    if (mode != ' ' && mode != 'S' && mode != 'L') {
        return;
    }
    config_lock();
    if (g_config.power_save != mode) {
        g_config.power_save = mode;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_enable_charge(void) {
    if constexpr (flint::pal::caps().has_usb_charge) {
        config_lock();
        bool v = g_config.enable_charge;
        config_unlock();
        return v;
    } else {
        return false;
    }
}

void config_set_enable_charge(bool enable) {
    if constexpr (flint::pal::caps().has_usb_charge) {
        config_lock();
        if (g_config.enable_charge != enable) {
            g_config.enable_charge = enable;
            g_config.dirty = true;
        }
        config_unlock();
    } else {
        config_lock();
        g_config.enable_charge = false;
        g_config.charging = false;
        config_unlock();
        flint::pal::power::set_usb_charge(false);
    }
}

bool config_get_charging(void) {
    if constexpr (flint::pal::caps().has_usb_charge) {
        config_lock();
        bool v = g_config.charging;
        config_unlock();
        return v;
    } else {
        return false;
    }
}

void config_set_charging(bool charging) {
    config_lock();
    if constexpr (flint::pal::caps().has_usb_charge) {
        g_config.charging = charging;
    } else {
        g_config.charging = false;
    }
    config_unlock();
}

bool config_get_enable_mem_swap(void) {
    config_lock();
    bool v = g_config.enable_mem_swap;
    config_unlock();
    return v;
}

void config_set_enable_mem_swap(bool enable) {
    config_lock();
    if (g_config.enable_mem_swap != enable) {
        g_config.enable_mem_swap = enable;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_auto_start(void) {
    config_lock();
    int v = g_config.auto_start;
    config_unlock();
    return v;
}

void config_set_auto_start(int mode) {
    int normalized = (mode == AUTO_START_OFF) ? AUTO_START_OFF : AUTO_START_CALC;
    config_lock();
    if (g_config.auto_start != normalized) {
        g_config.auto_start = normalized;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_contrast(void) {
    config_lock();
    int v = g_config.contrast;
    config_unlock();
    return v;
}

void config_set_contrast(int contrast) {
    contrast = kContrast.clamp(contrast);
    config_lock();
    if (g_config.contrast != contrast) {
        g_config.contrast = contrast;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_auto_off_min(void) {
    config_lock();
    int v = g_config.auto_off_min;
    config_unlock();
    return v;
}

void config_set_auto_off_min(int minutes) {
    if (minutes != 0 && minutes != 5 && minutes != 10 && minutes != 15) {
        return;
    }
    config_lock();
    if (g_config.auto_off_min != minutes) {
        g_config.auto_off_min = minutes;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_deg(void) {
    config_lock();
    bool v = g_config.calc_deg;
    config_unlock();
    return v;
}

void config_set_calc_deg(bool deg) {
    config_lock();
    if (g_config.calc_deg != deg) {
        g_config.calc_deg = deg;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_approx(void) {
    config_lock();
    bool v = g_config.calc_approx;
    config_unlock();
    return v;
}

void config_set_calc_approx(bool approx) {
    config_lock();
    if (g_config.calc_approx != approx) {
        g_config.calc_approx = approx;
        g_config.dirty = true;
    }
    config_unlock();
}

uint8_t config_get_calc_digits(void) {
    config_lock();
    uint8_t value = g_config.calc_digits;
    config_unlock();
    return value;
}

bool config_get_calc_scientific(void) {
    config_lock();
    bool value = g_config.calc_scientific;
    config_unlock();
    return value;
}

void config_set_calc_display(uint8_t digits, bool scientific) {
    if (!valid_display_digits(digits)) return;
    config_lock();
    if (g_config.calc_digits != digits || g_config.calc_scientific != scientific) {
        g_config.calc_digits = digits;
        g_config.calc_scientific = scientific;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_pretty(void) {
    config_lock();
    bool v = g_config.calc_pretty;
    config_unlock();
    return v;
}

void config_set_calc_pretty(bool pretty) {
    config_lock();
    if (g_config.calc_pretty != pretty) {
        g_config.calc_pretty = pretty;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_natural(void) {
    config_lock();
    bool v = g_config.calc_natural;
    config_unlock();
    return v;
}

void config_set_calc_natural(bool natural) {
    config_lock();
    if (g_config.calc_natural != natural) {
        g_config.calc_natural = natural;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_grayscale(void) {
    config_lock();
    bool v = g_config.grayscale;
    config_unlock();
    return v;
}

void config_set_grayscale(bool grayscale) {
    config_lock();
    if (g_config.grayscale != grayscale) {
        g_config.grayscale = grayscale;
        g_config.dirty = true;
    }
    config_unlock();
}

}  // extern "C"
