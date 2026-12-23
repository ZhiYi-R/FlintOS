/**
 * @file Ports/hp39gii/runtime/newlib_stub.cpp
 * @brief Newlib-nano allocator locks, 2-segment _sbrk_r, and syscall stubs
 */

#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/types.h>
#include <unistd.h>
#include <malloc.h>
#include <reent.h>

#include "sys_llapi.h"
#include "FreeRTOS.h"
#include "SysConf.h"
#include "task.h"
#include "CrashLog.h"

extern "C" {

#undef errno
extern int errno;

extern char __HEAP_START asm("__HEAP_START");

void __sync_synchronize(void) {
    __asm volatile("" ::: "memory");
}

static uint8_t *heap = NULL;
extern uint32_t SwapMemorySize;
extern bool MemorySwapEnable;
extern uint32_t OnChipMemorySize;
static int cur_heap_loc = 0;

/* Recursive Newlib allocator lock covering malloc/calloc/realloc/free/mallinfo/_malloc_r */
static uint32_t g_malloc_lock_depth = 0U;

void __malloc_lock(struct _reent *r) {
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        vTaskSuspendAll();
        g_malloc_lock_depth++;
    }
}

void __malloc_unlock(struct _reent *r) {
    (void)r;
    if (g_malloc_lock_depth > 0U) {
        g_malloc_lock_depth--;
        vTaskResumeAllFast();
    }
}

bool isSwapHeapActive(void) {
    return (cur_heap_loc != 0);
}

void *_sbrk_r(struct _reent *pReent, ptrdiff_t incr) {
    uintptr_t heap_base = reinterpret_cast<uintptr_t>(&__HEAP_START);
    uintptr_t onchip_limit = static_cast<uintptr_t>(RAM_BASE) + static_cast<uintptr_t>(OnChipMemorySize);
    uintptr_t swap_limit = onchip_limit + static_cast<uintptr_t>(SwapMemorySize);

    if (heap == NULL) {
        heap = reinterpret_cast<uint8_t *>(heap_base);
    }

    uint8_t *prev_heap = heap;
    uintptr_t cur = reinterpret_cast<uintptr_t>(heap);

    if (incr == 0) {
        return static_cast<void *>(prev_heap);
    }

    if (incr < 0) {
        uintptr_t dec = static_cast<uintptr_t>(-(incr + 1)) + 1U;
        uintptr_t seg_floor = (cur_heap_loc == 0) ? heap_base : onchip_limit;
        if (cur < seg_floor || dec > (cur - seg_floor)) {
            if (pReent != NULL) {
                pReent->_errno = ENOMEM;
            }
            errno = ENOMEM;
            return reinterpret_cast<void *>(-1);
        }
        heap = reinterpret_cast<uint8_t *>(cur - dec);
        return static_cast<void *>(prev_heap);
    }

    uintptr_t inc = static_cast<uintptr_t>(incr);

    if (cur_heap_loc == 0 && cur <= onchip_limit && inc <= (onchip_limit - cur)) {
        heap = reinterpret_cast<uint8_t *>(cur + inc);
        return static_cast<void *>(prev_heap);
    }

    /* Query the loader only when crossing into or growing the swap heap.
     * Bootloader LL_FAST_SWI_MEM_SWAP_SIZE returns the delta swap capacity
     * above on-chip compressed RAM (VM_RAM_SIZE - ZRAM_COMPRESSED_SIZE). */
    uintptr_t ceiling = onchip_limit + static_cast<uintptr_t>(ll_mem_swap_size());
    if (ceiling < onchip_limit) ceiling = onchip_limit;
    if (swap_limit > ceiling) swap_limit = ceiling;

    if (cur_heap_loc == 0) {
        if (MemorySwapEnable && (swap_limit > onchip_limit) && (inc <= (swap_limit - onchip_limit))) {
            prev_heap = reinterpret_cast<uint8_t *>(onchip_limit);
            heap = reinterpret_cast<uint8_t *>(onchip_limit + inc);
            cur_heap_loc = 1;
            ll_put_str("EXT HEAP 2\n");
            return static_cast<void *>(prev_heap);
        }

        ll_put_str("EXT HEAP NOMEM !\n");
        if (pReent != NULL) {
            pReent->_errno = ENOMEM;
        }
        errno = ENOMEM;
        return reinterpret_cast<void *>(-1);
    }

    /* cur_heap_loc == 1 (swap segment) */
    if (cur <= swap_limit && inc <= (swap_limit - cur)) {
        heap = reinterpret_cast<uint8_t *>(cur + inc);
        return static_cast<void *>(prev_heap);
    }

    ll_put_str("SWAP HEAP NOMEM !\n");
    if (pReent != NULL) {
        pReent->_errno = ENOMEM;
    }
    errno = ENOMEM;
    return reinterpret_cast<void *>(-1);
}

caddr_t _sbrk(ptrdiff_t incr) {
    return static_cast<caddr_t>(_sbrk_r(_REENT, incr));
}

size_t getOnChipHeapAllocated(void) {
    uintptr_t heap_base = reinterpret_cast<uintptr_t>(&__HEAP_START);
    uintptr_t onchip_limit = static_cast<uintptr_t>(RAM_BASE) + static_cast<uintptr_t>(OnChipMemorySize);
    if (heap == NULL || reinterpret_cast<uintptr_t>(heap) <= heap_base) {
        return 0U;
    }
    if (cur_heap_loc != 0 || reinterpret_cast<uintptr_t>(heap) >= onchip_limit) {
        return (onchip_limit > heap_base) ? static_cast<size_t>(onchip_limit - heap_base) : 0U;
    }
    return static_cast<size_t>(reinterpret_cast<uintptr_t>(heap) - heap_base);
}

