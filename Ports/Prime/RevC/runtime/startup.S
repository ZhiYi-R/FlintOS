/**
 * @file Ports/Prime/RevC/runtime/startup.S
 * @brief ARM926EJ-S entry point for HP Prime Rev.C (S3C2416) loaded by BXCBOOT0.
 */
    .arm
    .section .startup, "ax"
    .global _start
    .extern main
    .extern __bss_start
    .extern __bss_end
    .extern __libc_init_array
    .extern g_prime_boot_nfconf
    .extern g_prime_boot_nfcont

_start:
    /* 1. Capture boot-time NAND regs and enable SoftLock for BXCBOOT0 (blocks 0..1);
     *    NFEBLK = 0x00FFFFE0 is the max 24-bit end block address (low 5 bits zero). */
    ldr r1, =0x4E000000
    ldr r2, [r1, #0x00]
    ldr r3, =g_prime_boot_nfconf
    str r2, [r3]
    ldr r2, [r1, #0x04]
    ldr r3, =g_prime_boot_nfcont
    str r2, [r3]
    ldr r2, [r1, #0x20]
    cmp r2, #0x80
    movlo r2, #0x80
    str r2, [r1, #0x20]
    ldr r2, [r1, #0x24]
    ldr r3, =0x00FFFFE0
    cmp r2, r3
    movlo r2, r3
    str r2, [r1, #0x24]
    ldr r2, [r1, #0x04]
    orr r2, r2, #0x10000
    str r2, [r1, #0x04]

    /* 2. Disable IRQ/FIQ and watchdog timer. */
    mrs r0, cpsr
    orr r0, r0, #0xC0
    msr cpsr_c, r0

    ldr r1, =0x53000000
    mov r2, #0
    str r2, [r1]

    /* 3. Clear POWEROFF_SLP GPIO retention bit in RSTCON (0x4C000064). */
    ldr r1, =0x4C000064
    ldr r2, [r1]
    orr r2, r2, #0x10000
    str r2, [r1]

    /* 4. Mask all INTC sources until drivers register handlers. */
    ldr r1, =0x4A000000
    mvn r2, #0
    str r2, [r1, #0x08]     /* INTMSK1 */
    str r2, [r1, #0x1C]     /* INTSUBMSK */
    str r2, [r1, #0x48]     /* INTMSK2 */

    /* 5. Set banked stacks in cached DRAM (0x31EE0000..0x31EFFFFF), below
     *    BXCBOOT0's uncached window (0x31F00000..0x31FFFFFF) and active MMU
     *    table (0x31FF8000..0x31FFBFFF). Stay in SVC mode (0xD3) so SPSR_svc
     *    is valid when FreeRTOS starts the first task via portRESTORE_CONTEXT. */
    msr cpsr_c, #0xD1       /* FIQ */
    ldr sp, =0x31EFFFF8
    msr cpsr_c, #0xD2       /* IRQ */
    ldr sp, =0x31EFEFF8
    msr cpsr_c, #0xD7       /* ABT */
    ldr sp, =0x31EFAFF8
    msr cpsr_c, #0xDB       /* UND */
    ldr sp, =0x31EFAFF8
    msr cpsr_c, #0xDF       /* SYS (init banked SP) */
    ldr sp, =0x31EE8000
    msr cpsr_c, #0xD3       /* SVC (privileged, interrupts still masked, has SPSR_svc) */
    ldr sp, =0x31EF6FF8

    /* 6. Clear .bss section. */
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
1:
    cmp r1, r2
    strlo r3, [r1], #4
    blo 1b

    /* 7. Run static C++ constructors and jump to main(). */
    bl __libc_init_array
    mov r0, #0
    mov r1, #0
    bl main

2:
    b 2b
