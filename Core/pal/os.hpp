/**
 * @file Core/pal/os.hpp
 * @brief Platform timing, synchronization, and CAS worker thread abstraction
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace flint {
namespace pal {
namespace os {

uint32_t ticks_ms();
void sleep_ms(uint32_t ms);
void yield_tick();

void enter_critical();
void exit_critical();

struct CriticalGuard {
    CriticalGuard() { enter_critical(); }
    ~CriticalGuard() { exit_critical(); }
    CriticalGuard(const CriticalGuard &) = delete;
    CriticalGuard &operator=(const CriticalGuard &) = delete;
};

struct BinarySem {
    void *handle;
    constexpr BinarySem(void *h = nullptr) noexcept : handle(h) {}
    constexpr explicit operator bool() const noexcept { return handle != nullptr; }
};

constexpr int kMaxSemSlots = 4;

enum class SemSlot : int {
    CalcReq = 0,
    CalcDone = 1,
    SystemConfig = 2,
};

static_assert(static_cast<int>(SemSlot::SystemConfig) < kMaxSemSlots,
              "SemSlot must fit inside kMaxSemSlots");

constexpr bool is_valid_slot(SemSlot slot) noexcept {
    return static_cast<int>(slot) >= 0 && static_cast<int>(slot) < kMaxSemSlots;
}

bool sem_init(BinarySem &sem, SemSlot slot);
void sem_destroy(BinarySem &sem);
void sem_give(BinarySem &sem);
bool sem_take(BinarySem &sem);

bool start_cas_worker(void (*entry)(void *), void *arg);
void join_cas_worker();
void cas_worker_finish();

void *try_borrow_cas_scratch(size_t bytes);
void release_cas_scratch();

uint32_t task_count();
void print_task_stats();
void check_ui_suspend_point();

}  // namespace os
}  // namespace pal
}  // namespace flint
