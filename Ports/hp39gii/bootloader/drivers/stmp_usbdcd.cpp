/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_usbdcd.cpp
 * @brief USB DCD driver
 */

/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2018, hathach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * This file is part of the TinyUSB stack.
 */

#include "tusb_option.h"

#include "device/dcd.h"

#include "reg_model.hpp"

#include "hw_irq.h"

#include "interrupt_up.h"
#include "mmu.h"
#include "stmp_board.hpp"

extern char __dma_start[];
extern char __dma_end[];

static inline bool is_dma_coherent_buf(const void *buf, uint32_t len) {
    if (buf == nullptr) {
        return true;
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(buf);
    const uintptr_t start = reinterpret_cast<uintptr_t>(__dma_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(__dma_end);
    return (addr >= start) && (len <= (end - start)) && (addr <= (end - len));
}

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

// ENDPTCTRL
enum {
  ENDPTCTRL_STALL          = TU_BIT(0),
  ENDPTCTRL_TOGGLE_INHIBIT = TU_BIT(5), ///< used for test only
  ENDPTCTRL_TOGGLE_RESET   = TU_BIT(6),
  ENDPTCTRL_ENABLE         = TU_BIT(7)
};

// USBCMD
enum {
  USBCMD_RUN_STOP         = TU_BIT(0),
  USBCMD_RESET            = TU_BIT(1),
  USBCMD_SETUP_TRIPWIRE   = TU_BIT(13),
  USBCMD_ADD_QTD_TRIPWIRE = TU_BIT(14)  ///< This bit is used as a semaphore to ensure the to proper addition of a new dTD to an active (primed) endpoint’s linked list. This bit is set and cleared by software during the process of adding a new dTD
};
// Interrupt Threshold bit 23:16

// USBSTS, USBINTR
enum {
  INTR_USB         = TU_BIT(0),
  INTR_ERROR       = TU_BIT(1),
  INTR_PORT_CHANGE = TU_BIT(2),
  INTR_RESET       = TU_BIT(6),
  INTR_SOF         = TU_BIT(7),
  INTR_SUSPEND     = TU_BIT(8),
  INTR_NAK         = TU_BIT(16)
};

// PORTSC1
#define PORTSC1_PORT_SPEED_POS    26

enum {
  PORTSC1_CURRENT_CONNECT_STATUS = TU_BIT(0),
  PORTSC1_FORCE_PORT_RESUME      = TU_BIT(6),
  PORTSC1_SUSPEND                = TU_BIT(7),
  PORTSC1_FORCE_FULL_SPEED       = TU_BIT(24),
  PORTSC1_PORT_SPEED             = TU_BIT(26) | TU_BIT(27)
};

// OTGSC
enum {
  OTGSC_VBUS_DISCHARGE          = TU_BIT(0),
  OTGSC_VBUS_CHARGE             = TU_BIT(1),
//  OTGSC_HWASSIST_AUTORESET    = TU_BIT(2),
  OTGSC_OTG_TERMINATION         = TU_BIT(3), ///< Must set to 1 when OTG go to device mode
  OTGSC_DATA_PULSING            = TU_BIT(4),
  OTGSC_ID_PULLUP               = TU_BIT(5),
//  OTGSC_HWASSIT_DATA_PULSE    = TU_BIT(6),
//  OTGSC_HWASSIT_BDIS_ACONN    = TU_BIT(7),
  OTGSC_ID                      = TU_BIT(8), ///< 0 = A device, 1 = B Device
  OTGSC_A_VBUS_VALID            = TU_BIT(9),
  OTGSC_A_SESSION_VALID         = TU_BIT(10),
  OTGSC_B_SESSION_VALID         = TU_BIT(11),
  OTGSC_B_SESSION_END           = TU_BIT(12),
  OTGSC_1MS_TOGGLE              = TU_BIT(13),
  OTGSC_DATA_BUS_PULSING_STATUS = TU_BIT(14),
};

// USBMode
enum {
  USBMODE_CM_DEVICE = 2,
  USBMODE_CM_HOST   = 3,

  USBMODE_SLOM = TU_BIT(3),
  USBMODE_SDIS = TU_BIT(4),

  USBMODE_VBUS_POWER_SELECT = TU_BIT(5), // Enable for LPC18XX/43XX in host most only
};

#define __I volatile const /*!< defines 'read only' permissions      */
#define __O volatile       /*!< defines 'write only' permissions     */
#define __IO volatile      /*!< defines 'read / write' permissions   */

// Device Registers
typedef struct
{
    //------------- ID + HW Parameter Registers-------------//
    __I uint32_t TU_RESERVED[64]; ///< For iMX RT10xx, but not used by LPC18XX/LPC43XX

    //------------- Capability Registers-------------//
    __I uint8_t CAPLENGTH; ///< Capability Registers Length
    __I uint8_t TU_RESERVED[1];
    __I uint16_t HCIVERSION; ///< Host Controller Interface Version

    __I uint32_t HCSPARAMS; ///< Host Controller Structural Parameters
    __I uint32_t HCCPARAMS; ///< Host Controller Capability Parameters
    __I uint32_t TU_RESERVED[5];

    __I uint16_t DCIVERSION; ///< Device Controller Interface Version
    __I uint8_t TU_RESERVED[2];

    __I uint32_t DCCPARAMS; ///< Device Controller Capability Parameters
    __I uint32_t TU_RESERVED[6];

    //------------- Operational Registers -------------//
    __IO uint32_t USBCMD;  ///< USB Command Register
    __IO uint32_t USBSTS;  ///< USB Status Register
    __IO uint32_t USBINTR; ///< Interrupt Enable Register
    __IO uint32_t FRINDEX; ///< USB Frame Index
    __I uint32_t TU_RESERVED;
    __IO uint32_t DEVICEADDR;    ///< Device Address
    __IO uint32_t ENDPTLISTADDR; ///< Endpoint List Address
    __I uint32_t TU_RESERVED;
    __IO uint32_t BURSTSIZE;    ///< Programmable Burst Size
    __IO uint32_t TXFILLTUNING; ///< TX FIFO Fill Tuning
    uint32_t TU_RESERVED[4];
    __IO uint32_t ENDPTNAK;   ///< Endpoint NAK
    __IO uint32_t ENDPTNAKEN; ///< Endpoint NAK Enable
    __I uint32_t TU_RESERVED;
    __IO uint32_t PORTSC1; ///< Port Status & Control
    __I uint32_t TU_RESERVED[7];
    __IO uint32_t OTGSC;          ///< On-The-Go Status & control
    __IO uint32_t USBMODE;        ///< USB Device Mode
    __IO uint32_t ENDPTSETUPSTAT; ///< Endpoint Setup Status
    __IO uint32_t ENDPTPRIME;     ///< Endpoint Prime
    __IO uint32_t ENDPTFLUSH;     ///< Endpoint Flush
    __I uint32_t ENDPTSTAT;       ///< Endpoint Status
    __IO uint32_t ENDPTCOMPLETE;  ///< Endpoint Complete
    __IO uint32_t ENDPTCTRL[5];   ///< Endpoint Control 0 - 4
} dcd_registers_t;





// Queue Transfer Descriptor
typedef struct
{
    // Word 0: Next QTD Pointer
    uint32_t next; ///< Next link pointer This field contains the physical memory address of the next dTD to be processed

    // Word 1: qTQ Token
    uint32_t : 3;
    volatile uint32_t xact_err : 1;
    uint32_t : 1;
    volatile uint32_t buffer_err : 1;
    volatile uint32_t halted : 1;
    volatile uint32_t active : 1;
    uint32_t : 2;
    uint32_t iso_mult_override : 2; ///< This field can be used for transmit ISOs to override the MULT field in the dQH. This field must be zero for all packet types that are not transmit-ISO.
    uint32_t : 3;
    uint32_t int_on_complete : 1;
    volatile uint32_t total_bytes : 15;
    uint32_t : 0;

    // Word 2-6: Buffer Page Pointer List, Each element in the list is a 4K page aligned, physical memory address. The lower 12 bits in each pointer are reserved (except for the first one) as each memory pointer must reference the start of a 4K page
    uint32_t buffer[5]; ///< buffer1 has frame_n for TODO Isochronous

    //------------- DCD Area -------------//
    uint16_t expected_bytes;
    uint8_t reserved[2];
} dcd_qtd_t;

TU_VERIFY_STATIC(sizeof(dcd_qtd_t) == 32, "size is not correct");



// Queue Head
typedef struct
{
    // Word 0: Capabilities and Characteristics
    uint32_t : 15;                  ///< Number of packets executed per transaction descriptor 00 - Execute N transactions as demonstrated by the USB variable length protocol where N is computed using Max_packet_length and the Total_bytes field in the dTD. 01 - Execute one transaction 10 - Execute two transactions 11 - Execute three transactions Remark: Non-isochronous endpoints must set MULT = 00. Remark: Isochronous endpoints must set MULT = 01, 10, or 11 as needed.
    uint32_t int_on_setup : 1;      ///< Interrupt on setup This bit is used on control type endpoints to indicate if USBINT is set in response to a setup being received.
    uint32_t max_package_size : 11; ///< This directly corresponds to the maximum packet size of the associated endpoint (wMaxPacketSize)
    uint32_t : 2;
    uint32_t zero_length_termination : 1; ///< This bit is used for non-isochronous endpoints to indicate when a zero-length packet is received to terminate transfers in case the total transfer length is “multiple”. 0 - Enable zero-length packet to terminate transfers equal to a multiple of Max_packet_length (default). 1 - Disable zero-length packet on transfers that are equal in length to a multiple Max_packet_length.
    uint32_t iso_mult : 2;                ///<
    uint32_t : 0;

    // Word 1: Current qTD Pointer
    volatile uint32_t qtd_addr;

    // Word 2-9: Transfer Overlay
    volatile dcd_qtd_t qtd_overlay;

    // Word 10-11: Setup request (control OUT only)
    volatile tusb_control_request_t setup_request;

    //--------------------------------------------------------------------+
    /// Due to the fact QHD is 64 bytes aligned but occupies only 48 bytes
    /// thus there are 16 bytes padding free that we can make use of.
    //--------------------------------------------------------------------+
    uint8_t reserved[16];
} dcd_qhd_t;

TU_VERIFY_STATIC(sizeof(dcd_qhd_t) == 64, "size is not correct");


//--------------------------------------------------------------------+
// Variables
//--------------------------------------------------------------------+

typedef struct
{
    dcd_registers_t *regs;  // registers
    const uint32_t irqnum; // IRQ number
    const uint8_t ep_count; // Max bi-directional Endpoints
} dcd_controller_t;

static constexpr uint8_t kEndpointCount = sizeof(dcd_registers_t::ENDPTCTRL) / sizeof(uint32_t);
static_assert(kEndpointCount == TUP_DCD_ENDPOINT_MAX);
static constexpr uint8_t QHD_MAX = kEndpointCount * 2u; // One queue head per direction.

// USB controller register block base (REGS_BASE 0x80000000 + 0x80000); this
// MMIO overlay lives outside the typed reg model (accessed via dcd_registers_t).
static constexpr uintptr_t REGS_USBCTRL_BASE = 0x80080000u;

static const dcd_controller_t _dcd_controller[] =
{
    {.regs = (dcd_registers_t *)REGS_USBCTRL_BASE, .irqnum = VECTOR_IRQ_USB_CTRL, .ep_count = kEndpointCount}
};

#define QTD_NEXT_INVALID 0x01

typedef struct {
    // Must be at 2K alignment
    dcd_qhd_t qhd[QHD_MAX] TU_ATTR_ALIGNED(64);
    dcd_qtd_t qtd[QHD_MAX] TU_ATTR_ALIGNED(32); // for portability, TinyUSB only queue 1 TD for each Qhd
} dcd_data_t;

// Internal linkage lets -Os inline bus_reset into dcd_int_handler.
static void bus_reset(uint8_t rhport);
extern "C" void dcd_edpt_close_all(uint8_t rhport);

class UsbDcd {
    CFG_TUSB_MEM_SECTION TU_ATTR_ALIGNED(2048) static dcd_data_t _dcd_data;

    friend void ::bus_reset(uint8_t rhport);
    friend void ::dcd_init(uint8_t rhport);
    friend void ::dcd_int_handler(uint8_t rhport);
    friend void ::dcd_edpt_close_all(uint8_t rhport);
    friend bool ::dcd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const* p_endpoint_desc);
    friend bool ::dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t* buffer, uint16_t total_bytes);
};

