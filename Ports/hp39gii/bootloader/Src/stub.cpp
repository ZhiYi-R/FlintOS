/**
 * @file Ports/hp39gii/bootloader/Src/stub.cpp
 * @brief Newlib stubs for bootloader
 */

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <sys/types.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "stmp_board.hpp"
#include "stmp_uartdbg.hpp"
#include "tusb.h"

#undef errno

extern "C" {

extern int errno;
extern unsigned int __HEAP_START;

static uint8_t *heap = nullptr;

caddr_t _sbrk(int incr) {
    if (heap == nullptr) {
        heap = reinterpret_cast<uint8_t *>(&__HEAP_START);
    }
    uint8_t *prev_heap = heap;
    if (reinterpret_cast<uintptr_t>(heap) + static_cast<uintptr_t>(incr) > HEAP_END) {
        printf("!!!!OOM!!!\n");
        portBoardReset();
        return nullptr;
    }
    heap += incr;

    return reinterpret_cast<caddr_t>(prev_heap);
}

size_t xPortGetFreeHeapSize(void) {
    return HEAP_END - reinterpret_cast<uintptr_t>(heap);
}

int _close_r(struct _reent *pReent, int fd) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _execve_r(struct _reent *pReent, const char *filename, char *const *argv, char *const *envp) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fcntl_r(struct _reent *pReent, int fd, int cmd, int arg) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fork_r(struct _reent *pReent) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fstat_r(struct _reent *pReent, int file, struct stat *st) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _getpid_r(struct _reent *pReent) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _isatty_r(struct _reent *pReent, int file) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _kill_r(struct _reent *pReent, int pid, int signal) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _link_r(struct _reent *pReent, const char *oldfile, const char *newfile) {
    pReent->_errno = ENOTSUP;
    return -1;
}

_off_t _lseek_r(struct _reent *pReent, int file, _off_t offset, int whence) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _mkdir_r(struct _reent *pReent, const char *pathname, int mode) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _open_r(struct _reent *pReent, const char *file, int flags, int mode) {
    pReent->_errno = ENOTSUP;
    return -1;
}

_ssize_t _read_r(struct _reent *pReent, int fd, void *ptr, size_t len) {
    pReent->_errno = ENOTSUP;
    return -1;
}

_ssize_t _rename_r(struct _reent *pReent, const char *oldname, const char *newname) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _stat_r(struct _reent *pReent, const char *__restrict __path, struct stat *__restrict __sbuf) {
    pReent->_errno = ENOTSUP;
    return -1;
}

_CLOCK_T_ _times_r(struct _reent *pReent, struct tms *tbuf) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _unlink_r(struct _reent *pReent, const char *filename) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int _wait_r(struct _reent *pReent, int *wstat) {
    pReent->_errno = ENOTSUP;
    return -1;
}

char log_buf[SYS_LOG_BUFSIZE] = {0};
uint32_t log_i = 0, log_j = 0;

_ssize_t _write_r(struct _reent *pReent, int fd, const void *buf, size_t nbytes) {
    if (fd < 3) {
        pReent->_errno = 0;
        const char *data = static_cast<const char *>(buf);
        for (size_t k = 0; k < nbytes; k++) {
            log_buf[log_i++] = data[k];
            if (log_i >= SYS_LOG_BUFSIZE) {
                log_i = 0;
            }
        }
        for (size_t i = 0; i < nbytes; i++) {
            uart_putc(static_cast<unsigned char>(data[i]));
        }
        return static_cast<_ssize_t>(nbytes);
    }
    return -1;
}

int _gettimeofday_r(struct _reent *pReent, struct timeval *__tp, void *__tzp) {
    pReent->_errno = ENOTSUP;
    return -1;
}

int fsync(int __fd) {
    return 0;
}

char *getcwd(char *buf, size_t size) {
    return nullptr;
}

void abort(void) {
    for (;;) {
    }
}

void _exit(int i) {
    for (;;) {
    }
}

}  // extern "C"
