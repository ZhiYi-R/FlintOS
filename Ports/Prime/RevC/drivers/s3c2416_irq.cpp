/**
 * @file Ports/Prime/RevC/drivers/s3c2416_irq.cpp
 * @brief S3C2416 dual-bank interrupt controller (INTC) driver.
 */
#include "s3c2416_irq.hpp"
#include "s3c2416_board.hpp"
#include "s3c2416_regs.hpp"
#include "s3c2416_uart.hpp"

#include <stdio.h>

extern "C" void vPortIRQHandler(void);
extern "C" void vPortYieldProcessor(void);
extern "C" void vPortUndefHandler(void);
extern "C" void vPortPrefetchAbortHandler(void);
extern "C" void vPortDataAbortHandler(void);
extern "C" void UI_CrashScreen(const char *msg);

namespace flint::prime_revc::irq {

namespace {
Handler s_handlers[kMaxIrqs]{};

__attribute__((target("arm"), noreturn)) void default_exception_trap() {
    for (;;) {}
}
}  // namespace

void init() {
    regs::INTMSK1 = 0xFFFFFFFFUL;
    regs::INTMSK2 = 0xFFFFFFFFUL;
    regs::INTMOD1 = 0U;
    regs::INTMOD2 = 0U;
    regs::SRCPND1 = regs::SRCPND1;
    regs::INTPND1 = regs::INTPND1;
    regs::SRCPND2 = regs::SRCPND2;
    regs::INTPND2 = regs::INTPND2;

    for (int i = 0; i < kMaxIrqs; ++i) {
        s_handlers[i] = nullptr;
    }

    // Install exception handler pointers at 0x31FFFF00..0x31FFFF1C,
    // reverse-offset LDR PC trampolines at 0x31FFFFF8..0x31FFFFDC,
    // and SRAM vectors at 0x00000000..0x0000001C.
    auto *const vec_ptrs = reinterpret_cast<volatile uintptr_t *>(regs::kVectorTableBase);
    const uintptr_t trap_addr = reinterpret_cast<uintptr_t>(&default_exception_trap);
    for (uint32_t i = 0; i < 8U; ++i) {
        vec_ptrs[i] = trap_addr;
    }
    vec_ptrs[1] = reinterpret_cast<uintptr_t>(&vPortUndefHandler);          // UND (0x31FFFF04)
    vec_ptrs[2] = reinterpret_cast<uintptr_t>(&vPortYieldProcessor);        // SWI (0x31FFFF08)
    vec_ptrs[3] = reinterpret_cast<uintptr_t>(&vPortPrefetchAbortHandler);  // PABT (0x31FFFF0C)
    vec_ptrs[4] = reinterpret_cast<uintptr_t>(&vPortDataAbortHandler);      // DABT (0x31FFFF10)
    vec_ptrs[6] = reinterpret_cast<uintptr_t>(&vPortIRQHandler);            // IRQ (0x31FFFF18)

    for (uint32_t i = 0; i < 8U; ++i) {
        vec_ptrs[62U - i] = 0xE51FF000UL | (0x100UL - 8UL * i);       // ldr pc, [pc, #-(0x100 - 8*i)]
    }

    auto *const sram_vecs = reinterpret_cast<volatile uint32_t *>(0x00000000UL);
    for (uint32_t i = 0; i < 8U; ++i) {
        sram_vecs[i] = 0xE26FF432UL;                                  // rsb pc, pc, #0x32000000
    }

    board::dcache_clean_invalidate_all();
    board::icache_invalidate_all();
}

void register_handler(int num, Handler fn) {
    if (num >= 0 && num < kMaxIrqs) {
        s_handlers[num] = fn;
    }
}

void enable(int num) {
    if (num < 0 || num >= kMaxIrqs) return;
    if (num < 32) regs::INTMSK1 &= ~(1UL << num);
    else regs::INTMSK2 &= ~(1UL << (num - 32));
}

void disable(int num) {
    if (num < 0 || num >= kMaxIrqs) return;
    if (num < 32) regs::INTMSK1 |= (1UL << num);
    else regs::INTMSK2 |= (1UL << (num - 32));
}

void clear_pending(int num) {
    if (num < 0 || num >= kMaxIrqs) return;
    if (num < 32) {
        const uint32_t m = 1UL << num;
        regs::SRCPND1 = m;
        regs::INTPND1 = m;
    } else {
        const uint32_t m = 1UL << (num - 32);
        regs::SRCPND2 = m;
        regs::INTPND2 = m;
    }
}

}  // namespace flint::prime_revc::irq

extern "C" __attribute__((target("arm"), noreturn))
void prime_revc_fault_handler(uint32_t kind, uint32_t pc, uint32_t spsr) {
    using namespace flint::prime_revc;
    uint32_t dfsr = 0U, ifsr = 0U, far = 0U;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(dfsr));
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(ifsr));
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(far));

    const char *name = (kind == 1U) ? "UND" : (kind == 2U) ? "PABT" : (kind == 3U) ? "DABT" : "FAULT";
    char msg[96];
    snprintf(msg, sizeof(msg), "%s PC=%08lX FAR=%08lX", name,
             static_cast<unsigned long>(pc), static_cast<unsigned long>(far));
    uart::puts("\n[FATAL] ");
    uart::puts(msg);
    char extra[64];
    snprintf(extra, sizeof(extra), " SPSR=%08lX DFSR=%08lX IFSR=%08lX\n",
             static_cast<unsigned long>(spsr), static_cast<unsigned long>(dfsr),
             static_cast<unsigned long>(ifsr));
    uart::puts(extra);
    board::set_led_rgb(false, false, true);
    UI_CrashScreen(msg);
    for (;;) {}
}

extern "C" void s3c2416_dispatch_irq(void) {
    using namespace flint::prime_revc;
    if (regs::INTPND1 != 0U) {
        const uint32_t off = regs::INTOFFSET1;
        const uint32_t mask = 1UL << off;
        regs::SRCPND1 = mask;
        if (off < 32U && irq::s_handlers[off] != nullptr) {
            irq::s_handlers[off]();
        }
        regs::INTPND1 = mask;
    } else if (regs::INTPND2 != 0U) {
        const uint32_t off = regs::INTOFFSET2;
        const uint32_t mask = 1UL << off;
        const uint32_t idx = 32U + off;
        regs::SRCPND2 = mask;
        if (idx < static_cast<uint32_t>(irq::kMaxIrqs) && irq::s_handlers[idx] != nullptr) {
            irq::s_handlers[idx]();
        }
        regs::INTPND2 = mask;
    }
}