// Defined out-of-line in .bss; GCC 10 emits an init guard (.init_array) for static inline aggregates.
CFG_TUSB_MEM_SECTION TU_ATTR_ALIGNED(2048) dcd_data_t UsbDcd::_dcd_data;


//--------------------------------------------------------------------+
// HELPER
//--------------------------------------------------------------------+
// index to bit position in register
static inline uint8_t ep_idx2bit(uint8_t ep_idx) {
    return ep_idx / 2 + ((ep_idx % 2) ? 16 : 0);
}

static void qtd_init(dcd_qtd_t *p_qtd, void *data_ptr, uint16_t total_bytes) {
    tu_memclr(p_qtd, sizeof(dcd_qtd_t));

    p_qtd->next = QTD_NEXT_INVALID;
    p_qtd->active = 1;
    p_qtd->total_bytes = p_qtd->expected_bytes = total_bytes;

    if (data_ptr != NULL) {
        p_qtd->buffer[0] = (uint32_t)data_ptr;
        for (uint8_t i = 1; i < 5; i++) {
            p_qtd->buffer[i] |= tu_align4k(p_qtd->buffer[i - 1]) + 4096;
        }
    }
}

//--------------------------------------------------------------------+
// Controller API
//--------------------------------------------------------------------+

static void bus_reset(uint8_t rhport) {
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;

    // The reset value for all endpoint types is the control endpoint. If one endpoint
    // direction is enabled and the paired endpoint of opposite direction is disabled, then the
    // endpoint type of the unused direction must be changed from the control type to any other
    // type (e.g. bulk). Leaving an un-configured endpoint control will cause undefined behavior
    // for the data PID tracking on the active endpoint.
    for (int i = 1; i < _dcd_controller[rhport].ep_count; i++) {
        dcd_reg->ENDPTCTRL[i] = (TUSB_XFER_BULK << 2) | (TUSB_XFER_BULK << 18);
    }

    //------------- Clear All Registers -------------//
    dcd_reg->ENDPTNAK = dcd_reg->ENDPTNAK;
    dcd_reg->ENDPTNAKEN = 0;
    dcd_reg->USBSTS = dcd_reg->USBSTS;
    dcd_reg->ENDPTSETUPSTAT = dcd_reg->ENDPTSETUPSTAT;
    dcd_reg->ENDPTCOMPLETE = dcd_reg->ENDPTCOMPLETE;

    dcd_reg->ENDPTPRIME = 0;
    while (dcd_reg->ENDPTPRIME) {
    }
    dcd_reg->ENDPTFLUSH = 0xFFFFFFFF;
    while (dcd_reg->ENDPTFLUSH) {
    }
    // read reset bit in portsc

    //------------- Queue Head & Queue TD -------------//
    tu_memclr(&UsbDcd::_dcd_data, sizeof(dcd_data_t));
    //------------- Set up Control Endpoints (0 OUT, 1 IN) -------------//
    UsbDcd::_dcd_data.qhd[0].zero_length_termination = 1;
    UsbDcd::_dcd_data.qhd[1].zero_length_termination = 1;
    UsbDcd::_dcd_data.qhd[0].max_package_size = CFG_TUD_ENDPOINT0_SIZE;
    UsbDcd::_dcd_data.qhd[1].max_package_size = CFG_TUD_ENDPOINT0_SIZE;
    UsbDcd::_dcd_data.qhd[0].qtd_overlay.next = QTD_NEXT_INVALID;
    UsbDcd::_dcd_data.qhd[1].qtd_overlay.next = QTD_NEXT_INVALID;

    UsbDcd::_dcd_data.qhd[0].int_on_setup = 1; // OUT only
}


