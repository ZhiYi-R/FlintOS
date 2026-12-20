/**
 * @file Ports/hp39gii/bootloader/drivers/stmp_gpmi.cpp
 * @brief GPMI NAND flash controller driver.
 */

#include "mtd_up.hpp"
#include "interrupt_up.h"

#include <string.h>

#include "reg_model.hpp"
#include "reg_values.hpp"

#include "hw_irq.h"
#include "debug.h"
#include "stmp_board.hpp"

//#define PR_NAND_WR_TIMING_STATUS   // enable NAND read/write timing instrumentation
#include "stmp_gpmi.hpp"

namespace {
constexpr uint32_t CHIP_SEL = 0u;
constexpr uint32_t NAND_DMA_Channel = 4u;
constexpr uint32_t GPMI_DMA_WAIT_TIMEOUT_US = 100000u;

constexpr uint32_t MASK_AND_REFERENCE_VALUE =
    reg::GPMI_COMPARE_::MASK::val(0x01u) | reg::GPMI_COMPARE_::REFERENCE::val(0x00u);

constexpr uint8_t NAND_CMD_READ0     = 0x00u;
constexpr uint8_t NAND_CMD_READSTART = 0x30u;
constexpr uint8_t NAND_CMD_ERASE1    = 0x60u;
constexpr uint8_t NAND_CMD_ERASE2    = 0xD0u;
constexpr uint8_t NAND_CMD_SEQIN     = 0x80u;
constexpr uint8_t NAND_CMD_PAGEPROG  = 0x10u;
constexpr uint8_t NAND_CMD_STATUS    = 0x70u;
} // namespace

__attribute__((section(".dma_bss"))) alignas(32) volatile GPMI_DMA_Desc Gpmi::chains_cmd[4];
__attribute__((section(".dma_bss"))) alignas(32) volatile GPMI_DMA_Desc Gpmi::chains_read[8 + 1];
__attribute__((section(".dma_bss"))) alignas(32) volatile GPMI_DMA_Desc Gpmi::chains_write[10 + 1];
__attribute__((section(".dma_bss"))) alignas(32) volatile GPMI_DMA_Desc Gpmi::chains_erase[8 + 1];

__attribute__((section(".dma_bss"))) alignas(32) uint32_t Gpmi::FlashSendCommandBuffer[8];
__attribute__((section(".dma_bss"))) alignas(32) uint32_t Gpmi::FlashSendParaBuffer[4];
__attribute__((section(".dma_bss"))) alignas(32) uint32_t Gpmi::FlashRecCommandBuffer[4];

__attribute__((section(".dma_bss"))) alignas(32) uint32_t Gpmi::GPMI_AuxiliaryBuffer[128 / 4];

void Gpmi::GPMI_EnableDMAChannel(bool enable)
{
    if (enable) {
        reg::APBH_CTRL0::clr(reg::APBH_CTRL0_::CLKGATE_CHANNEL::val(1u << NAND_DMA_Channel));
    } else {
        reg::APBH_CTRL0::set(reg::APBH_CTRL0_::CLKGATE_CHANNEL::val(1u << NAND_DMA_Channel));
    }
}

void Gpmi::GPMI_ResetDMAChannel()
{
    uint32_t timeout = 100000u;
    reg::APBH_CTRL0::set(reg::APBH_CTRL0_::RESET_CHANNEL::val(1u << NAND_DMA_Channel));
    while ((reg::APBH_CTRL0::B().RESET_CHANNEL & (1u << NAND_DMA_Channel)) && (--timeout > 0u)) {
        ;
    }
}

bool Gpmi::GPMI_WaitDMAPhore(uint32_t timeout_us)
{
    uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
    while (reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).PHORE != 0u) {
        if (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= timeout_us) {
            return false;
        }
    }
    return true;
}

bool Gpmi::GPMI_WaitDMADebugIdle(uint32_t timeout_us)
{
    uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
    while (reg::APBH_CHn_DEBUG2::B(NAND_DMA_Channel).AHB_BYTES != 0u ||
           reg::APBH_CHn_DEBUG2::B(NAND_DMA_Channel).APB_BYTES != 0u) {
        if (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= timeout_us) {
            return false;
        }
    }
    return true;
}

void Gpmi::GPMI_SetAccessTiming(GPMI_Timing_t timing)
{
    DeviceTimeOutCycles = nsToCycles(80000000ULL, 1000000000ULL / (GPMIFreq / 4096ULL), 0); // 80 ms
    uint32_t ds = static_cast<uint32_t>(nsToCycles(timing.DataSetup_ns, 1000000000ULL / GPMIFreq, 1));
    uint32_t dh = static_cast<uint32_t>(nsToCycles(timing.DataHold_ns, 1000000000ULL / GPMIFreq, 1));
    uint32_t as = static_cast<uint32_t>(nsToCycles(timing.AddressSetup_ns, 1000000000ULL / GPMIFreq, 0));
    INFO("DATA_SETUP:%lu\n", static_cast<unsigned long>(ds));
    INFO("DATA_HOLD:%lu\n", static_cast<unsigned long>(dh));
    INFO("ADDRESS_SETUP:%lu\n", static_cast<unsigned long>(as));

    reg::GPMI_TIMING0::wr(
        (reg::GPMI_TIMING0::rd() & ~(reg::GPMI_TIMING0_::DATA_SETUP::mask |
                                     reg::GPMI_TIMING0_::DATA_HOLD::mask |
                                     reg::GPMI_TIMING0_::ADDRESS_SETUP::mask)) |
        reg::GPMI_TIMING0_::DATA_SETUP::val(ds) |
        reg::GPMI_TIMING0_::DATA_HOLD::val(dh) |
        reg::GPMI_TIMING0_::ADDRESS_SETUP::val(as));

    reg::GPMI_TIMING1::wr(
        (reg::GPMI_TIMING1::rd() & ~reg::GPMI_TIMING1_::DEVICE_BUSY_TIMEOUT::mask) |
        reg::GPMI_TIMING1_::DEVICE_BUSY_TIMEOUT::val(static_cast<uint32_t>(DeviceTimeOutCycles)));

    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::DSAMPLE_TIME::mask | reg::GPMI_CTRL1_::BURST_EN::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::DSAMPLE_TIME::val(timing.SampleDelay_half_cyc) |
                         reg::GPMI_CTRL1_::BURST_EN::val(1));
}