size_t getSwapMemHeapAllocated(void) {
    uintptr_t onchip_limit = static_cast<uintptr_t>(RAM_BASE) + static_cast<uintptr_t>(OnChipMemorySize);
    if (cur_heap_loc != 0 && heap != NULL && reinterpret_cast<uintptr_t>(heap) > onchip_limit) {
        return static_cast<size_t>(reinterpret_cast<uintptr_t>(heap) - onchip_limit);
    }
    return 0U;
}

uint32_t getHeapAllocateSize(void) {
    struct mallinfo info = mallinfo();
    return static_cast<uint32_t>(info.uordblks);
}

size_t getTotalHeapCapacity(void) {
    uintptr_t heap_base = reinterpret_cast<uintptr_t>(&__HEAP_START);
    uintptr_t onchip_limit = static_cast<uintptr_t>(RAM_BASE) + static_cast<uintptr_t>(OnChipMemorySize);
    size_t onchip_cap = (onchip_limit > heap_base) ? static_cast<size_t>(onchip_limit - heap_base) : 0U;
    return onchip_cap + static_cast<size_t>(SwapMemorySize);
}

uint32_t getHeapAddr(void) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(heap));
}

int _execve_r(struct _reent *pReent, const char *filename, char *const *argv, char *const *envp) {
    (void)filename;
    (void)argv;
    (void)envp;
    if (pReent != NULL) {
        pReent->_errno = ENOTSUP;
    }
    return -1;
}

int _fork_r(struct _reent *pReent) {
    if (pReent != NULL) {
        pReent->_errno = ENOTSUP;
    }
    return -1;
}

int _getpid_r(struct _reent *pReent) {
    (void)pReent;
    return 1;
}

int _isatty_r(struct _reent *pReent, int file) {
    if (file >= 0 && file <= 2) {
        return 1;
    }
    if (pReent != NULL) {
        pReent->_errno = ENOTTY;
    }
    return 0;
}

int _isatty(int file) {
    return _isatty_r(_REENT, file);
}

int _kill_r(struct _reent *pReent, int pid, int signal) {
    (void)pid;
    (void)signal;
    if (pReent != NULL) {
        pReent->_errno = ENOTSUP;
    }
    return -1;
}

_CLOCK_T_ _times_r(struct _reent *pReent, struct tms *tbuf) {
    (void)pReent;
    uint32_t ms = ll_get_time_ms();
    if (tbuf != NULL) {
        tbuf->tms_utime = static_cast<_CLOCK_T_>(ms);
        tbuf->tms_stime = 0;
        tbuf->tms_cutime = 0;
        tbuf->tms_cstime = 0;
    }
    return static_cast<_CLOCK_T_>(ms);
}

int _wait_r(struct _reent *pReent, int *wstat) {
    (void)wstat;
    if (pReent != NULL) {
        pReent->_errno = ECHILD;
    }
    return -1;
}

int _gettimeofday_r(struct _reent *pReent, struct timeval *__tp, void *__tzp) {
    (void)__tzp;
    if (__tp == NULL) {
        return 0;
    }
    const uint32_t rtc = ll_rtc_get_sec();
    if (rtc == UINT32_MAX) {
        // RTC held invalid during boot repair: never publish the sentinel as
        // a wall-clock date. Report on the caller's own reent context only.
        if (pReent != NULL) {
            pReent->_errno = EIO;
        } else {
            errno = EIO;
        }
        return -1;
    }
    __tp->tv_sec = static_cast<time_t>(rtc);
    __tp->tv_usec = static_cast<suseconds_t>(ll_get_time_us() % 1000000U);
    return 0;
}

char *getcwd(char *buf, size_t size) {
    if (buf == NULL || size < 2U) {
        errno = EINVAL;
        return NULL;
    }
    buf[0] = '/';
    buf[1] = '\0';
    return buf;
}

void abort(void) {
    crash_handler(CRASH_TYPE_UNKNOWN, __FILE__, __LINE__, "abort() called");
    ll_enable_irq(false);
    for (;;) {
        ll_system_idle();
    }
}

void _exit(int status) {
    crash_handler(CRASH_TYPE_UNKNOWN, __FILE__, __LINE__, "_exit(%d) called", status);
    ll_enable_irq(false);
    for (;;) {
        ll_system_idle();
    }
}

/* Weak wide-char stubs for GCC 14+ newlib-nano (libc_nano omits getwc/putwc/ungetwc/swprintf
 * while libstdc++_nano(ext11-inst.o) references them from unused wchar_t stream vtables). */
__attribute__((weak)) unsigned int getwc(FILE *fp) {
    (void)fp;
    return static_cast<unsigned int>(-1);
}

__attribute__((weak)) unsigned int putwc(unsigned int wc, FILE *fp) {
    (void)wc;
    (void)fp;
    return static_cast<unsigned int>(-1);
}

__attribute__((weak)) unsigned int ungetwc(unsigned int wc, FILE *fp) {
    (void)wc;
    (void)fp;
    return static_cast<unsigned int>(-1);
}

__attribute__((weak)) int swprintf(unsigned int *s, size_t n, const unsigned int *fmt, ...) {
    (void)fmt;
    if (s != NULL && n > 0U) {
        s[0] = 0U;
    }
    return 0;
}

}  // extern "C"