/*------------------------------------------------------------------*/
/** Device API
 *------------------------------------------------------------------*/

void usb_phy_clkctrl_enable(bool enable) {
    if (enable)
        reg::CLKCTRL_PLLCTRL0::set(reg::CLKCTRL_PLLCTRL0_::EN_USB_CLKS::mask);
    else
        reg::CLKCTRL_PLLCTRL0::clr(reg::CLKCTRL_PLLCTRL0_::EN_USB_CLKS::mask);
}

bool usb_phy_clkctrl_is_usb_enabled(void) {
    return reg::CLKCTRL_PLLCTRL0::B().EN_USB_CLKS;
}

void usb_phy_enable_usb_controller(bool enable) {
    if (enable)
        reg::DIGCTL_CTRL::clr(reg::DIGCTL_CTRL_::USB_CLKGATE::mask);
    else
        reg::DIGCTL_CTRL::set(reg::DIGCTL_CTRL_::USB_CLKGATE::mask);
}

void usb_phy_pwr_enable(bool enable) {
    if (enable) {


        reg::USBPHY_PWD::clr(0xffffffff);

    } else {

        reg::USBPHY_PWD::set(0xffffffff);

    }
}

bool usb_phy_power_usb_detect(void) {
    return reg::POWER_STS::B().VDD5V_GT_VDDIO;
}