void Gpmi::GPMI_ClockConfigure()
{
    uint32_t timeout = 100000u;

    reg::CLKCTRL_GPMI::wr(reg::CLKCTRL_GPMI::rd() & ~reg::CLKCTRL_GPMI_::CLKGATE::mask);
    reg::CLKCTRL_FRAC::clr(reg::CLKCTRL_FRAC_::CLKGATEIO::mask);

    reg::CLKCTRL_GPMI::wr(reg::CLKCTRL_GPMI_::DIV::val(2)); // 480 / 2 MHz
    while (reg::CLKCTRL_GPMI::B().BUSY && (--timeout > 0u)) {
        ;
    }
    INFO("GPMI CLK DIV:%d\n", reg::CLKCTRL_GPMI::B().DIV);

    reg::CLKCTRL_CLKSEQ::clr(reg::CLKCTRL_CLKSEQ_::BYPASS_GPMI::mask); // Set to HF

    GPMIFreq = 480000000ULL / 2ULL;
}

void Gpmi::GPMI_UpdateAddressCycles(uint8_t rowBytes)
{
    if (rowBytes != 3u) {
        rowBytes = 2u;
    }
    st.row_bytes = rowBytes;

    uint32_t rwAddrBytes = 1u + 2u + static_cast<uint32_t>(rowBytes); // 1 cmd + 2 col + rowBytes
    uint32_t eraseBytes = 1u + static_cast<uint32_t>(rowBytes);       // 1 cmd + rowBytes

    // Read chain
    chains_read[0].dma_cmd = (chains_read[0].dma_cmd & ~reg::APBH_CHn_CMD_::XFER_COUNT::mask) |
                             reg::APBH_CHn_CMD_::XFER_COUNT::val(rwAddrBytes);
    chains_read[0].gpmi_ctrl0 = (chains_read[0].gpmi_ctrl0 & ~reg::GPMI_CTRL0_::XFER_COUNT::mask) |
                                reg::GPMI_CTRL0_::XFER_COUNT::val(rwAddrBytes);
    chains_read[1].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + rwAddrBytes;

    // Write chain
    chains_write[0].dma_cmd = (chains_write[0].dma_cmd & ~reg::APBH_CHn_CMD_::XFER_COUNT::mask) |
                              reg::APBH_CHn_CMD_::XFER_COUNT::val(rwAddrBytes);
    chains_write[0].gpmi_ctrl0 = (chains_write[0].gpmi_ctrl0 & ~reg::GPMI_CTRL0_::XFER_COUNT::mask) |
                                 reg::GPMI_CTRL0_::XFER_COUNT::val(rwAddrBytes);
    chains_write[3].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + rwAddrBytes;
    chains_write[6].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + rwAddrBytes + 1u;

    // Erase chain
    chains_erase[0].dma_cmd = (chains_erase[0].dma_cmd & ~reg::APBH_CHn_CMD_::XFER_COUNT::mask) |
                              reg::APBH_CHn_CMD_::XFER_COUNT::val(eraseBytes);
    chains_erase[0].gpmi_ctrl0 = (chains_erase[0].gpmi_ctrl0 & ~reg::GPMI_CTRL0_::XFER_COUNT::mask) |
                                 reg::GPMI_CTRL0_::XFER_COUNT::val(eraseBytes);
    chains_erase[1].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + eraseBytes;
    chains_erase[4].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + eraseBytes + 1u;
}

