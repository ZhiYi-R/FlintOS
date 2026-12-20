#include "fs_delete.h"

#include <stddef.h>
#include <string.h>

#define FS_DEL_MAX_DEPTH 8
#define FS_DEL_PATH_MAX  256

typedef struct {
    DIR dir;
    UINT base_len;
} FsDelFrame;

FRESULT FS_DeleteIntFile(TCHAR *path) {
    if (path == NULL) {
        return FR_INVALID_PARAMETER;
    }

    UINT root_len = 0;
    while (root_len < FS_DEL_PATH_MAX && path[root_len] != '\0') {
        root_len++;
    }
    if (root_len == FS_DEL_PATH_MAX) {
        return FR_INVALID_NAME;
    }

    FsDelFrame *frames = (FsDelFrame *)ff_memalloc(sizeof(FsDelFrame) * FS_DEL_MAX_DEPTH);
    FILINFO *fno = (FILINFO *)ff_memalloc(sizeof(FILINFO));
    if (frames == NULL || fno == NULL) {
        if (frames != NULL) ff_memfree(frames);
        if (fno != NULL) ff_memfree(fno);
        return FR_NOT_ENOUGH_CORE;
    }

    int depth = 0;
    FRESULT res = f_opendir(&frames[0].dir, path);
    if (res != FR_OK) {
        ff_memfree(fno);
        ff_memfree(frames);
        return res;
    }

    frames[0].base_len = root_len;

    while (depth >= 0) {
        res = f_readdir(&frames[depth].dir, fno);
        if (res != FR_OK || fno->fname[0] == '\0') {
            (void)f_closedir(&frames[depth].dir);
            path[frames[depth].base_len] = '\0';
            depth--;
            if (depth >= 0 && res == FR_OK) {
                /* Child directory emptied; unlink it before resuming parent */
                res = f_unlink(path);
                if (res != FR_OK && res != FR_DENIED) {
                    break;
                }
                path[frames[depth].base_len] = '\0';
            }
            if (res != FR_OK) {
                break;
            }
            continue;
        }

        if (strcmp(fno->fname, ".") == 0 || strcmp(fno->fname, "..") == 0) {
            continue;
        }

        UINT base = frames[depth].base_len;
        UINT name_len = (UINT)strlen(fno->fname);
        if (base + 1U + name_len + 1U >= FS_DEL_PATH_MAX) {
            res = FR_INVALID_NAME;
            break;
        }
        path[base] = '/';
        memcpy(&path[base + 1U], fno->fname, name_len + 1U);

        if ((fno->fattrib & AM_DIR) != 0U) {
            if (depth + 1 >= FS_DEL_MAX_DEPTH) {
                res = FR_DENIED;
                break;
            }
            res = f_opendir(&frames[depth + 1].dir, path);
            if (res != FR_OK) {
                break;
            }
            depth++;
            frames[depth].base_len = base + 1U + name_len;
        } else {
            res = f_unlink(path);
            path[base] = '\0';
            if (res != FR_OK && res != FR_DENIED) {
                break;
            }
        }
    }

    while (depth >= 0) {
        (void)f_closedir(&frames[depth].dir);
        depth--;
    }
    path[root_len] = '\0';

    ff_memfree(fno);
    ff_memfree(frames);
    return res;
}

FRESULT FS_DeleteFolderOrFile(TCHAR *path) {
    FRESULT res;
    res = FS_DeleteIntFile(path);

    if (res == FR_OK) {
        res = f_unlink(path);

    } else if (FR_NO_PATH == res) {
        res = f_unlink(path);

    }

    return res;
}
