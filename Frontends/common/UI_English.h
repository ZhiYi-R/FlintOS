/**
 * @file Core/ui/UI_English.h
 * @brief English UI strings
 */

#pragma once

#define UI_APP_TITLE_EN             "FlintOS"

/* Top-level 6-key tabs */
#define UI_TAB_APPS_EN              "Apps"
#define UI_TAB_FILES_EN             "Files"
#define UI_TAB_TERM_EN              "Term"
#define UI_TAB_SYS_EN               "Sys"
#define UI_TAB_SET_EN               "Set"
#define UI_TAB_INFO_EN              "Info"

/* Contextual softkeys */
#define UI_SK_TOP_EN                "Top"
#define UI_SK_PGUP_EN               "PgUp"
#define UI_SK_PGDN_EN               "PgDn"
#define UI_SK_BACK_EN               "Back"
#define UI_SK_DONE_EN               "Done"

/* Common */
#define UI_YES_EN                   "Yes"
#define UI_NO_EN                    "No"

/* Home launcher */
#define UI_APP_CALC_EN              "Calc"
#define UI_APP_3D_EN                "3D Plot"
#define UI_APP_EE_EN                "EE Lab"
#define UI_APP_SOLVER_EN            "Solver"
#define UI_APP_MATRIX_EN            "Matrix"
#define UI_APP_PROB_EN              "Prob"
#define UI_APP_REF_EN               "Ref"
#define UI_APP_FILES_EN             "Files"
#define UI_APP_SUB_EE_EN            "Bode/Block"
#define UI_APP_SUB_SOLVER_EN        "Poly/Lin/ODE"
#define UI_APP_SUB_MATRIX_EN        "M1-M9/Eig"
#define UI_APP_SUB_PROB_EN          "Q/Dist/Test"
#define UI_APP_SUB_REF_EN           "Hex/dB/Const"
#define UI_APP_SUB_FILES_EN         "Disk/View"
#define UI_APP_PENDING_EN           "Not yet installed"
#define UI_APPS_SUB_CAS_EN          "[%s] CAS"
#define UI_APPS_SUB_3D_EN           "[2] z=f(x,y)"
#define UI_CALC_RUNNING_EN          "Calc running   |   %s: resume"
#define UI_CALC_CANCELLING_EN       "Calc: cancelling..."
#define UI_CALC_CANCEL_HINT_EN      "%s: cancel  |  Open apps when done"
#define UI_CALC_WAIT_EN             "Please wait"

/* File manager & text viewer */
#define UI_FILES_ITEMS_EN           "items"
#define UI_FILES_EMPTY_EN           "Empty folder"
#define UI_FILES_NO_FS_EN           "Storage not mounted"
#define UI_FILES_READ_ERR_EN        "Unable to read folder"
#define UI_FILES_PATH_LONG_EN       "Path is too long"
#define UI_FILES_DELETE_ERR_EN      "Delete failed"
#define UI_FILES_OOM_EN             "Not enough memory"
#define UI_DEL_FILE_TITLE_EN        "Delete File"
#define UI_DEL_DIR_TITLE_EN         "Delete Folder"
#define UI_DEL_CONFIRM_HINT_EN      "[%s] Delete  [%s] Cancel"
#define UI_WAIT_TEXT_EN             "Please wait..."
#define UI_VIEWER_EMPTY_EN          "(Empty file)"
#define UI_VIEWER_ERR_EN            "Unable to preview file"
#define UI_VIEWER_PREVIEW_FMT_EN    "[Preview: first 4K of %s]"

/* System dashboard */
#define UI_SYS_RAM_EN               "RAM"
#define UI_SYS_ZRAM_EN              "ZRAM"
#define UI_SYS_DISK_EN              "Disk"
#define UI_SYS_CPU_EN               "CPU"
#define UI_SYS_TEMP_EN              "Temp"
#define UI_SYS_BATT_EN              "Batt"
#define UI_SYS_HEAP_EN              "Heap"
#define UI_SYS_NA_EN                "N/A"

/* Settings */
#define UI_SET_LANG_EN              "Language"
#define UI_LANG_NAME_EN             "English"
#define UI_SET_PWR_EN               "Power Save"
#define UI_SET_PWR_OFF_EN           "Off"
#define UI_SET_PWR_MAX_EN           "Max"
#define UI_SET_PWR_SAVE_EN          "Auto (S)"
#define UI_SET_PWR_LOW_EN           "Eco (L)"
#define UI_SET_CONTRAST_EN          "LCD Contrast"
#define UI_SET_THEME_EN             "Display Theme"
#define UI_SET_THEME_COLOR_EN       "Color"
#define UI_SET_THEME_GRAY_EN        "Grayscale"
#define UI_SET_AUTOOFF_EN           "Auto Off"
#define UI_SET_AUTOOFF_FMT_EN       "%um"
#define UI_SET_SWAP_EN              "Memory Swap"
#define UI_SET_SWAP_REBOOT_EN       "Reboot"
#define UI_SET_AUTO_CAS_EN          "Auto Start"
#define UI_SET_CLOCK_EN             "Clock"
#define UI_SET_CHARGE_EN            "USB Charge"
#define UI_SET_LOCKED_OFF_EN        "Locked OFF"

/* Shutdown & storage */
#define UI_POWER_OFF_TITLE_EN       "Power Off"
#define UI_SHUTDOWN_MSG_EN          "Shutting down..."
#define UI_SYNC_FAIL_MSG_EN         "Storage sync failed"
#define UI_RETRY_CANCEL_EN          "[%s] Retry  [%s] Cancel"
#define UI_STORAGE_TITLE_EN         "FlintOS Storage"
#define UI_STORAGE_MODAL_EN         "Storage"
#define UI_FS_UNINIT_EN             "Storage is not initialized."
#define UI_FS_PRESS_FMT_EN          "Press [F2] to format."
#define UI_FS_MOUNT_ERR_EN          "Storage mount error (%d)."
#define UI_FS_RETRY_SKIP_EN         "[%s] Retry   [F6] Skip"
#define UI_FS_FORMATTING_EN         "Formatting..."
#define UI_FS_FMT_OOM_EN            "Format OOM!"
#define UI_FS_FMT_FAIL_EN           "Format failed (%d)."

/* About */
#define UI_INFO_PROJECT_EN          "FlintOS (based on ExistOS)"
