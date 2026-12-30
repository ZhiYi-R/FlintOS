/**
 * @file Core/ui/UI_Chinese.h
 * @brief Simplified Chinese UI strings (UTF-8)
 */

#pragma once

#define UI_APP_TITLE_CN             "FlintOS"

/* Top-level 6-key tabs (2 chars = 24px, fits 40px softkey cleanly) */
#define UI_TAB_APPS_CN              "应用"
#define UI_TAB_FILES_CN             "文件"
#define UI_TAB_TERM_CN              "终端"
#define UI_TAB_SYS_CN               "系统"
#define UI_TAB_SET_CN               "设置"
#define UI_TAB_INFO_CN              "关于"

/* Contextual softkeys */
#define UI_SK_TOP_CN                "顶部"
#define UI_SK_PGUP_CN               "上页"
#define UI_SK_PGDN_CN               "下页"
#define UI_SK_BACK_CN               "返回"
#define UI_SK_DONE_CN               "完成"

/* Common */
#define UI_YES_CN                   "是"
#define UI_NO_CN                    "否"

/* Home launcher */
#define UI_APP_CALC_CN              "计算"
#define UI_APP_3D_CN                "三维"
#define UI_APP_EE_CN                "电子工程"
#define UI_APP_SOLVER_CN            "求解"
#define UI_APP_MATRIX_CN            "矩阵"
#define UI_APP_PROB_CN              "概率统计"
#define UI_APP_REF_CN               "工程速查"
#define UI_APP_FILES_CN             "文件"
#define UI_APP_SUB_EE_CN            "框图/控制"
#define UI_APP_SUB_SOLVER_CN        "方程/ODE"
#define UI_APP_SUB_MATRIX_CN        "M槽/特征值"
#define UI_APP_SUB_PROB_CN          "分布/Q函数"
#define UI_APP_SUB_REF_CN           "进制/dB"
#define UI_APP_SUB_FILES_CN         "磁盘浏览"
#define UI_APP_PENDING_CN           "模块开发中"
#define UI_APPS_SUB_CAS_CN          "符号与绘图"
#define UI_APPS_SUB_3D_CN           "三维曲面"
#define UI_CALC_RUNNING_CN          "计算中 | %s:返回"
#define UI_CALC_CANCELLING_CN       "正在取消计算..."
#define UI_CALC_CANCEL_HINT_CN      "%s:取消 | 完成后切换应用"
#define UI_CALC_WAIT_CN             "请稍候"

/* File manager & text viewer */
#define UI_FILES_ITEMS_CN           "项"
#define UI_FILES_EMPTY_CN           "空文件夹"
#define UI_FILES_NO_FS_CN           "存储未挂载"
#define UI_FILES_READ_ERR_CN        "无法读取目录"
#define UI_FILES_PATH_LONG_CN       "路径过长"
#define UI_FILES_DELETE_ERR_CN      "删除失败"
#define UI_FILES_OOM_CN             "内存不足"
#define UI_DEL_FILE_TITLE_CN        "删除文件"
#define UI_DEL_DIR_TITLE_CN         "删除文件夹"
#define UI_DEL_CONFIRM_HINT_CN      "[%s]删除  [%s]取消"
#define UI_WAIT_TEXT_CN             "请稍候..."
#define UI_VIEWER_EMPTY_CN          "(空文件)"
#define UI_VIEWER_ERR_CN            "无法预览文件"
#define UI_VIEWER_PREVIEW_FMT_CN    "[仅预览前 4K: %s]"

/* System dashboard */
#define UI_SYS_RAM_CN               "内存"
#define UI_SYS_ZRAM_CN              "压缩内存"
#define UI_SYS_DISK_CN              "存储空间"
#define UI_SYS_CPU_CN               "CPU"
#define UI_SYS_TEMP_CN              "温度"
#define UI_SYS_BATT_CN              "电池"
#define UI_SYS_HEAP_CN              "堆"
#define UI_SYS_NA_CN                "未挂载"

/* Settings */
#define UI_SET_LANG_CN              "语言"
#define UI_LANG_NAME_CN             "中文"
#define UI_SET_PWR_CN               "省电模式"
#define UI_SET_PWR_OFF_CN           "关"
#define UI_SET_PWR_MAX_CN           "性能"
#define UI_SET_PWR_SAVE_CN          "自动调频 (S)"
#define UI_SET_PWR_LOW_CN           "低功耗 (L)"
#define UI_SET_CONTRAST_CN          "屏幕对比度"
#define UI_SET_THEME_CN             "显示主题"
#define UI_SET_THEME_COLOR_CN       "彩色"
#define UI_SET_THEME_GRAY_CN        "灰度"
#define UI_SET_AUTOOFF_CN           "自动关机"
#define UI_SET_AUTOOFF_FMT_CN       "%u分钟"
#define UI_SET_SWAP_CN              "虚拟内存"
#define UI_SET_SWAP_REBOOT_CN       "需重启"
#define UI_SET_AUTO_CAS_CN          "开机自启"
#define UI_SET_CLOCK_CN             "系统时间"
#define UI_SET_CHARGE_CN            "USB 充电"
#define UI_SET_LOCKED_OFF_CN        "已锁定"

/* Shutdown & storage */
#define UI_POWER_OFF_TITLE_CN       "关机"
#define UI_SHUTDOWN_MSG_CN          "正在关机..."
#define UI_SYNC_FAIL_MSG_CN         "存储同步失败"
#define UI_RETRY_CANCEL_CN          "[%s]重试  [%s]取消"
#define UI_STORAGE_TITLE_CN         "FlintOS 存储"
#define UI_STORAGE_MODAL_CN         "存储"
#define UI_FS_UNINIT_CN             "文件系统未初始化"
#define UI_FS_PRESS_FMT_CN          "按 [F2] 键格式化"
#define UI_FS_MOUNT_ERR_CN          "挂载失败 (%d)"
#define UI_FS_RETRY_SKIP_CN         "[%s]重试  [F6]跳过"
#define UI_FS_FORMATTING_CN         "正在格式化..."
#define UI_FS_FMT_OOM_CN            "内存不足!"
#define UI_FS_FMT_FAIL_CN           "格式化失败 (%d)"

/* About */
#define UI_INFO_PROJECT_CN          "FlintOS 固件 (基于ExistOS)"
