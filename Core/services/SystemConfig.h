/**
 * @file Core/services/SystemConfig.h
 * @brief Persistent dual-slot system configuration
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Configuration file paths (dual-slot crash-safe rotation) */
#define CONFIG_FILE_PATH               "/flintos_config.json"
#define CONFIG_TMP_FILE_PATH           "/flintos_config.tmp"
#define CONFIG_BACKUP_FILE_PATH        "/flintos_config.bak"
/* Legacy ExistOS config slots (read-only migration fallback) */
#define LEGACY_CONFIG_FILE_PATH        "/existos_config.json"
#define LEGACY_CONFIG_BACKUP_FILE_PATH "/existos_config.bak"

/* Language constants */
#define LANG_ENGLISH            0
#define LANG_CHINESE            1

/* Auto-start mode on boot */
#define AUTO_START_OFF          0
#define AUTO_START_CALC         1

/* Configuration defaults */
#define DEFAULT_LANGUAGE        LANG_CHINESE
#define DEFAULT_POWER_SAVE      'S'  /* ' ' = off, 'S' = save (WFI + idle clock), 'L' = low power */
#define DEFAULT_ENABLE_CHARGE   false
#define DEFAULT_ENABLE_MEM_SWAP false
#define DEFAULT_AUTO_START      AUTO_START_CALC
#define DEFAULT_AUTO_OFF_MIN    10
#define DEFAULT_CALC_DEG        false
#define DEFAULT_CALC_APPROX     false
#define DEFAULT_CALC_PRETTY     true
#define DEFAULT_CALC_NATURAL    true
#define DEFAULT_GRAYSCALE       false

typedef struct {
    int language;           /* UI language (LANG_ENGLISH / LANG_CHINESE) */
    char power_save;        /* Power save mode (' ' = off, 'S' = save, 'L' = low) */
    bool enable_charge;     /* USB charging enable (locked false when !flint::pal::caps().has_usb_charge) */
    bool charging;          /* Runtime charging state (not persisted) */
    bool enable_mem_swap;   /* Enable memory swap */
    bool mem_swap;          /* Runtime memory swap status */
    uint8_t calc_digits;    /* 0 follows Giac (default 12), or a fixed display cap */
    bool calc_scientific;   /* Force scientific notation for scalar decimal results */
    int auto_start;         /* Boot auto-start mode (AUTO_START_OFF / AUTO_START_CALC) */
    int contrast;           /* LCD contrast (bounds defined by DisplaySpec::contrast) */
    int auto_off_min;       /* Auto power-off timeout in minutes (0=Off, 5, 10, 15) */
    bool calc_deg;          /* Persisted Calc angle mode (false=RAD, true=DEG) */
    bool calc_approx;       /* Persisted Calc numeric mode (false=EXACT, true=DEC) */
    bool calc_pretty;       /* Persisted Calc inline 2D natural display (default true) */
    bool calc_natural;      /* Persisted Calc 2D natural input editor (default true) */
    bool grayscale;         /* Grayscale display theme for RGB565 ports */
    bool dirty;             /* Modified since last save */
} SystemConfig;

void config_init(void);
void config_load(void);
void config_save(void);
void config_flush_if_dirty(void);
void config_reset_to_default(void);
SystemConfig *config_get(void);

int config_get_language(void);
void config_set_language(int lang);
char config_get_power_save(void);
void config_set_power_save(char mode);
bool config_get_enable_charge(void);
void config_set_enable_charge(bool enable);
bool config_get_charging(void);
void config_set_charging(bool charging);
bool config_get_enable_mem_swap(void);
void config_set_enable_mem_swap(bool enable);
int config_get_auto_start(void);
void config_set_auto_start(int mode);
int config_get_contrast(void);
void config_set_contrast(int contrast);
int config_get_auto_off_min(void);
void config_set_auto_off_min(int minutes);
bool config_get_calc_deg(void);
void config_set_calc_deg(bool deg);
bool config_get_calc_approx(void);
void config_set_calc_approx(bool approx);
uint8_t config_get_calc_digits(void);
bool config_get_calc_scientific(void);
void config_set_calc_display(uint8_t digits, bool scientific);
bool config_get_calc_pretty(void);
void config_set_calc_pretty(bool pretty);
bool config_get_calc_natural(void);
void config_set_calc_natural(bool natural);
bool config_get_grayscale(void);
void config_set_grayscale(bool grayscale);

#ifdef __cplusplus
}
#endif
