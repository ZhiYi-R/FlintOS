/**
 * @file Core/ui/UI_Language.h
 * @brief Runtime bilingual string selector (English / Simplified Chinese)
 */

#pragma once

#include "SystemConfig.h"
#include "UI_English.h"
#include "UI_Chinese.h"

static inline bool ui_is_zh(void) {
    return config_get_language() == LANG_CHINESE;
}

static inline const char *ui_tr(const char *en, const char *zh) {
    return ui_is_zh() ? zh : en;
}

#define UI_APP_TITLE          ui_tr(UI_APP_TITLE_EN, UI_APP_TITLE_CN)

#define UI_TAB_APPS           ui_tr(UI_TAB_APPS_EN, UI_TAB_APPS_CN)
#define UI_TAB_FILES          ui_tr(UI_TAB_FILES_EN, UI_TAB_FILES_CN)
#define UI_TAB_TERM           ui_tr(UI_TAB_TERM_EN, UI_TAB_TERM_CN)
#define UI_TAB_SYS            ui_tr(UI_TAB_SYS_EN, UI_TAB_SYS_CN)
#define UI_TAB_SET            ui_tr(UI_TAB_SET_EN, UI_TAB_SET_CN)
#define UI_TAB_INFO           ui_tr(UI_TAB_INFO_EN, UI_TAB_INFO_CN)

#define UI_SK_TOP             ui_tr(UI_SK_TOP_EN, UI_SK_TOP_CN)
#define UI_SK_PGUP            ui_tr(UI_SK_PGUP_EN, UI_SK_PGUP_CN)
#define UI_SK_PGDN            ui_tr(UI_SK_PGDN_EN, UI_SK_PGDN_CN)
#define UI_SK_BACK            ui_tr(UI_SK_BACK_EN, UI_SK_BACK_CN)
#define UI_SK_DONE            ui_tr(UI_SK_DONE_EN, UI_SK_DONE_CN)

#define UI_YES                ui_tr(UI_YES_EN, UI_YES_CN)
#define UI_NO                 ui_tr(UI_NO_EN, UI_NO_CN)

#define UI_APP_CALC           ui_tr(UI_APP_CALC_EN, UI_APP_CALC_CN)
#define UI_APP_3D             ui_tr(UI_APP_3D_EN, UI_APP_3D_CN)
#define UI_APP_EE             ui_tr(UI_APP_EE_EN, UI_APP_EE_CN)
#define UI_APP_SOLVER         ui_tr(UI_APP_SOLVER_EN, UI_APP_SOLVER_CN)
#define UI_APP_MATRIX         ui_tr(UI_APP_MATRIX_EN, UI_APP_MATRIX_CN)
#define UI_APP_PROB           ui_tr(UI_APP_PROB_EN, UI_APP_PROB_CN)
#define UI_APP_REF            ui_tr(UI_APP_REF_EN, UI_APP_REF_CN)
#define UI_APP_FILES          ui_tr(UI_APP_FILES_EN, UI_APP_FILES_CN)
#define UI_APP_SUB_EE         ui_tr(UI_APP_SUB_EE_EN, UI_APP_SUB_EE_CN)
#define UI_APP_SUB_SOLVER     ui_tr(UI_APP_SUB_SOLVER_EN, UI_APP_SUB_SOLVER_CN)
#define UI_APP_SUB_MATRIX     ui_tr(UI_APP_SUB_MATRIX_EN, UI_APP_SUB_MATRIX_CN)
#define UI_APP_SUB_PROB       ui_tr(UI_APP_SUB_PROB_EN, UI_APP_SUB_PROB_CN)
#define UI_APP_SUB_REF        ui_tr(UI_APP_SUB_REF_EN, UI_APP_SUB_REF_CN)
#define UI_APP_SUB_FILES      ui_tr(UI_APP_SUB_FILES_EN, UI_APP_SUB_FILES_CN)
#define UI_APP_PENDING        ui_tr(UI_APP_PENDING_EN, UI_APP_PENDING_CN)
#define UI_APPS_SUB_CAS       ui_tr(UI_APPS_SUB_CAS_EN, UI_APPS_SUB_CAS_CN)
#define UI_APPS_SUB_3D        ui_tr(UI_APPS_SUB_3D_EN, UI_APPS_SUB_3D_CN)
#define UI_CALC_RUNNING       ui_tr(UI_CALC_RUNNING_EN, UI_CALC_RUNNING_CN)
#define UI_CALC_CANCELLING    ui_tr(UI_CALC_CANCELLING_EN, UI_CALC_CANCELLING_CN)
#define UI_CALC_CANCEL_HINT   ui_tr(UI_CALC_CANCEL_HINT_EN, UI_CALC_CANCEL_HINT_CN)
#define UI_CALC_WAIT          ui_tr(UI_CALC_WAIT_EN, UI_CALC_WAIT_CN)

