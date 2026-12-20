/**
 * @file Ports/hp39gii/runtime/CrashLog.h
 * @brief Crash logging and handler declarations
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CRASH_TYPE_ASSERT = 0,
    CRASH_TYPE_STACK_OVERFLOW,
    CRASH_TYPE_OUT_OF_MEMORY,
    CRASH_TYPE_HARD_FAULT,
    CRASH_TYPE_UNKNOWN
} crash_type_t;

typedef struct {
    uint32_t timestamp;
    crash_type_t type;
    uint32_t pc;
    uint32_t lr;
    uint32_t sp;
    uint32_t psr;
    uint32_t task_name_addr;
    char task_name[16];
    char file[64];
    int line;
    char description[128];
    uint8_t stack_trace[256];
    uint32_t stack_trace_size;
} crash_log_t;

void crash_log_init(void);
void crash_log_save(crash_type_t type, const char *file, int line, const char *description,
                    uint32_t pc, uint32_t lr, uint32_t sp, uint32_t psr, const char *task_name);
int crash_log_get_count(void);
bool crash_log_get(int index, crash_log_t *log);
void crash_log_clear_all(void);
bool crash_log_create_file(const crash_log_t *log);
void crash_handler(crash_type_t type, const char *file, int line, const char *description, ...);
uint32_t crash_log_get_stack_trace(uint8_t *buffer, uint32_t buffer_size);

#ifdef __cplusplus
}
#endif
