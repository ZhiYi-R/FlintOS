#pragma once

#include "ff.h"

#ifdef __cplusplus
extern "C" {
#endif

FRESULT FS_DeleteIntFile(TCHAR *path);
FRESULT FS_DeleteFolderOrFile(TCHAR *path);

#ifdef __cplusplus
}
#endif
