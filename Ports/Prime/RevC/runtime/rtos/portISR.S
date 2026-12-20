/**
 * @file Ports/Prime/RevC/runtime/rtos/portISR.S
 * @brief ARM926EJ-S FreeRTOS context switch, SWI yield, and IRQ dispatcher.
 */
    .arm
    .section .text, "ax"

    .extern pxCurrentTCB
    .extern ulCriticalNesting
    .extern vTaskSwitchContext
    .extern s3c2416_dispatch_irq
    .extern prime_revc_fault_handler

    .global vPortISRStartFirstTask
    .global vPortYieldProcessor
    .global vPortIRQHandler
    .global vPortUndefHandler
    .global vPortPrefetchAbortHandler
    .global vPortDataAbortHandler

    .macro portSAVE_CONTEXT
    stmdb   sp!, {r0}
    stmdb   sp, {sp}^
    nop
    sub     sp, sp, #4
    ldmia   sp!, {r0}
    stmdb   r0!, {lr}
    mov     lr, r0
    ldmia   sp!, {r0}
    stmdb   lr, {r0-lr}^
    nop
    sub     lr, lr, #60
    mrs     r0, spsr
    stmdb   lr!, {r0}
    ldr     r0, =ulCriticalNesting
    ldr     r0, [r0]
    stmdb   lr!, {r0}
    ldr     r0, =pxCurrentTCB
    ldr     r0, [r0]
    str     lr, [r0]
    .endm

    .macro portRESTORE_CONTEXT
    ldr     r0, =pxCurrentTCB
    ldr     r0, [r0]
    ldr     lr, [r0]
    ldr     r0, =ulCriticalNesting
    ldmfd   lr!, {r1}
    str     r1, [r0]
    ldmfd   lr!, {r0}
    msr     spsr_cxsf, r0
    ldmfd   lr, {r0-r14}^
    nop
    ldr     lr, [lr, #60]
    subs    pc, lr, #4
    .endm

vPortISRStartFirstTask:
    msr     cpsr_c, #0xD3
    ldr     sp, =0x31EF6FF8
    portRESTORE_CONTEXT

vPortYieldProcessor:
    add     lr, lr, #4
    portSAVE_CONTEXT
    bl      vTaskSwitchContext
    portRESTORE_CONTEXT

vPortIRQHandler:
    portSAVE_CONTEXT
    bl      s3c2416_dispatch_irq
    portRESTORE_CONTEXT

vPortUndefHandler:
    mov     r0, #1
    mov     r1, lr
    mrs     r2, spsr
    bl      prime_revc_fault_handler
1:  b       1b

vPortPrefetchAbortHandler:
    mov     r0, #2
    sub     r1, lr, #4
    mrs     r2, spsr
    bl      prime_revc_fault_handler
1:  b       1b

vPortDataAbortHandler:
    mov     r0, #3
    sub     r1, lr, #8
    mrs     r2, spsr
    bl      prime_revc_fault_handler
1:  b       1b
