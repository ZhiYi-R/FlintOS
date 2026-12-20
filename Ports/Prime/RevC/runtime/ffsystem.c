/**
 * @file Ports/Prime/RevC/runtime/ffsystem.c
 * @brief FatFs OS allocator and FreeRTOS mutex hooks for HP Prime Rev.C.
 */
#include "ff.h"

#include <stdlib.h>

#if FF_USE_LFN == 3
void *ff_memalloc(UINT msize) {
    return malloc(msize);
}

void ff_memfree(void *mblock) {
    free(mblock);
}
#endif

#if FF_FS_REENTRANT
int ff_cre_syncobj(BYTE vol, FF_SYNC_t *sobj) {
    (void)vol;
    *sobj = xSemaphoreCreateMutex();
    return (*sobj != NULL) ? 1 : 0;
}

int ff_del_syncobj(FF_SYNC_t sobj) {
    vSemaphoreDelete(sobj);
    return 1;
}

int ff_req_grant(FF_SYNC_t sobj) {
    return (xSemaphoreTake(sobj, FF_FS_TIMEOUT) == pdTRUE) ? 1 : 0;
}

void ff_rel_grant(FF_SYNC_t sobj) {
    xSemaphoreGive(sobj);
}
#endif