void Gpmi::GPMI_DMAChainsInit()
{
    // ============================================Command Chains================================================
    // Phase 1: Wait for ready
    chains_cmd[0].dma_cmd =
        reg::APBH_CHn_CMD_::CMDWORDS::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(1) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_cmd[0].dma_bar = 0;
    chains_cmd[0].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WAIT_FOR_READY) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(0) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL);
    chains_cmd[0].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_cmd[1]);

    // Phase 2: Send command and address; Lock the nand flash
    chains_cmd[1].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_cmd[1].dma_bar = 0;
    chains_cmd[1].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(0) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(1) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_cmd[1].gpmi_compare = 0;
    chains_cmd[1].gpmi_eccctrl = 0;
    chains_cmd[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_cmd[2]);

    // Phase 3: Readback command result
    chains_cmd[2].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_WRITE);
    chains_cmd[2].dma_bar = 0;
    chains_cmd[2].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__READ) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(0) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(0);
    chains_cmd[2].gpmi_compare = 0;
    chains_cmd[2].gpmi_eccctrl = 0;
    chains_cmd[2].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_cmd[3]);

    // Phase 4: Terminate
    chains_cmd[3].dma_cmd =
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_cmd[3].dma_bar = 0;
    chains_cmd[3].dma_nxtcmdar = 0;

    // ============================================Read Chains================================================
    // Phase 1: issue NAND read setup command (CLE/ALE)
    chains_read[0].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1 + 4) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_read[0].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer);
    chains_read[0].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(1) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(1) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1 + 4);
    chains_read[0].gpmi_compare = 0;
    chains_read[0].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);
    chains_read[0].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[1]);

    // Phase 2: issue NAND read execute command (CLE)
    chains_read[1].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_read[1].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + 5u;
    chains_read[1].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(1) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_read[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[2]);

    // Phase 3: wait for ready (DATA)
    chains_read[2].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(1) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[2].dma_bar = 0;
    chains_read[2].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WAIT_FOR_READY) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::val(1) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(0);
    chains_read[2].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[3]);

    // Phase 4: psense compare (timeout check)
    chains_read[3].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_SENSE);
    chains_read[3].dma_bar = reinterpret_cast<uint32_t>(&chains_read[8]);
    chains_read[3].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[4]);

    // Phase 5: read 2K page + 19 byte aux via ECC8
    chains_read[4].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(6) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[4].dma_bar = 0;
    chains_read[4].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__READ) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(4 * (512 + 9) + (19 + 9));
    chains_read[4].gpmi_compare = 0;
    chains_read[4].gpmi_eccctrl =
        reg::GPMI_ECCCTRL_::ECC_CMD::val(reg::GPMI_ECCCTRL_sym::ECC_CMD__DECODE_4_BIT) |
        reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__ENABLE) |
        reg::GPMI_ECCCTRL_::BUFFER_MASK::val(0x10Fu);
    chains_read[4].gpmi_ecccount = reg::GPMI_ECCCOUNT_::COUNT::val(4 * (512 + 9) + (19 + 9));
    chains_read[4].gpmi_aux_ptr = reinterpret_cast<uint32_t>(GPMI_AuxiliaryBuffer);
    chains_read[4].gpmi_data_ptr = 0;
    chains_read[4].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[5]);

    // Phase 6: disable ECC block
    chains_read[5].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(1) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[5].dma_bar = 0;
    chains_read[5].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WAIT_FOR_READY) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(0);
    chains_read[5].gpmi_compare = 0;
    chains_read[5].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);
    chains_read[5].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[6]);

    // Phase 7: deassert nand lock
    chains_read[6].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[6].dma_bar = 0;
    chains_read[6].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_read[7]);

    // Phase 8: Terminate
    chains_read[7].dma_cmd =
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[7].dma_bar = 0;
    chains_read[7].dma_nxtcmdar = 0;

    // ERROR branch
    chains_read[8].dma_cmd =
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_read[8].dma_bar = 0;
    chains_read[8].dma_nxtcmdar = 0;

    // ============================================Write Chains================================================
    // Phase 1: issue NAND write setup command (CLE/ALE)
    chains_write[0].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[1]);
    chains_write[0].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1 + 4) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_write[0].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer);
    chains_write[0].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(1) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1 + 4);
    chains_write[0].gpmi_compare = 0;
    chains_write[0].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);

    // Phase 2: write the data payload (DATA)
    chains_write[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[2]);
    chains_write[1].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(4 * 512) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(4) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_write[1].dma_bar = 0;
    chains_write[1].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(4 * 512 + 19);
    chains_write[1].gpmi_compare = 0;
    chains_write[1].gpmi_eccctrl =
        reg::GPMI_ECCCTRL_::ECC_CMD::val(reg::GPMI_ECCCTRL_sym::ECC_CMD__ENCODE_4_BIT) |
        reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__ENABLE) |
        reg::GPMI_ECCCTRL_::BUFFER_MASK::val(0x10Fu);
    chains_write[1].gpmi_ecccount = reg::GPMI_ECCCOUNT_::COUNT::val(4 * (512 + 9) + (19 + 9));

    // Phase 3: write the aux payload (DATA)
    chains_write[2].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[3]);
    chains_write[2].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(19) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_write[2].dma_bar = 0;

    // Phase 4: issue NAND write execute command (CLE)
    chains_write[3].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[4]);
    chains_write[3].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_write[3].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + 5u;
    chains_write[3].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_write[3].gpmi_compare = 0;
    chains_write[3].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);

    // Phase 5: wait for ready
    chains_write[4].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[5]);
    chains_write[4].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(1) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_write[4].dma_bar = 0;
    chains_write[4].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WAIT_FOR_READY) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(0);

    // Phase 6: psense compare (timeout check)
    chains_write[5].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[6]);
    chains_write[5].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_SENSE);
    chains_write[5].dma_bar = reinterpret_cast<uint32_t>(&chains_write[10]);

    // Phase 7: issue NAND status command (CLE)
    chains_write[6].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[7]);
    chains_write[6].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_write[6].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + 6u;
    chains_write[6].gpmi_compare = 0;
    chains_write[6].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);
    chains_write[6].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);

    // Phase 8: read status and compare (DATA)
    chains_write[7].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[8]);
    chains_write[7].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(2) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_write[7].dma_bar = 0;
    chains_write[7].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__READ_AND_COMPARE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_write[7].gpmi_compare = MASK_AND_REFERENCE_VALUE;

    // Phase 9: psense compare (status check)
    chains_write[8].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_write[9]);
    chains_write[8].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_SENSE);
    chains_write[8].dma_bar = reinterpret_cast<uint32_t>(&chains_write[10]);

    // Phase 10: emit GPMI interrupt
    chains_write[9].dma_nxtcmdar = 0;
    chains_write[9].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::CHAIN::val(0) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_write[9].dma_bar = 0;

    // ERROR branch
    chains_write[10].dma_cmd =
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_write[10].dma_bar = 0;
    chains_write[10].dma_nxtcmdar = 0;

    // ============================================Erase Chains================================================
    // Phase 1: issue NAND erase setup command (CLE/ALE)
    chains_erase[0].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[1]);
    chains_erase[0].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1 + 2) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_erase[0].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer);
    chains_erase[0].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(1) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1 + 2);
    chains_erase[0].gpmi_compare = 0;
    chains_erase[0].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);

    // Phase 2: issue NAND erase confirm command (CLE)
    chains_erase[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[2]);
    chains_erase[1].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_erase[1].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + 3u;
    chains_erase[1].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_erase[1].gpmi_compare = 0;
    chains_erase[1].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);

    // Phase 3: wait for ready
    chains_erase[2].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[3]);
    chains_erase[2].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(1) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_erase[2].dma_bar = 0;
    chains_erase[2].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WAIT_FOR_READY) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(0);

    // Phase 4: psense compare (timeout check)
    chains_erase[3].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[4]);
    chains_erase[3].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_SENSE);
    chains_erase[3].dma_bar = reinterpret_cast<uint32_t>(&chains_erase[8]);

    // Phase 5: setup read flash status command
    chains_erase[4].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[5]);
    chains_erase[4].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(1) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(3) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_READ);
    chains_erase[4].dma_bar = reinterpret_cast<uint32_t>(FlashSendCommandBuffer) + 4u;
    chains_erase[4].gpmi_compare = 0;
    chains_erase[4].gpmi_eccctrl = reg::GPMI_ECCCTRL_::ENABLE_ECC::val(reg::GPMI_ECCCTRL_sym::ENABLE_ECC__DISABLE);
    chains_erase[4].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__WRITE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__ENABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_CLE) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);

    // Phase 6: read status and compare (DATA)
    chains_erase[5].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[6]);
    chains_erase[5].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(2) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(1) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(1) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_erase[5].dma_bar = 0;
    chains_erase[5].gpmi_ctrl0 =
        reg::GPMI_CTRL0_::COMMAND_MODE::val(reg::GPMI_CTRL0_sym::COMMAND_MODE__READ_AND_COMPARE) |
        reg::GPMI_CTRL0_::WORD_LENGTH::val(reg::GPMI_CTRL0_sym::WORD_LENGTH__8_BIT) |
        reg::GPMI_CTRL0_::LOCK_CS::val(reg::GPMI_CTRL0_sym::LOCK_CS__DISABLED) |
        reg::GPMI_CTRL0_::CS::val(CHIP_SEL) |
        reg::GPMI_CTRL0_::ADDRESS::val(reg::GPMI_CTRL0_sym::ADDRESS__NAND_DATA) |
        reg::GPMI_CTRL0_::ADDRESS_INCREMENT::val(0) |
        reg::GPMI_CTRL0_::XFER_COUNT::val(1);
    chains_erase[5].gpmi_compare = MASK_AND_REFERENCE_VALUE;

    // Phase 7: psense compare (status check)
    chains_erase[6].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_erase[7]);
    chains_erase[6].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(0) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(0) |
        reg::APBH_CHn_CMD_::CHAIN::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__DMA_SENSE);
    chains_erase[6].dma_bar = reinterpret_cast<uint32_t>(&chains_erase[8]);

    // Phase 8: emit GPMI interrupt
    chains_erase[7].dma_nxtcmdar = 0;
    chains_erase[7].dma_cmd =
        reg::APBH_CHn_CMD_::XFER_COUNT::val(0) |
        reg::APBH_CHn_CMD_::CMDWORDS::val(0) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::NANDWAIT4READY::val(0) |
        reg::APBH_CHn_CMD_::NANDLOCK::val(0) |
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::CHAIN::val(0) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_erase[7].dma_bar = 0;

    // ERROR branch
    chains_erase[8].dma_cmd =
        reg::APBH_CHn_CMD_::IRQONCMPLT::val(1) |
        reg::APBH_CHn_CMD_::WAIT4ENDCMD::val(0) |
        reg::APBH_CHn_CMD_::SEMAPHORE::val(1) |
        reg::APBH_CHn_CMD_::COMMAND::val(reg::APBH_CHn_CMD_sym::COMMAND__NO_DMA_XFER);
    chains_erase[8].dma_bar = 0;
    chains_erase[8].dma_nxtcmdar = 0;

    GPMI_UpdateAddressCycles(st.row_bytes ? st.row_bytes : 2u);
}

