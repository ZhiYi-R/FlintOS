/**
 * @file Ports/Prime/RevC/runtime/rtos/port.c
 * @brief FreeRTOS ARM926EJ-S SYS-mode port for HP Prime Rev.C (S3C2416).
 */
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#define portINITIAL_SPSR                ( ( StackType_t ) 0x1FU ) /* System mode, ARM, IRQs enabled */
#define portTHUMB_MODE_BIT              ( ( StackType_t ) 0x20U )
#define portINSTRUCTION_SIZE            ( ( StackType_t ) 4U )
#define portNO_CRITICAL_SECTION_NESTING ( ( StackType_t ) 0U )

volatile uint32_t ulCriticalNesting = 9999UL;

extern void vPortISRStartFirstTask( void );
extern void s3c2416_setup_tick_timer( uint32_t tick_hz );

StackType_t *pxPortInitialiseStack( StackType_t *pxTopOfStack, TaskFunction_t pxCode, void *pvParameters )
{
    StackType_t *pxOriginalTOS = ( StackType_t * ) ( ( ( uintptr_t ) pxTopOfStack ) & ~( ( uintptr_t ) 7U ) );
    pxTopOfStack = pxOriginalTOS;

    /* Initial task frame popped by portRESTORE_CONTEXT (matches portISR.S):
     *   [0]      ulCriticalNesting
     *   [1]      SPSR
     *   [2..16]  R0..R14 (SYS mode)
     *   [17]     return PC (+4 for SUBS PC, LR, #4)
     */
    *--pxTopOfStack = ( StackType_t ) ( ( ( uint32_t ) pxCode & ~1UL ) + portINSTRUCTION_SIZE );
    *--pxTopOfStack = ( StackType_t ) 0x14141414UL; /* R14 */
    *--pxTopOfStack = ( StackType_t ) pxOriginalTOS; /* R13 */
    *--pxTopOfStack = ( StackType_t ) 0x12121212UL; /* R12 */
    *--pxTopOfStack = ( StackType_t ) 0x11111111UL; /* R11 */
    *--pxTopOfStack = ( StackType_t ) 0x10101010UL; /* R10 */
    *--pxTopOfStack = ( StackType_t ) 0x09090909UL; /* R9 */
    *--pxTopOfStack = ( StackType_t ) 0x08080808UL; /* R8 */
    *--pxTopOfStack = ( StackType_t ) 0x07070707UL; /* R7 */
    *--pxTopOfStack = ( StackType_t ) 0x06060606UL; /* R6 */
    *--pxTopOfStack = ( StackType_t ) 0x05050505UL; /* R5 */
    *--pxTopOfStack = ( StackType_t ) 0x04040404UL; /* R4 */
    *--pxTopOfStack = ( StackType_t ) 0x03030303UL; /* R3 */
    *--pxTopOfStack = ( StackType_t ) 0x02020202UL; /* R2 */
    *--pxTopOfStack = ( StackType_t ) 0x01010101UL; /* R1 */
    *--pxTopOfStack = ( StackType_t ) pvParameters;  /* R0 */

    StackType_t spsr = portINITIAL_SPSR;
    if ( ( ( uint32_t ) pxCode & 0x01UL ) != 0U )
    {
        spsr |= portTHUMB_MODE_BIT;
    }
    *--pxTopOfStack = spsr;
    *--pxTopOfStack = portNO_CRITICAL_SECTION_NESTING;
    return pxTopOfStack;
}

BaseType_t xPortStartScheduler( void )
{
    s3c2416_setup_tick_timer( configTICK_RATE_HZ );
    vPortISRStartFirstTask();
    return 0;
}

void vPortEndScheduler( void )
{
}

void vPortDisableInterrupts( void )
{
    uint32_t tmp;
    __asm volatile (
        "mrs %0, cpsr\n"
        "orr %0, %0, #0x80\n"
        "msr cpsr_c, %0\n"
        : "=r"(tmp) : : "memory" );
}

void vPortEnableInterrupts( void )
{
    uint32_t tmp;
    __asm volatile (
        "mrs %0, cpsr\n"
        "bic %0, %0, #0x80\n"
        "msr cpsr_c, %0\n"
        : "=r"(tmp) : : "memory" );
}

void vPortEnterCritical( void )
{
    portDISABLE_INTERRUPTS();
    ulCriticalNesting++;
}

void vPortExitCritical( void )
{
    if ( ulCriticalNesting > portNO_CRITICAL_SECTION_NESTING )
    {
        ulCriticalNesting--;
        if ( ulCriticalNesting == portNO_CRITICAL_SECTION_NESTING )
        {
            portENABLE_INTERRUPTS();
        }
    }
}