#define UI_FILES_ITEMS        ui_tr(UI_FILES_ITEMS_EN, UI_FILES_ITEMS_CN)
#define UI_FILES_EMPTY        ui_tr(UI_FILES_EMPTY_EN, UI_FILES_EMPTY_CN)
#define UI_FILES_NO_FS        ui_tr(UI_FILES_NO_FS_EN, UI_FILES_NO_FS_CN)
#define UI_FILES_READ_ERR     ui_tr(UI_FILES_READ_ERR_EN, UI_FILES_READ_ERR_CN)
#define UI_FILES_PATH_LONG    ui_tr(UI_FILES_PATH_LONG_EN, UI_FILES_PATH_LONG_CN)
#define UI_FILES_DELETE_ERR   ui_tr(UI_FILES_DELETE_ERR_EN, UI_FILES_DELETE_ERR_CN)
#define UI_FILES_OOM          ui_tr(UI_FILES_OOM_EN, UI_FILES_OOM_CN)
#define UI_DEL_FILE_TITLE     ui_tr(UI_DEL_FILE_TITLE_EN, UI_DEL_FILE_TITLE_CN)
#define UI_DEL_DIR_TITLE      ui_tr(UI_DEL_DIR_TITLE_EN, UI_DEL_DIR_TITLE_CN)
#define UI_DEL_CONFIRM_HINT   ui_tr(UI_DEL_CONFIRM_HINT_EN, UI_DEL_CONFIRM_HINT_CN)
#define UI_WAIT_TEXT          ui_tr(UI_WAIT_TEXT_EN, UI_WAIT_TEXT_CN)
#define UI_VIEWER_EMPTY       ui_tr(UI_VIEWER_EMPTY_EN, UI_VIEWER_EMPTY_CN)
#define UI_VIEWER_ERR         ui_tr(UI_VIEWER_ERR_EN, UI_VIEWER_ERR_CN)
#define UI_VIEWER_PREVIEW_FMT ui_tr(UI_VIEWER_PREVIEW_FMT_EN, UI_VIEWER_PREVIEW_FMT_CN)

#define UI_SYS_RAM            ui_tr(UI_SYS_RAM_EN, UI_SYS_RAM_CN)
#define UI_SYS_ZRAM           ui_tr(UI_SYS_ZRAM_EN, UI_SYS_ZRAM_CN)
#define UI_SYS_DISK           ui_tr(UI_SYS_DISK_EN, UI_SYS_DISK_CN)
#define UI_SYS_CPU            ui_tr(UI_SYS_CPU_EN, UI_SYS_CPU_CN)
#define UI_SYS_TEMP           ui_tr(UI_SYS_TEMP_EN, UI_SYS_TEMP_CN)
#define UI_SYS_BATT           ui_tr(UI_SYS_BATT_EN, UI_SYS_BATT_CN)
#define UI_SYS_HEAP           ui_tr(UI_SYS_HEAP_EN, UI_SYS_HEAP_CN)
#define UI_SYS_NA             ui_tr(UI_SYS_NA_EN, UI_SYS_NA_CN)