void usb_phy_enable(bool on) {
    if (on) {
        usb_phy_clkctrl_enable(true);
        usb_phy_pwr_enable(true);
        usb_phy_enable_usb_controller(true);
    } else {
        usb_phy_enable_usb_controller(false);
        usb_phy_pwr_enable(false);
        usb_phy_clkctrl_enable(false);
    }
}


//--------------------------------------------------------------------+
// ISR
//--------------------------------------------------------------------+
void dcd_int_handler(uint8_t rhport) {
    dcd_registers_t *const dcd_reg = _dcd_controller[rhport].regs;

    uint32_t int_enable = dcd_reg->USBINTR;
    uint32_t int_status = dcd_reg->USBSTS & int_enable;
    dcd_reg->USBSTS = int_status; // Acknowledge handled interrupt

    // disabled interrupt sources
    if (int_status == 0)
        return;

    if (int_status & INTR_RESET) {

        bus_reset(rhport);

        uint32_t speed = (dcd_reg->PORTSC1 & PORTSC1_PORT_SPEED) >> PORTSC1_PORT_SPEED_POS;
        dcd_event_bus_reset(rhport, (tusb_speed_t)speed, true);
    }

    if (int_status & INTR_SUSPEND) {
        if (dcd_reg->PORTSC1 & PORTSC1_SUSPEND) {
            // Note: Host may delay more than 3 ms before and/or after bus reset before doing enumeration.
            if ((dcd_reg->DEVICEADDR >> 25) & 0x0f) {
                dcd_event_bus_signal(rhport, DCD_EVENT_SUSPEND, true);
            }
        }
    }

    // STMP3770/ChipIdea device mode does not reliably drive PORTSC1.CCS without OTGSC/VBUS
    // integration; leaving INTR_PORT_CHANGE unplug handling disabled avoids false disconnects.

    if (int_status & INTR_USB) {
        uint32_t const edpt_complete = dcd_reg->ENDPTCOMPLETE;
        dcd_reg->ENDPTCOMPLETE = edpt_complete; // acknowledge

        if (dcd_reg->ENDPTSETUPSTAT) {
            //------------- Set up Received -------------//
            // 23.10.10.2 Operational model for setup transfers
            dcd_reg->ENDPTSETUPSTAT = dcd_reg->ENDPTSETUPSTAT; // acknowledge

            dcd_event_setup_received(rhport, (uint8_t *)&UsbDcd::_dcd_data.qhd[0].setup_request, true);
        }

        if (edpt_complete) {
            for (uint8_t ep_idx = 0; ep_idx < QHD_MAX; ep_idx++) {
                if (tu_bit_test(edpt_complete, ep_idx2bit(ep_idx))) {
                    // 23.10.12.3 Failed QTD also get ENDPTCOMPLETE set
                    dcd_qtd_t *p_qtd = &UsbDcd::_dcd_data.qtd[ep_idx];

                    uint8_t result = p_qtd->halted ? XFER_RESULT_STALLED : (p_qtd->xact_err || p_qtd->buffer_err) ? XFER_RESULT_FAILED
                                                                                                                  : XFER_RESULT_SUCCESS;

                    uint8_t const ep_addr = (ep_idx / 2) | ((ep_idx & 0x01) ? TUSB_DIR_IN_MASK : 0);
                    dcd_event_xfer_complete(rhport, ep_addr, p_qtd->expected_bytes - p_qtd->total_bytes, result, true); // only number of bytes in the IOC qtd
                }
            }
        }
    }

    if (int_status & INTR_SOF) {
        dcd_event_bus_signal(rhport, DCD_EVENT_SOF, true);
    }

    if (int_status & INTR_NAK) {
    }
    if (int_status & INTR_ERROR)
        TU_ASSERT(false, );

}

