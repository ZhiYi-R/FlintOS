/**
 * @file Ports/hp39gii/bootloader/Src/vectors_asm.S
 * @brief ARM exception vector entry stubs and TCB context save/restore
 */

.syntax unified
.arm

.extern pxCurrentTCB
.extern ulCriticalNesting
.extern arm_do_swi
.extern up_isr
.extern arm_do_und
.extern arm_do_dab
.extern arm_do_pab
.extern arm_do_fiq

.macro SAVE_CONTEXT_TO_TCB
    stmdb   sp, {r0-r14}^
    str     lr, [sp]
    mrs     r0, spsr
    str     r0, [sp, #-64]
    ldr     r0, =ulCriticalNesting
    ldr     r0, [r0]
    str     r0, [sp, #-68]
    sub     sp, sp, #68          @ sp is now 8-byte aligned (0x...fc - 68 = 0x...b8)

    ldr     r12, =pxCurrentTCB
    ldr     r12, [r12]
    ldr     r0, [r12, #4]
    mov     r1, sp
    mov     r2, r0
    ldmia   r1!, {r3-r10}        @ words 0..7
    stmia   r2!, {r3-r10}
    ldmia   r1!, {r3-r10}        @ words 8..15 (r10 == word 15 == task R13)
    stmia   r2!, {r3-r10}
    ldmia   r1!, {r3-r4}         @ words 16..17
    stmia   r2!, {r3-r4}
    str     r2, [r12, #4]
    str     r10, [r12, #0]
.endm

.macro RESTORE_CONTEXT_FROM_TCB
    add     sp, sp, #68
    ldr     r0, =pxCurrentTCB
    ldr     r0, [r0]
    add     r0, r0, #4
    mov     r3, r0
    ldr     r0, [r0]
    mov     lr, r0
    sub     r0, r0, #72
    sub     lr, lr, #68
    ldr     r2, =ulCriticalNesting
    ldr     r1, [r0]
    str     r1, [r2]
    ldmia   lr!, {r0}
    msr     spsr_cxsf, r0
    sub     r4, lr, #8
    str     r4, [r3]
    ldmia   lr, {r0-r14}^
    nop                          @ required on ARMv5 before accessing banked lr
    ldr     lr, [lr, #60]
    subs    pc, lr, #4
.endm

.section .text, "ax"

.global arm_vector_swi
.type arm_vector_swi, %function
arm_vector_swi:
    add     lr, lr, #4
    SAVE_CONTEXT_TO_TCB
    bl      arm_do_swi
    RESTORE_CONTEXT_FROM_TCB

.global arm_vector_irq
.type arm_vector_irq, %function
arm_vector_irq:
    SAVE_CONTEXT_TO_TCB
    bl      up_isr
    RESTORE_CONTEXT_FROM_TCB

.global arm_vector_und
.type arm_vector_und, %function
arm_vector_und:
    sub     lr, lr, #4
    SAVE_CONTEXT_TO_TCB
    bl      arm_do_und
    RESTORE_CONTEXT_FROM_TCB

.global arm_vector_dab
.type arm_vector_dab, %function
arm_vector_dab:
    sub     lr, lr, #4
    SAVE_CONTEXT_TO_TCB
    bl      arm_do_dab
    RESTORE_CONTEXT_FROM_TCB

.global arm_vector_pab
.type arm_vector_pab, %function
arm_vector_pab:
    SAVE_CONTEXT_TO_TCB
    bl      arm_do_pab
    RESTORE_CONTEXT_FROM_TCB

.global arm_vector_fiq
.type arm_vector_fiq, %function
arm_vector_fiq:
    bic     sp, sp, #7
    bl      arm_do_fiq
1:
    b       1b
