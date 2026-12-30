/**
 * @file Ports/hp39gii/bootloader/boot/core/boot_manager.S
 * @brief ARM926EJ-S exception vector table and early Bootloader startup
 */

.syntax unified
.arm

#include "SystemConfig.h"

.equ USER_MODE, 0x10
.equ FIQ_MODE,  0x11
.equ IRQ_MODE,  0x12
.equ SVC_MODE,  0x13
.equ ABT_MODE,  0x17
.equ UND_MODE,  0x1b
.equ SYS_MODE,  0x1f

.extern __bss_start
.extern __bss_end
.extern arm_vector_und
.extern arm_vector_swi
.extern arm_vector_pab
.extern arm_vector_dab
.extern arm_vector_irq
.extern arm_vector_fiq
.extern _startup

.section .init, "ax"
.global _init
.type _init, %function
_init:
    ldr pc, .Lreset
    ldr pc, .Lund
    ldr pc, .Lsvc
    ldr pc, .Lpab
    ldr pc, .Ldab
    ldr pc, .Lreset
    ldr pc, .Lirq
    ldr pc, .Lfiq

.Lreset:    .word _boot
.Lund:      .word arm_vector_und
.Lsvc:      .word arm_vector_swi
.Lpab:      .word arm_vector_pab
.Ldab:      .word arm_vector_dab
.Lirq:      .word arm_vector_irq
.Lfiq:      .word arm_vector_fiq

.global bootTimes
bootTimes:  .int -1

.section .text, "ax"

.global switch_mode
.type switch_mode, %function
switch_mode:
    and r0, r0, #0x1f
    mrs r1, cpsr
    bic r1, r1, #0x1f
    orr r1, r1, r0
    mov r0, lr
    msr cpsr_c, r1
    bx  r0

.global set_stack
.type set_stack, %function
set_stack:
    mov sp, r0
    bx  lr

.global _boot
.type _boot, %function
_boot:
    mrs r1, cpsr
    orr r1, r1, #0xc0
    msr cpsr_c, r1

    ldr sp, =0x00080000

    mov r0, #ABT_MODE
    bl  switch_mode
    ldr r0, =ABT_STACK_ADDR
    bl  set_stack

    mov r0, #UND_MODE
    bl  switch_mode
    ldr r0, =UND_STACK_ADDR
    bl  set_stack

    mov r0, #FIQ_MODE
    bl  switch_mode
    ldr r0, =FIQ_STACK_ADDR
    bl  set_stack

    mov r0, #IRQ_MODE
    bl  switch_mode
    ldr r0, =IRQ_STACK_ADDR
    bl  set_stack

    mov r0, #SYS_MODE
    bl  switch_mode
    ldr r0, =SYS_STACK_ADDR
    bl  set_stack

    mov r0, #SVC_MODE
    bl  switch_mode
    ldr r0, =SVC_STACK_ADDR
    bl  set_stack

    mrc p15, 0, r0, c1, c0, 0
    bic r0, r0, #0x2000
    bic r0, r0, #0x5
    mcr p15, 0, r0, c1, c0, 0

    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
    mov r3, #0
    mov r4, #0
    mov r5, #0
    mov r6, #0
    mov r7, #0
    mov r8, #0
    mov r9, #0
    add r10, r0, #256
1:
    cmp r1, r10
    blo 3f
    .rept 8
    stmdb r1!, {r2-r9}
    .endr
    b   1b
3:
    add r10, r0, #32
2:
    cmp r1, r10
    stmdbhs r1!, {r2-r9}
    bhs 2b
4:
    cmp r0, r1
    strlo r2, [r0], #4
    blo 4b

    ldr r2, =bootTimes
    ldr r3, [r2]
    add r3, r3, #1
    str r3, [r2]

    b   _startup