extern "C" void usb_dcd_isr(void)
{
    dcd_int_handler(0);
}


// Initialize controller to device mode
void dcd_init (uint8_t rhport)
{

    tu_memclr(&UsbDcd::_dcd_data, sizeof(dcd_data_t));
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;

    portEnableIRQ(HW_IRQ_USB_CTRL, true);
    usb_phy_enable(true);
    
    //usb_drv_reset();

    dcd_reg->USBCMD = dcd_reg->USBCMD | USBCMD_RESET;
    while (dcd_reg->USBCMD & USBCMD_RESET) {
    }
    //REG_USBMODE = USBMODE_CTRL_MODE_DEVICE;
    // Set mode to device, must be set immediately after reset
    dcd_reg->USBMODE = USBMODE_CM_DEVICE;
    dcd_reg->OTGSC = OTGSC_VBUS_DISCHARGE | OTGSC_OTG_TERMINATION;
    //REG_DEVICEADDR = 0;

    dcd_reg->ENDPTLISTADDR = (uint32_t)((uint8_t *)UsbDcd::_dcd_data.qhd); // Endpoint List Address has to be 2K alignment
    //printf("ep addr %08x %08x\n",UsbDcd::_dcd_data.qhd,dcd_reg->ENDPTLISTADDR);

    dcd_reg->USBSTS = dcd_reg->USBSTS;
    dcd_reg->USBINTR = INTR_USB | INTR_ERROR | INTR_PORT_CHANGE | INTR_RESET | INTR_SUSPEND /*| INTR_SOF*/;

    dcd_reg->USBCMD = dcd_reg->USBCMD & ~0x00FF0000U; // Interrupt Threshold Interval = 0
    dcd_reg->USBCMD = dcd_reg->USBCMD | USBCMD_RUN_STOP; // Connect
}