#define UI_SET_LANG           ui_tr(UI_SET_LANG_EN, UI_SET_LANG_CN)
#define UI_LANG_NAME          ui_tr(UI_LANG_NAME_EN, UI_LANG_NAME_CN)
#define UI_SET_PWR            ui_tr(UI_SET_PWR_EN, UI_SET_PWR_CN)
#define UI_SET_PWR_OFF        ui_tr(UI_SET_PWR_OFF_EN, UI_SET_PWR_OFF_CN)
#define UI_SET_PWR_MAX        ui_tr(UI_SET_PWR_MAX_EN, UI_SET_PWR_MAX_CN)
#define UI_SET_PWR_SAVE       ui_tr(UI_SET_PWR_SAVE_EN, UI_SET_PWR_SAVE_CN)
#define UI_SET_PWR_LOW        ui_tr(UI_SET_PWR_LOW_EN, UI_SET_PWR_LOW_CN)
#define UI_SET_CONTRAST       ui_tr(UI_SET_CONTRAST_EN, UI_SET_CONTRAST_CN)
#define UI_SET_THEME          ui_tr(UI_SET_THEME_EN, UI_SET_THEME_CN)
#define UI_SET_THEME_COLOR    ui_tr(UI_SET_THEME_COLOR_EN, UI_SET_THEME_COLOR_CN)
#define UI_SET_THEME_GRAY     ui_tr(UI_SET_THEME_GRAY_EN, UI_SET_THEME_GRAY_CN)
#define UI_SET_AUTOOFF        ui_tr(UI_SET_AUTOOFF_EN, UI_SET_AUTOOFF_CN)
#define UI_SET_AUTOOFF_FMT    ui_tr(UI_SET_AUTOOFF_FMT_EN, UI_SET_AUTOOFF_FMT_CN)
#define UI_SET_SWAP           ui_tr(UI_SET_SWAP_EN, UI_SET_SWAP_CN)
#define UI_SET_SWAP_REBOOT    ui_tr(UI_SET_SWAP_REBOOT_EN, UI_SET_SWAP_REBOOT_CN)
#define UI_SET_AUTO_CAS       ui_tr(UI_SET_AUTO_CAS_EN, UI_SET_AUTO_CAS_CN)
#define UI_SET_CLOCK          ui_tr(UI_SET_CLOCK_EN, UI_SET_CLOCK_CN)
#define UI_SET_CHARGE         ui_tr(UI_SET_CHARGE_EN, UI_SET_CHARGE_CN)
#define UI_SET_LOCKED_OFF     ui_tr(UI_SET_LOCKED_OFF_EN, UI_SET_LOCKED_OFF_CN)

#define UI_POWER_OFF_TITLE    ui_tr(UI_POWER_OFF_TITLE_EN, UI_POWER_OFF_TITLE_CN)
#define UI_SHUTDOWN_MSG       ui_tr(UI_SHUTDOWN_MSG_EN, UI_SHUTDOWN_MSG_CN)
#define UI_SYNC_FAIL_MSG      ui_tr(UI_SYNC_FAIL_MSG_EN, UI_SYNC_FAIL_MSG_CN)
#define UI_RETRY_CANCEL       ui_tr(UI_RETRY_CANCEL_EN, UI_RETRY_CANCEL_CN)
#define UI_STORAGE_TITLE      ui_tr(UI_STORAGE_TITLE_EN, UI_STORAGE_TITLE_CN)
#define UI_STORAGE_MODAL      ui_tr(UI_STORAGE_MODAL_EN, UI_STORAGE_MODAL_CN)
#define UI_FS_UNINIT          ui_tr(UI_FS_UNINIT_EN, UI_FS_UNINIT_CN)
#define UI_FS_PRESS_FMT       ui_tr(UI_FS_PRESS_FMT_EN, UI_FS_PRESS_FMT_CN)
#define UI_FS_MOUNT_ERR       ui_tr(UI_FS_MOUNT_ERR_EN, UI_FS_MOUNT_ERR_CN)
#define UI_FS_RETRY_SKIP      ui_tr(UI_FS_RETRY_SKIP_EN, UI_FS_RETRY_SKIP_CN)
#define UI_FS_FORMATTING      ui_tr(UI_FS_FORMATTING_EN, UI_FS_FORMATTING_CN)
#define UI_FS_FMT_OOM         ui_tr(UI_FS_FMT_OOM_EN, UI_FS_FMT_OOM_CN)
#define UI_FS_FMT_FAIL        ui_tr(UI_FS_FMT_FAIL_EN, UI_FS_FMT_FAIL_CN)

#define UI_INFO_PROJECT       ui_tr(UI_INFO_PROJECT_EN, UI_INFO_PROJECT_CN)
