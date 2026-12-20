/**
 * @file Ports/Prime/RevC/bootloader/loader_startup.S
 * @brief ARM926EJ-S entry point and safe OS handoff for HP Prime Rev.C Stage-2 Loader.
 */
    .arm
    .section .startup, "ax"
    .global _start
    .global loader_jump_to_os
    .extern loader_main
    .extern __bss_start
    .extern __bss_end
    .extern __loader_stack_top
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

    /* 4. Mask all INTC sources (Stage-2 is strictly polling-only). */
    ldr r1, =0x4A000000
    mvn r2, #0
    str r2, [r1, #0x08]     /* INTMSK1 */
    str r2, [r1, #0x1C]     /* INTSUBMSK */
    str r2, [r1, #0x48]     /* INTMSK2 */

    /* 5. Stay in SVC mode (0xD3) with interrupts masked and private 128 KiB stack. */
    msr cpsr_c, #0xD3
    ldr sp, =__loader_stack_top

    /* 6. Clear .bss section in bssram (0x31D00000..__bss_end). */
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
1:
    cmp r1, r2
    strlo r3, [r1], #4
    blo 1b

    /* 7. Run static constructors and enter loader_main(). */
    bl __libc_init_array
    bl loader_main

2:
    b 2b

    .section .text.loader_jump_to_os, "ax"
    .type loader_jump_to_os, %function
loader_jump_to_os:
    /* r0 = Stage-3 entrypoint */
    msr cpsr_c, #0xD3

    /* Clean and invalidate entire D-cache (ARM926EJ-S test/clean/invalidate). */
3:
    mrc p15, 0, r15, c7, c14, 3
    bne 3b

    mov r1, #0
    mcr p15, 0, r1, c7, c10, 4  /* Drain write buffer */
    mcr p15, 0, r1, c7, c5, 0   /* Invalidate entire I-cache */
    mcr p15, 0, r1, c8, c7, 0   /* Invalidate unified TLB */
    nop
    nop
    nop
    nop
    bx r0
    .size loader_jump_to_os, .-loader_jump_to_os