// Enable device interrupt
void dcd_int_enable (uint8_t rhport)
{
  portEnableIRQ(HW_IRQ_USB_CTRL, true);
}

// Disable device interrupt
void dcd_int_disable (uint8_t rhport)
{
  portEnableIRQ(HW_IRQ_USB_CTRL, false);
}

// Receive Set Address request, mcu port must also include status IN response
void dcd_set_address (uint8_t rhport, uint8_t dev_addr)
{
    dcd_edpt_xfer(rhport, tu_edpt_addr(0, TUSB_DIR_IN), NULL, 0);

    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->DEVICEADDR = (dev_addr << 25) | TU_BIT(24);
}

// Wake up host
void dcd_remote_wakeup (uint8_t rhport)
{
  (void) rhport;
}

// Connect by enabling internal pull-up resistor on D+/D-
void dcd_connect(uint8_t rhport)
{
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->USBCMD = dcd_reg->USBCMD | USBCMD_RUN_STOP;
}

// Disconnect by disabling internal pull-up resistor on D+/D-
void dcd_disconnect(uint8_t rhport)
{
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->USBCMD = dcd_reg->USBCMD & ~USBCMD_RUN_STOP;
}

void dcd_sof_enable(uint8_t rhport, bool en)
{
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    if (en) {
        dcd_reg->USBINTR = dcd_reg->USBINTR | INTR_SOF;
    } else {
        dcd_reg->USBINTR = dcd_reg->USBINTR & ~INTR_SOF;
    }
}