void Gpmi::GPMIConfigure()
{
    st.row_bytes = 2u;
    st.pages_per_block = 64u;

    GPMI_ClockConfigure();
    GPMI_EnableDMAChannel(true);
    GPMI_ResetDMAChannel();

    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::DEV_RESET::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::DEV_RESET::val(reg::GPMI_CTRL1_sym::DEV_RESET__DISABLED));
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::ATA_IRQRDY_POLARITY::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::ATA_IRQRDY_POLARITY::val(reg::GPMI_CTRL1_sym::ATA_IRQRDY_POLARITY__ACTIVEHIGH));
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::GPMI_MODE::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::GPMI_MODE::val(reg::GPMI_CTRL1_sym::GPMI_MODE__NAND));

    GPMI_SetAccessTiming(defaultTiming);

    GPMI_DMAChainsInit();

    st.GPMI_curOpa = GPMI_OPA_NONE;

    portEnableIRQ(HW_IRQ_GPMI, true);
    portEnableIRQ(HW_IRQ_GPMI_DMA, true);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, true);

    reg::APBH_CTRL1::set(reg::APBH_CTRL1_::CH4_CMDCMPLT_IRQ_EN::mask);
    reg::ECC8_CTRL::set(reg::ECC8_CTRL_::COMPLETE_IRQ_EN::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::DEV_IRQ_EN::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::mask);
}

inline void Gpmi::waitLastOpa()
{
    (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
    (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);

    if (st.LastOpa == GPMI_OPA_ERASE) {
        uint32_t start = st.LastEraseTime;
        while (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) < defaultTiming.tBERS_us) {
            ;
        }
    }
}

