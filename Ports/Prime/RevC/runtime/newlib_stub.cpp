/**
 * @file Ports/Prime/RevC/runtime/newlib_stub.cpp
 * @brief Newlib-nano syscalls, contiguous DDR _sbrk_r, and FreeRTOS hooks for Prime Rev.C.
 */
#include <errno.h>
#include <malloc.h>
#include <reent.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <sys/types.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "task.h"
#include "s3c2416_board.hpp"
#include "s3c2416_uart.hpp"

extern "C" {

#undef errno
extern int errno;

extern char __HEAP_START asm("__HEAP_START");
extern char __HEAP_END asm("__HEAP_END");

static uint8_t *s_heap = nullptr;
static uint32_t s_malloc_lock_depth = 0U;

void __malloc_lock(struct _reent *) {
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        vTaskSuspendAll();
        s_malloc_lock_depth++;
    }
}

void __malloc_unlock(struct _reent *) {
    if (s_malloc_lock_depth > 0U) {
        s_malloc_lock_depth--;
        (void)xTaskResumeAll();
    }
}

void *_sbrk_r(struct _reent *reent, ptrdiff_t incr) {
    if (s_heap == nullptr) {
        s_heap = reinterpret_cast<uint8_t *>(&__HEAP_START);
    }
    uint8_t *prev = s_heap;
    uint8_t *base = reinterpret_cast<uint8_t *>(&__HEAP_START);
    uint8_t *limit = reinterpret_cast<uint8_t *>(&__HEAP_END);
    if (incr > 0 && static_cast<size_t>(limit - s_heap) < static_cast<size_t>(incr)) {
        if (reent) reent->_errno = ENOMEM;
        errno = ENOMEM;
        return reinterpret_cast<void *>(-1);
    }
    if (incr < 0 && static_cast<size_t>(s_heap - base) < static_cast<size_t>(-incr)) {
        if (reent) reent->_errno = ENOMEM;
        errno = ENOMEM;
        return reinterpret_cast<void *>(-1);
    }
    s_heap += incr;
    return prev;
}

void _exit(int) {
    flint::prime_revc::board::reboot();
}

int _kill(int, int) {
    errno = EINVAL;
    return -1;
}

int _getpid(void) { return 1; }

int _write(int, char *ptr, int len) {
    if (ptr && len > 0) {
        flint::prime_revc::uart::write(ptr, static_cast<size_t>(len));
    }
    return len;
}

int _read(int, char *, int) { return 0; }
int _close(int) { return -1; }
int _fstat(int, struct stat *st) { if (st) st->st_mode = S_IFCHR; return 0; }
int _isatty(int) { return 1; }
int _lseek(int, int, int) { return 0; }
int _open(const char *, int, int) { errno = ENOSYS; return -1; }
int _link(const char *, const char *) { errno = ENOSYS; return -1; }
int _unlink(const char *) { errno = ENOSYS; return -1; }
int _stat(const char *, struct stat *) { errno = ENOSYS; return -1; }
clock_t _times(struct tms *) { return static_cast<clock_t>(-1); }
int _gettimeofday(struct timeval *tv, void *) {
    if (tv) { tv->tv_sec = 0; tv->tv_usec = 0; }
    return 0;
}

int getentropy(void *buf, size_t len) {
    uint8_t *p = static_cast<uint8_t *>(buf);
    uint32_t seed = 0x51A7BEEFU;
    for (size_t i = 0; i < len; ++i) {
        seed = seed * 1664525U + 1013904223U;
        p[i] = static_cast<uint8_t>(seed >> 24);
    }
    return 0;
}

void _init(void) {}
int __cxa_atexit(void (*)(void *), void *, void *) { return 0; }
void *__dso_handle = nullptr;
void __cxa_pure_virtual(void) { for (;;) {} }
void __sync_synchronize(void) { __asm__ volatile("" ::: "memory"); }

size_t prime_heap_used_bytes(void) {
    return (s_heap != nullptr)
               ? static_cast<size_t>(s_heap - reinterpret_cast<uint8_t *>(&__HEAP_START))
               : 0U;
}

size_t prime_heap_total_bytes(void) {
    return static_cast<size_t>(reinterpret_cast<uint8_t *>(&__HEAP_END) -
                               reinterpret_cast<uint8_t *>(&__HEAP_START));
}

void vAssertCalled(const char *file, int line) {
    flint::prime_revc::uart::puts("[ASSERT] ");
    flint::prime_revc::uart::puts(file ? file : "?");
    flint::prime_revc::uart::puts("\n");
    (void)line;
    flint::prime_revc::board::set_led_rgb(false, false, true);
    for (;;) {}
}

void vApplicationStackOverflowHook(TaskHandle_t, char *name) {
    flint::prime_revc::uart::puts("[STACK_OVF] ");
    flint::prime_revc::uart::puts(name ? name : "?");
    flint::prime_revc::uart::puts("\n");
    flint::prime_revc::board::set_led_rgb(false, false, true);
    for (;;) {}
}

void vApplicationMallocFailedHook(void) {
    flint::prime_revc::uart::puts("[MALLOC_FAIL]\n");
    flint::prime_revc::board::set_led_rgb(false, false, true);
    for (;;) {}
}

void vApplicationIdleHook(void) {
    flint::prime_revc::board::wait_for_interrupt();
}

static StaticTask_t s_idle_tcb;
static StackType_t s_idle_stack[configMINIMAL_STACK_SIZE];

void vApplicationGetIdleTaskMemory(StaticTask_t **ppxIdleTaskTCBBuffer,
                                   StackType_t **ppxIdleTaskStackBuffer,
                                   uint32_t *pulIdleTaskStackSize) {
    *ppxIdleTaskTCBBuffer = &s_idle_tcb;
    *ppxIdleTaskStackBuffer = s_idle_stack;
    *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
}

}  // extern "C"