//--------------------------------------------------------------------+
// Endpoint API
//--------------------------------------------------------------------+
void dcd_edpt_close_all (uint8_t rhport)
{
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    const uint32_t non_ep0_mask = 0xFFFEFFFEu;

    for (uint8_t epnum = 1u; epnum < _dcd_controller[rhport].ep_count; ++epnum) {
        dcd_reg->ENDPTCTRL[epnum] = (TUSB_XFER_BULK << 2) | (TUSB_XFER_BULK << 18);
    }

    dcd_reg->ENDPTFLUSH = non_ep0_mask;
    uint32_t start = Board::getTime_ms();
    while ((dcd_reg->ENDPTFLUSH & non_ep0_mask) != 0u) {
        if (static_cast<uint32_t>(Board::getTime_ms() - start) >= 50u) {
            break;
        }
    }
    dcd_reg->ENDPTCOMPLETE = dcd_reg->ENDPTCOMPLETE & non_ep0_mask;

    for (uint8_t ep_idx = 2u; ep_idx < QHD_MAX; ++ep_idx) {
        tu_memclr(&UsbDcd::_dcd_data.qhd[ep_idx], sizeof(dcd_qhd_t));
        tu_memclr(&UsbDcd::_dcd_data.qtd[ep_idx], sizeof(dcd_qtd_t));
        UsbDcd::_dcd_data.qhd[ep_idx].qtd_overlay.next = QTD_NEXT_INVALID;
    }
}