inline void Gpmi::GPMI_sendCommand(uint32_t *cmd, uint32_t *para, uint16_t paraLen, uint32_t *buf, uint32_t RBlen, bool block)
{
    (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);

    if (para != nullptr && paraLen > 0u) {
        uint16_t maxPara = static_cast<uint16_t>(sizeof(FlashSendCommandBuffer) - 1u);
        if (cmd == FlashSendCommandBuffer && paraLen > maxPara) {
            paraLen = maxPara;
        }
        memcpy(reinterpret_cast<uint8_t *>(cmd) + 1, para, paraLen);
    }

    chains_cmd[1].dma_cmd = (chains_cmd[1].dma_cmd & ~reg::APBH_CHn_CMD_::XFER_COUNT::mask) |
                            reg::APBH_CHn_CMD_::XFER_COUNT::val(1u + paraLen);
    chains_cmd[1].dma_bar = reinterpret_cast<uint32_t>(cmd);

    chains_cmd[1].gpmi_ctrl0 = (chains_cmd[1].gpmi_ctrl0 & ~reg::GPMI_CTRL0_::XFER_COUNT::mask) |
                               reg::GPMI_CTRL0_::XFER_COUNT::val(1u + paraLen);

    if (buf != nullptr && RBlen > 0u) {
        chains_cmd[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_cmd[2]);

        chains_cmd[2].dma_cmd = (chains_cmd[2].dma_cmd & ~reg::APBH_CHn_CMD_::XFER_COUNT::mask) |
                                reg::APBH_CHn_CMD_::XFER_COUNT::val(RBlen);
        chains_cmd[2].gpmi_ctrl0 = (chains_cmd[2].gpmi_ctrl0 & ~reg::GPMI_CTRL0_::XFER_COUNT::mask) |
                                   reg::GPMI_CTRL0_::XFER_COUNT::val(RBlen);
        chains_cmd[2].dma_bar = reinterpret_cast<uint32_t>(buf);
    } else {
        chains_cmd[1].dma_nxtcmdar = reinterpret_cast<uint32_t>(&chains_cmd[3]);
    }

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_cmd[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    if (block) {
        (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
        (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
    }
}

inline void Gpmi::GPMI_ReadPage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block)
{
    volatile uint8_t *cmdBuf = reinterpret_cast<volatile uint8_t *>(FlashSendCommandBuffer);
    uint32_t idx = 0u;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_READ0;
    cmdBuf[idx++] = static_cast<uint8_t>(ColumnAddress & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((ColumnAddress >> 8) & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>(RowAddress & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((RowAddress >> 8) & 0xFFu);
    if (st.row_bytes >= 3u) {
        cmdBuf[idx++] = static_cast<uint8_t>((RowAddress >> 16) & 0xFFu);
    }
    cmdBuf[idx] = NAND_CMD_READSTART;

    if (data != nullptr) {
        chains_read[4].gpmi_data_ptr = reinterpret_cast<uint32_t>(data);
    } else {
        chains_read[4].gpmi_data_ptr = reinterpret_cast<uint32_t>(Mtd::getPageBuffer());
    }

    if (auxData != nullptr) {
        chains_read[4].gpmi_aux_ptr = reinterpret_cast<uint32_t>(auxData);
    } else {
        chains_read[4].gpmi_aux_ptr = reinterpret_cast<uint32_t>(GPMI_AuxiliaryBuffer);
    }

    MTD_INFO("WAIT MTD READ FIN\n");

    st.read_ecc_done = false;
    st.read_dma_done = false;
    st.read_ecc_res = 0x0E0E0E0Eu;
    st.ECC_FIN = false;
    st.ECCResult = 0x0E0E0E0Eu;
    st.GPMI_curOpa = GPMI_OPA_READ;

    __asm volatile("" ::: "memory");
#ifdef PR_NAND_WR_TIMING_STATUS
    st.pgrdt = reg::DIGCTL_MICROSECONDS::rd();
#endif
    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_read[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    MTD_INFO("MTD READ OPA SENT\n");

    if (block) {
        uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
        while ((reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).PHORE != 0u) || !st.ECC_FIN) {
            if (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= GPMI_DMA_WAIT_TIMEOUT_US) {
                break;
            }
        }
        (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
    }

    st.LastReadTime = reg::DIGCTL_MICROSECONDS::rd();
    st.LastOpa = GPMI_OPA_READ;
}

inline void Gpmi::GPMI_EraseBlock(uint32_t blockAddress, bool block)
{
    volatile uint8_t *cmdBuf = reinterpret_cast<volatile uint8_t *>(FlashSendCommandBuffer);
    uint32_t rowAddr = blockAddress * st.pages_per_block;
    uint32_t idx = 0u;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_ERASE1;
    cmdBuf[idx++] = static_cast<uint8_t>(rowAddr & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((rowAddr >> 8) & 0xFFu);
    if (st.row_bytes >= 3u) {
        cmdBuf[idx++] = static_cast<uint8_t>((rowAddr >> 16) & 0xFFu);
    }
    cmdBuf[idx++] = NAND_CMD_ERASE2;
    cmdBuf[idx] = NAND_CMD_STATUS;

    st.GPMI_curOpa = GPMI_OPA_ERASE;

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_erase[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    if (block) {
        (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
        (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
    }

    st.LastEraseTime = reg::DIGCTL_MICROSECONDS::rd();
    st.LastOpa = GPMI_OPA_ERASE;
}

inline void Gpmi::GPMI_WritePage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block)
{
    volatile uint8_t *cmdBuf = reinterpret_cast<volatile uint8_t *>(FlashSendCommandBuffer);
    uint32_t idx = 0u;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_SEQIN;
    cmdBuf[idx++] = static_cast<uint8_t>(ColumnAddress & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((ColumnAddress >> 8) & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>(RowAddress & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((RowAddress >> 8) & 0xFFu);
    if (st.row_bytes >= 3u) {
        cmdBuf[idx++] = static_cast<uint8_t>((RowAddress >> 16) & 0xFFu);
    }
    cmdBuf[idx++] = NAND_CMD_PAGEPROG;
    cmdBuf[idx] = NAND_CMD_STATUS;

    if (data == nullptr) {
        memset(Mtd::getPageBuffer(), 0xFF, 2048);
        chains_write[1].dma_bar = reinterpret_cast<uint32_t>(Mtd::getPageBuffer());
    } else {
        chains_write[1].dma_bar = reinterpret_cast<uint32_t>(data);
    }

    if (auxData == nullptr) {
        memset(GPMI_AuxiliaryBuffer, 0xFF, sizeof(GPMI_AuxiliaryBuffer));
        chains_write[2].dma_bar = reinterpret_cast<uint32_t>(GPMI_AuxiliaryBuffer);
    } else {
        chains_write[2].dma_bar = reinterpret_cast<uint32_t>(auxData);
    }

    st.GPMI_curOpa = GPMI_OPA_WRITE;
    __asm volatile("" ::: "memory");
#ifdef PR_NAND_WR_TIMING_STATUS
    st.pgwdt = reg::DIGCTL_MICROSECONDS::rd();
#endif
    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_write[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    if (block) {
        (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
        (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
    }

    st.LastProgTime = reg::DIGCTL_MICROSECONDS::rd();
    st.LastOpa = GPMI_OPA_WRITE;
}

inline void Gpmi::GPMI_CopyPage(uint32_t srcPage, uint32_t dstPage)
{
    volatile uint8_t *cmdBuf = reinterpret_cast<volatile uint8_t *>(FlashSendCommandBuffer);
    uint32_t idx = 0u;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_READ0;
    cmdBuf[idx++] = 0u;
    cmdBuf[idx++] = 0u;
    cmdBuf[idx++] = static_cast<uint8_t>(srcPage & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((srcPage >> 8) & 0xFFu);
    if (st.row_bytes >= 3u) {
        cmdBuf[idx++] = static_cast<uint8_t>((srcPage >> 16) & 0xFFu);
    }
    cmdBuf[idx] = NAND_CMD_READSTART;

    chains_read[4].gpmi_data_ptr = reinterpret_cast<uint32_t>(Mtd::getPageBuffer());
    chains_read[4].gpmi_aux_ptr = reinterpret_cast<uint32_t>(GPMI_AuxiliaryBuffer);

    st.read_ecc_done = false;
    st.read_dma_done = false;
    st.read_ecc_res = 0x0E0E0E0Eu;
    st.copy_read_done = false;
    st.copy_read_err = false;
    st.CopyECCResult = 0x0E0E0E0Eu;
    st.ECC_FIN = false;
    st.GPMI_CopyState = 0u;
    st.GPMI_curOpa = GPMI_OPA_COPY;

    __asm volatile("" ::: "memory");
    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_read[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    uint32_t start = reg::DIGCTL_MICROSECONDS::rd();
    while (!st.copy_read_done || (reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).PHORE != 0u)) {
        if (static_cast<uint32_t>(reg::DIGCTL_MICROSECONDS::rd() - start) >= GPMI_DMA_WAIT_TIMEOUT_US) {
            return;
        }
    }

    if (st.copy_read_err) {
        return;
    }

    (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);

    idx = 0u;
    cmdBuf[idx++] = NAND_CMD_SEQIN;
    cmdBuf[idx++] = 0u;
    cmdBuf[idx++] = 0u;
    cmdBuf[idx++] = static_cast<uint8_t>(dstPage & 0xFFu);
    cmdBuf[idx++] = static_cast<uint8_t>((dstPage >> 8) & 0xFFu);
    if (st.row_bytes >= 3u) {
        cmdBuf[idx++] = static_cast<uint8_t>((dstPage >> 16) & 0xFFu);
    }
    cmdBuf[idx++] = NAND_CMD_PAGEPROG;
    cmdBuf[idx] = NAND_CMD_STATUS;

    chains_write[1].dma_bar = reinterpret_cast<uint32_t>(Mtd::getPageBuffer());
    chains_write[2].dma_bar = reinterpret_cast<uint32_t>(GPMI_AuxiliaryBuffer);

    st.GPMI_CopyState = 1u;
    st.GPMI_curOpa = GPMI_OPA_COPY;
    __asm volatile("" ::: "memory");

    reg::APBH_CHn_NXTCMDAR::B(NAND_DMA_Channel).CMD_ADDR = reinterpret_cast<uint32_t>(&chains_write[0]);
    reg::APBH_CHn_SEMA::B(NAND_DMA_Channel).INCREMENT_SEMA = 1;

    st.LastProgTime = reg::DIGCTL_MICROSECONDS::rd();
    st.LastOpa = GPMI_OPA_WRITE;
}

void Gpmi::NAND_Reset()
{
    FlashSendCommandBuffer[0] = 0xFFu;
    GPMI_sendCommand(FlashSendCommandBuffer, nullptr, 0, nullptr, 0, true);
    portDelayus(10);
}

void Gpmi::GPMI_GetNANDInfo(mtdInfo_t *mtdinfo)
{
    FlashSendCommandBuffer[0] = 0x90u;
    FlashSendParaBuffer[0] = 0u;
    GPMI_sendCommand(FlashSendCommandBuffer, FlashSendParaBuffer, 1, FlashRecCommandBuffer, 6, true);

    INFO("Flash ID:\n");
    for (int i = 0; i < 6; i++) {
        INFO("%02x ", reinterpret_cast<uint8_t *>(FlashRecCommandBuffer)[i]);
    }
    INFO("\n");

    uint8_t DIDesc4Rd = reinterpret_cast<uint8_t *>(FlashRecCommandBuffer)[3];

    mtdinfo->PageSize_B = (1u << (DIDesc4Rd & 0x3u)) * 1024u;
    mtdinfo->SpareSizePerPage_B = (mtdinfo->PageSize_B / 512u) * ((1u << ((DIDesc4Rd >> 2) & 1u)) * 8u);
    mtdinfo->BlockSize_KB = (1u << ((DIDesc4Rd >> 4) & 0x3u)) * 64u;
    mtdinfo->PagesPerBlock = (mtdinfo->BlockSize_KB * 1024u) / mtdinfo->PageSize_B;

    mtdinfo->MetaSize_B = 19u;
    mtdinfo->Blocks = 1024u;

    st.pages_per_block = (mtdinfo->PagesPerBlock > 0u) ? mtdinfo->PagesPerBlock : 64u;
    if ((static_cast<uint64_t>(mtdinfo->Blocks) * static_cast<uint64_t>(st.pages_per_block)) > 65536ULL) {
        GPMI_UpdateAddressCycles(3u);
    } else {
        GPMI_UpdateAddressCycles(2u);
    }

    INFO("PageSize:%lu B\n", static_cast<unsigned long>(mtdinfo->PageSize_B));
    INFO("SpareSizePerPage:%lu B\n", static_cast<unsigned long>(mtdinfo->SpareSizePerPage_B));
    INFO("BlockSize:%lu KB\n", static_cast<unsigned long>(mtdinfo->BlockSize_KB));
    INFO("PagesPerBlock:%lu\n", static_cast<unsigned long>(mtdinfo->PagesPerBlock));
    INFO("Blocks:%lu (rowBytes:%u)\n",
         static_cast<unsigned long>(mtdinfo->Blocks),
         static_cast<unsigned int>(st.row_bytes));
}

void Gpmi::reset()
{
    uint32_t timeout;

    portEnableIRQ(HW_IRQ_GPMI, false);
    portEnableIRQ(HW_IRQ_GPMI_DMA, false);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, false);

    // Reset APBH DMA channel for GPMI
    GPMI_ResetDMAChannel();
    reg::APBH_CTRL1::clr(reg::APBH_CTRL1_::CH4_CMDCMPLT_IRQ::mask |
                         reg::APBH_CTRL1_::CH4_AHB_ERROR_IRQ::mask);

    // Soft-reset GPMI controller (separate SFTRST and CLKGATE clears per STMP3770 RM §4.2)
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::SFTRST::mask);
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::CLKGATE::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::SFTRST::mask);
    timeout = 100000u;
    while ((reg::GPMI_CTRL0::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::SFTRST::mask);
    reg::GPMI_CTRL0::clr(reg::GPMI_CTRL0_::CLKGATE::mask);

    // Soft-reset ECC8 controller
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::SFTRST::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::CLKGATE::mask);
    reg::ECC8_CTRL::set(reg::ECC8_CTRL_::SFTRST::mask);
    timeout = 100000u;
    while ((reg::ECC8_CTRL::B().CLKGATE == 0u) && (--timeout > 0u)) {
        ;
    }
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::SFTRST::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::CLKGATE::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::AHBM_SFTRST::mask);
    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::COMPLETE_IRQ::mask |
                        reg::ECC8_CTRL_::BM_ERROR_IRQ::mask);

    // Restore GPMI configuration
    GPMI_EnableDMAChannel(true);
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::DEV_RESET::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::DEV_RESET::val(reg::GPMI_CTRL1_sym::DEV_RESET__DISABLED));
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::ATA_IRQRDY_POLARITY::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::ATA_IRQRDY_POLARITY::val(reg::GPMI_CTRL1_sym::ATA_IRQRDY_POLARITY__ACTIVEHIGH));
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::GPMI_MODE::mask);
    reg::GPMI_CTRL1::set(reg::GPMI_CTRL1_::GPMI_MODE::val(reg::GPMI_CTRL1_sym::GPMI_MODE__NAND));
    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::DEV_IRQ::mask |
                         reg::GPMI_CTRL1_::TIMEOUT_IRQ::mask);
    GPMI_SetAccessTiming(defaultTiming);

    // Reset driver completion state
    st.GPMI_curOpa = GPMI_OPA_NONE;
    st.GPMI_CopyState = 0u;
    st.ECC_FIN = true;
    st.ECCResult = 0u;
    st.read_ecc_done = false;
    st.read_dma_done = false;
    st.read_ecc_res = 0x0E0E0E0Eu;
    st.copy_read_done = false;
    st.copy_read_err = false;
    st.CopyECCResult = 0x0E0E0E0Eu;
    st.LastOpa = GPMI_OPA_NONE;

    // Re-enable interrupts
    reg::APBH_CTRL1::set(reg::APBH_CTRL1_::CH4_CMDCMPLT_IRQ_EN::mask);
    reg::ECC8_CTRL::set(reg::ECC8_CTRL_::COMPLETE_IRQ_EN::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::DEV_IRQ_EN::mask);
    reg::GPMI_CTRL0::set(reg::GPMI_CTRL0_::TIMEOUT_IRQ_EN::mask);

    portEnableIRQ(HW_IRQ_GPMI, true);
    portEnableIRQ(HW_IRQ_GPMI_DMA, true);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, true);

    // Reset NAND flash to return to idle state
    NAND_Reset();
    portDelayus(500);
}

void Gpmi::dumpRegs()
{
    INFO("GPMI DBG APBH c0=%08lx c1=%08lx cur=%08lx sem=%08lx d1=%08lx d2=%08lx\n",
         static_cast<unsigned long>(reg::APBH_CTRL0::rd()),
         static_cast<unsigned long>(reg::APBH_CTRL1::rd()),
         static_cast<unsigned long>(reg::APBH_CHn_CURCMDAR::rd(NAND_DMA_Channel)),
         static_cast<unsigned long>(reg::APBH_CHn_SEMA::rd(NAND_DMA_Channel)),
         static_cast<unsigned long>(reg::APBH_CHn_DEBUG1::rd(NAND_DMA_Channel)),
         static_cast<unsigned long>(reg::APBH_CHn_DEBUG2::rd(NAND_DMA_Channel)));
    INFO("GPMI DBG GPMI c0=%08lx c1=%08lx st=%08lx ECC c=%08lx s0=%08lx s1=%08lx CLK gpmi=%08lx frac=%08lx seq=%08lx\n",
         static_cast<unsigned long>(reg::GPMI_CTRL0::rd()),
         static_cast<unsigned long>(reg::GPMI_CTRL1::rd()),
         static_cast<unsigned long>(reg::GPMI_STAT::rd()),
         static_cast<unsigned long>(reg::ECC8_CTRL::rd()),
         static_cast<unsigned long>(reg::ECC8_STATUS0::rd()),
         static_cast<unsigned long>(reg::ECC8_STATUS1::rd()),
         static_cast<unsigned long>(reg::CLKCTRL_GPMI::rd()),
         static_cast<unsigned long>(reg::CLKCTRL_FRAC::rd()),
         static_cast<unsigned long>(reg::CLKCTRL_CLKSEQ::rd()));
}

extern "C" void portMTD_ISR()
{
    if (reg::GPMI_CTRL1::B().TIMEOUT_IRQ) {
        Gpmi::st.timeout_irq_cnt = Gpmi::st.timeout_irq_cnt + 1u;
    }
    if (reg::GPMI_CTRL1::B().DEV_IRQ) {
        Gpmi::st.dev_irq_cnt = Gpmi::st.dev_irq_cnt + 1u;
    }

    reg::GPMI_CTRL1::clr(reg::GPMI_CTRL1_::DEV_IRQ::mask |
                         reg::GPMI_CTRL1_::TIMEOUT_IRQ::mask);
}

extern "C" bool portMTD_DMA_ISR()
{
    uint32_t error = reg::APBH_CTRL1::B().CH4_AHB_ERROR_IRQ;
    uint32_t curcmd = reg::APBH_CHn_CURCMDAR::B(NAND_DMA_Channel).CMD_ADDR;
    bool needSwitch = false;

    reg::APBH_CTRL1::clr(reg::APBH_CTRL1_::CH4_CMDCMPLT_IRQ::mask |
                         reg::APBH_CTRL1_::CH4_AHB_ERROR_IRQ::mask);

    if (error != 0u) {
        Gpmi::st.dma_err_cnt = Gpmi::st.dma_err_cnt + 1u;
    }

    switch (Gpmi::st.GPMI_curOpa) {
    case GPMI_OPA_READ:
        if (error != 0u || (curcmd == reinterpret_cast<uint32_t>(&Gpmi::chains_read[8]))) {
            Gpmi::st.read_ecc_res = 0x0E0E0E0Eu;
            Gpmi::st.read_dma_done = true;
            Gpmi::st.ECC_FIN = true;
            Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
            needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
        } else {
            Gpmi::st.read_dma_done = true;
            if (Gpmi::st.read_ecc_done) {
                Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
                needSwitch = Mtd::upOpaFin(Gpmi::st.read_ecc_res);
            }
        }
        break;

    case GPMI_OPA_WRITE:
        Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
        if (error != 0u || (curcmd == reinterpret_cast<uint32_t>(&Gpmi::chains_write[10]))) {
            needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
        } else {
            needSwitch = Mtd::upOpaFin(0u);
        }
        break;

    case GPMI_OPA_ERASE:
        Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
        if (error != 0u || (curcmd == reinterpret_cast<uint32_t>(&Gpmi::chains_erase[8]))) {
            needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
        } else {
            needSwitch = Mtd::upOpaFin(0u);
        }
        break;

    case GPMI_OPA_COPY:
        if (Gpmi::st.GPMI_CopyState == 0u) {
            if (error != 0u || (curcmd == reinterpret_cast<uint32_t>(&Gpmi::chains_read[8]))) {
                Gpmi::st.CopyECCResult = 0x0E0E0E0Eu;
                Gpmi::st.copy_read_err = true;
                Gpmi::st.copy_read_done = true;
                Gpmi::st.read_dma_done = true;
                Gpmi::st.ECC_FIN = true;
                Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
                needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
            } else {
                Gpmi::st.read_dma_done = true;
                if (Gpmi::st.read_ecc_done) {
                    if (Gpmi::st.CopyECCResult == 0x0E0E0E0Eu) {
                        Gpmi::st.copy_read_err = true;
                        Gpmi::st.copy_read_done = true;
                        Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
                        needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
                    } else {
                        Gpmi::st.copy_read_done = true;
                    }
                }
            }
        } else if (Gpmi::st.GPMI_CopyState == 1u) {
            Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
            if (error != 0u || (curcmd == reinterpret_cast<uint32_t>(&Gpmi::chains_write[10]))) {
                needSwitch = Mtd::upOpaFin(0x0E0E0E0Eu);
            } else {
                needSwitch = Mtd::upOpaFin(Gpmi::st.CopyECCResult);
            }
        }
        break;

    default:
        break;
    }

    return needSwitch;
}

extern "C" bool portMTD_ECC_ISR()
{
    uint32_t bm_err = reg::ECC8_CTRL::B().BM_ERROR_IRQ;
    uint32_t status0 = reg::ECC8_STATUS0::rd();
    uint32_t status1 = reg::ECC8_STATUS1::rd();

    uint32_t p0 = (status1 >> 0) & 0xFu;
    uint32_t p1 = (status1 >> 4) & 0xFu;
    uint32_t p2 = (status1 >> 8) & 0xFu;
    uint32_t p3 = (status1 >> 12) & 0xFu;
    uint32_t aux = reg::ECC8_STATUS0_::STATUS_AUX::get(status0);
    uint32_t res;

    reg::ECC8_CTRL::clr(reg::ECC8_CTRL_::COMPLETE_IRQ::mask |
                        reg::ECC8_CTRL_::BM_ERROR_IRQ::mask);

    if (bm_err != 0u) {
        res = 0x0E0E0E0Eu;
    } else if (p0 == reg::ECC8_STATUS0_sym::STATUS_AUX__ALL_ONES &&
               p1 == reg::ECC8_STATUS0_sym::STATUS_AUX__ALL_ONES &&
               p2 == reg::ECC8_STATUS0_sym::STATUS_AUX__ALL_ONES &&
               p3 == reg::ECC8_STATUS0_sym::STATUS_AUX__ALL_ONES &&
               aux == reg::ECC8_STATUS0_sym::STATUS_AUX__ALL_ONES) {
        res = 0x0F0F0F0Fu;
    } else if (p0 == reg::ECC8_STATUS0_sym::STATUS_AUX__UNCORRECTABLE ||
               p1 == reg::ECC8_STATUS0_sym::STATUS_AUX__UNCORRECTABLE ||
               p2 == reg::ECC8_STATUS0_sym::STATUS_AUX__UNCORRECTABLE ||
               p3 == reg::ECC8_STATUS0_sym::STATUS_AUX__UNCORRECTABLE ||
               aux == reg::ECC8_STATUS0_sym::STATUS_AUX__UNCORRECTABLE ||
               ((status0 & reg::ECC8_STATUS0_::UNCORRECTABLE::mask) != 0u)) {
        res = 0x0E0E0E0Eu;
    } else {
        res = p0 | (p1 << 8) | (p2 << 16) | (p3 << 24);
        if (res == 0x0F0F0F0Fu) {
            // Payloads were all-ones while aux was programmed (not an erased page).
            res = (aux <= 4u) ? aux : 0u;
        } else if (res == 0u && aux >= 1u && aux <= 4u) {
            res = aux;
        }
    }

    Gpmi::st.ECCResult = res;
    Gpmi::st.ECC_FIN = true;

    if (Gpmi::st.GPMI_curOpa == GPMI_OPA_READ) {
        Gpmi::st.read_ecc_res = res;
        Gpmi::st.read_ecc_done = true;
        if (Gpmi::st.read_dma_done) {
            Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
            return Mtd::upOpaFin(Gpmi::st.read_ecc_res);
        }
        return false;
    }

    if ((Gpmi::st.GPMI_curOpa == GPMI_OPA_COPY) && (Gpmi::st.GPMI_CopyState == 0u)) {
        Gpmi::st.CopyECCResult = res;
        Gpmi::st.read_ecc_done = true;
        if (Gpmi::st.read_dma_done) {
            if (Gpmi::st.CopyECCResult == 0x0E0E0E0Eu) {
                Gpmi::st.copy_read_err = true;
                Gpmi::st.copy_read_done = true;
                Gpmi::st.GPMI_curOpa = GPMI_OPA_NONE;
                return Mtd::upOpaFin(0x0E0E0E0Eu);
            }
            Gpmi::st.copy_read_done = true;
        }
        return false;
    }

    return false;
}

void Gpmi::interfaceInit()
{
    GPMIConfigure();
    st.ECC_FIN = true;
}

void Gpmi::deviceInit(mtdInfo_t *mtdinfo)
{
    NAND_Reset();
    GPMI_GetNANDInfo(mtdinfo);
}

void Gpmi::readPage(uint32_t page, uint8_t *buf)
{
    GPMI_ReadPage(0, page, reinterpret_cast<uint32_t *>(buf), nullptr, false);
}

void Gpmi::writePage(uint32_t page, uint8_t *buf)
{
    GPMI_WritePage(0, page, reinterpret_cast<uint32_t *>(buf), nullptr, false);
}

void Gpmi::writePageMeta(uint32_t page, uint8_t *buf, uint8_t *metaBuf)
{
    GPMI_WritePage(0, page, reinterpret_cast<uint32_t *>(buf), reinterpret_cast<uint32_t *>(metaBuf), false);
}

uint8_t *Gpmi::getMetaData()
{
    return reinterpret_cast<uint8_t *>(GPMI_AuxiliaryBuffer);
}

void Gpmi::eraseBlock(uint32_t block)
{
    GPMI_EraseBlock(block, false);
}

void Gpmi::copyPage(uint32_t src, uint32_t dst)
{
    GPMI_CopyPage(src, dst);
}

void Gpmi::waitDmaIdle(bool isRead)
{
    (void)isRead;
    (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
    (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
}
