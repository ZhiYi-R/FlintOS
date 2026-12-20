/**
 * @file Ports/hp39gii/runtime/SystemFs.cpp
 * @brief Filesystem initialization and mount state
 */

#include <stdio.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"

#include "SysConf.h"
#include "sys_llapi.h"

#if FS_TYPE == FS_FATFS
    #include "ff.h"
#else
    #error "Only FatFs is supported"
#endif

#include "SystemFs.h"

static volatile bool g_fs_mounted = false;
static FATFS g_fatfs;

extern "C" {

void *GetFsObj(void) {
    return static_cast<void *>(&g_fatfs);
}

bool SystemFSIsMounted(void) {
    return g_fs_mounted;
}

void SystemFSSetMounted(bool mounted) {
    g_fs_mounted = mounted;
}

void SystemFSInit(void) {
    if (g_fs_mounted) {
        return;
    }
    FRESULT fres = f_mount(&g_fatfs, FS_FLASH_PATH, 1);
    if (fres == FR_OK) {
        g_fs_mounted = true;
        printf("FATFS mounted successfully.\n");
    } else {
        g_fs_mounted = false;
        printf("FATFS initial mount returned %d (UI checkFS will handle format).\n", static_cast<int>(fres));
    }
}

void SystemFSDeInit(void) {
    if (g_fs_mounted) {
        (void)f_mount(NULL, FS_FLASH_PATH, 0);
        (void)ll_flash_sync();
        g_fs_mounted = false;
    }
}

}  // extern "C"