// Configure endpoint's registers according to descriptor
bool dcd_edpt_open (uint8_t rhport, tusb_desc_endpoint_t const * p_endpoint_desc)
{
    // TODO not support ISO yet
    TU_VERIFY(p_endpoint_desc->bmAttributes.xfer != TUSB_XFER_ISOCHRONOUS);

    uint8_t const epnum = tu_edpt_number(p_endpoint_desc->bEndpointAddress);
    uint8_t const dir = tu_edpt_dir(p_endpoint_desc->bEndpointAddress);
    uint8_t const ep_idx = 2 * epnum + dir;

    // Must not exceed max endpoint number
    TU_ASSERT(epnum < _dcd_controller[rhport].ep_count);

    //------------- Prepare Queue Head -------------//
    dcd_qhd_t *p_qhd = &UsbDcd::_dcd_data.qhd[ep_idx];
    tu_memclr(p_qhd, sizeof(dcd_qhd_t));

    p_qhd->zero_length_termination = 1;
    p_qhd->max_package_size = p_endpoint_desc->wMaxPacketSize.size;
    p_qhd->qtd_overlay.next = QTD_NEXT_INVALID;

    //CleanInvalidateDCache_by_Addr((uint32_t*) &UsbDcd::_dcd_data, sizeof(dcd_data_t));
    // Enable EP Control
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint32_t const shift = dir ? 16u : 0u;
    uint32_t const ctrl_clear = (0x0Cu | ENDPTCTRL_STALL) << shift;
    uint32_t const ctrl_set = (static_cast<uint32_t>(p_endpoint_desc->bmAttributes.xfer << 2) |
                               ENDPTCTRL_ENABLE | ENDPTCTRL_TOGGLE_RESET) << shift;
    dcd_reg->ENDPTCTRL[epnum] = (dcd_reg->ENDPTCTRL[epnum] & ~ctrl_clear) | ctrl_set;

    //printf("p_endpoint_desc %08x\n",p_endpoint_desc->bmAttributes.xfer );
    return true;
}

// Submit a transfer, When complete dcd_event_xfer_complete() is invoked to notify the stack
bool dcd_edpt_xfer (uint8_t rhport, uint8_t ep_addr, uint8_t * buffer, uint16_t total_bytes)
{
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);
    uint8_t const ep_idx = 2 * epnum + dir;
    if (epnum == 0) {
        // follows UM 24.10.8.1.1 Setup packet handling using setup lockout mechanism
        // wait until ENDPTSETUPSTAT clears before priming data/status in response
        uint32_t start = Board::getTime_ms();
        while (dcd_reg->ENDPTSETUPSTAT & TU_BIT(0)) {
            if (static_cast<uint32_t>(Board::getTime_ms() - start) > 50u) {
                printf("USB TIME OUT!!\n");
                break;
            }
        }
    }

    dcd_qhd_t *p_qhd = &UsbDcd::_dcd_data.qhd[ep_idx];
    dcd_qtd_t *p_qtd = &UsbDcd::_dcd_data.qtd[ep_idx];

    qtd_init(p_qtd, buffer, total_bytes);
    p_qtd->int_on_complete = true;
    p_qhd->qtd_overlay.next = (uint32_t)((uint8_t *)p_qtd); // link qtd to qhd

    if ((buffer != nullptr) && (total_bytes > 0u) && !is_dma_coherent_buf(buffer, total_bytes)) {
        if (dir == TUSB_DIR_IN) {
            mmu_clean_dcache(reinterpret_cast<uint32_t>(buffer), total_bytes);
        } else {
            mmu_clean_invalidated_dcache(reinterpret_cast<uint32_t>(buffer), total_bytes);
        }
    }
    mmu_drain_buffer();
    // start transfer
    dcd_reg->ENDPTPRIME = TU_BIT(ep_idx2bit(ep_idx));

    return true;
}

// Stall endpoint
void dcd_edpt_stall (uint8_t rhport, uint8_t ep_addr)
{
    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);

    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->ENDPTCTRL[epnum] = dcd_reg->ENDPTCTRL[epnum] | (ENDPTCTRL_STALL << (dir ? 16 : 0));
}

// clear stall, data toggle is also reset to DATA0
void dcd_edpt_clear_stall (uint8_t rhport, uint8_t ep_addr)
{
    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);

    // data toggle also need to be reset
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->ENDPTCTRL[epnum] = dcd_reg->ENDPTCTRL[epnum] | (ENDPTCTRL_TOGGLE_RESET << (dir ? 16 : 0));
    dcd_reg->ENDPTCTRL[epnum] = dcd_reg->ENDPTCTRL[epnum] & ~(ENDPTCTRL_STALL << (dir ? 16 : 0));
}
