/**
 * @file Ports/hp39gii/bootloader/Hal/interrupt_up.cpp
 * @brief IRQ dispatch and controller interface
 */



#include "interrupt_up.h"
#include "debug.h"

#include "hw_irq.h"
#include "reg_model.hpp"

#include "FreeRTOS.h"
#include "task.h"

IRQNumber CurrentIRQNumber;

//IRQList IRQLists[MAX_IRQ_NUM];

/**
void up_register_ISR(IRQNumber ISRNum, IRQTypes IRQType, IRQCallback cb)
{
    IRQLists[ISRNum].IRQType = IRQType;
    IRQLists[ISRNum].cb = cb;
}
*/

// ISR callbacks defined with C linkage in the peripheral drivers.
extern "C" {
void usb_dcd_isr(void);

void portMTD_ISR();
bool portMTD_DMA_ISR();

bool portMTD_ECC_ISR();
void portDISP_ISR();
void port_LRADC_IRQ(uint32_t ch);
void portPowerIRQ(uint32_t nirq);
void portDAC_IRQ(uint32_t IRQn);
void idle_wfi_on_irq_entry(void);
}

void up_isr(void) {
    idle_wfi_on_irq_entry();
    CurrentIRQNumber = reg::ICOLL_VECTOR::B().IRQVECTOR  ;
    switch (CurrentIRQNumber)
    {
    case HW_IRQ_TIMER0:
        // Acknowledge TIMER0 and advance the FreeRTOS tick inline on the hot ISR path.
        reg::TIMROT_TIMCTRLn::clr(0, reg::TIMROT_TIMCTRLn_::IRQ::mask);
        if( xTaskIncrementTick() != pdFALSE )
	    {	
	    	vTaskSwitchContext();
	    }
        break;
    case HW_IRQ_USB_CTRL:
        usb_dcd_isr();
        break; 
    case HW_IRQ_GPMI:
        portMTD_ISR();
        break;
    case HW_IRQ_GPMI_DMA:
        if (portMTD_DMA_ISR()) {
            vTaskSwitchContext();
        }
        break;
    case HW_IRQ_ECC8_IRQ:
        if (portMTD_ECC_ISR()) {
            vTaskSwitchContext();
        }
        break;
    case HW_IRQ_LCDIF_DMA:
    case HW_IRQ_LCDIF_ERROR:
        portDISP_ISR();
        break;
        
    case HW_IRQ_LRADC_CH0:
        port_LRADC_IRQ(0);
        break;
    case HW_IRQ_LRADC_CH1:
        port_LRADC_IRQ(1);
        break;
    case HW_IRQ_LRADC_CH2:
        port_LRADC_IRQ(2);
        break;
    case HW_IRQ_LRADC_CH3:
        port_LRADC_IRQ(3);
        break;
    case HW_IRQ_LRADC_CH4:
        port_LRADC_IRQ(4);
        break;
    case HW_IRQ_LRADC_CH5:
        port_LRADC_IRQ(5);
        break;
    case HW_IRQ_LRADC_CH6:
        port_LRADC_IRQ(6);
        break;
    case HW_IRQ_LRADC_CH7:
        port_LRADC_IRQ(7);
        break;    
    case HW_IRQ_VDD5V:
    case HW_IRQ_VDD5V_DROOP:
    case HW_IRQ_VDD18_BRNOUT:
    case HW_IRQ_VDDD_BRNOUT:
    case HW_IRQ_VDDIO_BRNOUT:
    case HW_IRQ_BATT_BRNOUT:
    case 63:
        portPowerIRQ(CurrentIRQNumber);
        break;
#ifdef ENABLE_AUIDIOOUT
    case HW_IRQ_DAC_DMA:
    case HW_IRQ_DAC_ERROR:
        portDAC_IRQ(CurrentIRQNumber);
        break;
#endif
    default:
        INFO("ERR IRQNum:%d\n", CurrentIRQNumber);
    }

    portAckIRQ(CurrentIRQNumber);
}

void IRQInit() {
    portIRQCtrlInit();
}
