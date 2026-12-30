/**
 * @file Ports/hp39gii/bootloader/Src/hid_storage.cpp
 * @brief Maintenance-gated FHID v2 NAND and image providers for HP 39GII.
 */

#include "hid_storage.hpp"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "tusb.h"
#include "hid_bridge.hpp"
#include "mtd_up.hpp"
#include "stmp37xxNandConf.h"
#include "stmp_board.hpp"
#include "vmMgr.h"

namespace {

using flint::protocol::wire::Access;
using flint::protocol::wire::Close;
using flint::protocol::wire::OpenRequest;
using flint::protocol::wire::Resource;
using flint::protocol::wire::Status;

enum class ActiveKind : uint8_t { None = 0, NandRead, NandWrite, SystemImage, LoaderImage };

struct StorageState {
    ActiveKind kind;
    uint32_t base;
    uint32_t size;
};

StorageState s_state{};
alignas(32) uint8_t s_write_page[2048] DMA_BSS_ATTR;
alignas(32) uint8_t s_read_page[2048] DMA_BSS_ATTR;
alignas(32) uint8_t s_stmp_meta[64] DMA_BSS_ATTR;

uint32_t page_size() {
    return Mtd::getDeviceInfo()->PageSize_B;
}

uint32_t pages_per_block() {
    return Mtd::getDeviceInfo()->PagesPerBlock;
}

uint32_t block_size() {
    return page_size() * pages_per_block();
}

uint32_t total_bytes() {
    return static_cast<uint32_t>(Mtd::getDeviceInfo()->Blocks) * block_size();
}

bool ready() {
    return hid_bridge_maintenance() && Mtd::isDeviceInited() &&
           page_size() == 2048U && pages_per_block() == 64U &&
           Mtd::getDeviceInfo()->Blocks >= FLASH_DATA_BLOCK;
}

bool range_within(uint32_t base, uint32_t size, uint32_t limit) {
    return base <= limit && size <= limit - base;
}

void clear_state() {
    s_state.kind = ActiveKind::None;
    s_state.base = 0U;
    s_state.size = 0U;
}

Status validate_read_open(const OpenRequest &req, uint32_t &actual_size) {
    if (req.resource != Resource::Nand || req.access != Access::Read) return Status::Unsupported;
    if (!ready()) return Status::Unsupported;
    if (req.flags != 0U || req.crc != 0U || req.key_size != 0U) return Status::BadArg;
    const uint32_t ps = page_size();
    if (req.size == 0U || (req.base % ps) != 0U || (req.size % ps) != 0U ||
        !range_within(req.base, req.size, total_bytes())) {
        return Status::BadArg;
    }
    actual_size = req.size;
    s_state.kind = ActiveKind::NandRead;
    s_state.base = req.base;
    s_state.size = req.size;
    return Status::Ok;
}

Status validate_write_open(const OpenRequest &req, uint32_t &actual_size) {
    if (!ready()) return Status::Unsupported;
    if (req.access != Access::Write || req.flags != 0U || req.key_size != 0U) return Status::BadArg;
    const uint32_t bs = block_size();

    if (req.resource == Resource::Nand) {
        // Restrict raw writes to the custom system region (blocks 31..159).
        constexpr uint32_t kFirstBlock = FLASH_SYSTEM_BLOCK;
        constexpr uint32_t kEndBlock = FLASH_DATA_BLOCK;
        const uint32_t first_byte = kFirstBlock * bs;
        const uint32_t end_byte = kEndBlock * bs;
        if (req.size == 0U || (req.base % bs) != 0U || (req.size % bs) != 0U ||
            req.base < first_byte || !range_within(req.base, req.size, end_byte)) {
            return Status::BadArg;
        }
        s_state.kind = ActiveKind::NandWrite;
    } else if (req.resource == Resource::SystemImage) {
        const uint32_t first_byte = FLASH_SYSTEM_BLOCK * bs;
        const uint32_t end_byte = FLASH_DATA_BLOCK * bs;
        if (req.base != 0U || req.size < 32U || req.size > VM_ROM_SIZE ||
            !range_within(first_byte, req.size, end_byte)) {
            return Status::BadArg;
        }
        s_state.kind = ActiveKind::SystemImage;
    } else if (req.resource == Resource::LoaderImage) {
        if (req.base != 0U || req.size < 32U || req.size > bs) return Status::BadArg;
        s_state.kind = ActiveKind::LoaderImage;
    } else {
        return Status::Unsupported;
    }

    uint32_t physical_base = 0U;
    if (s_state.kind == ActiveKind::NandWrite) physical_base = req.base;
    else if (s_state.kind == ActiveKind::SystemImage) physical_base = FLASH_SYSTEM_BLOCK * bs;
    else if (s_state.kind == ActiveKind::LoaderImage) physical_base = FLASH_LOADER_BLOCK * bs;
    if (!range_within(physical_base, req.size, total_bytes())) return Status::BadArg;

    s_state.base = req.base;
    s_state.size = req.size;
    actual_size = req.size;
    return Status::Ok;
}

bool validate_first_page(const uint8_t *page) {
    if (s_state.kind == ActiveKind::SystemImage) {
        return flint::protocol::wire::load32(page) == 0xEF5AE0EFUL && flint::protocol::wire::load32(page + 4U) == 0xFECDAFDEUL;
    }
    if (s_state.kind == ActiveKind::LoaderImage) {
        const uint32_t blocks16 = flint::protocol::wire::load32(page + 28U);
        return memcmp(page + 20U, "STMP", 4U) == 0 && blocks16 != 0U &&
               blocks16 <= (0xFFFFFFFFUL / 16U) && blocks16 * 16U == s_state.size;
    }
    return true;
}

Status program_page(uint32_t page, const uint8_t *data, uint16_t count, bool stmp_meta) {
    if ((page % pages_per_block()) == 0U) {
        if (Mtd::erasePhyBlock(page / pages_per_block()) != 0) return Status::IoErr;
    }

    memset(s_write_page, 0xFF, page_size());
    memcpy(s_write_page, data, count);
    bool all_ff = true;
    for (uint32_t i = 0U; i < page_size(); ++i) {
        if (s_write_page[i] != 0xFFU) {
            all_ff = false;
            break;
        }
    }
    if (!all_ff || stmp_meta) {
        int wr = 0;
        if (stmp_meta) {
            memset(s_stmp_meta, 0xFF, sizeof(s_stmp_meta));
            s_stmp_meta[1] = 0U;
            s_stmp_meta[2] = 'S';
            s_stmp_meta[3] = 'T';
            s_stmp_meta[4] = 'M';
            s_stmp_meta[5] = 'P';
            wr = Mtd::writePhyPageWithMeta(page, 6U, s_write_page, s_stmp_meta);
        } else {
            wr = Mtd::writePhyPage(page, s_write_page);
        }
        if (wr != 0) return Status::IoErr;
    }

    const int rd = Mtd::readPhyPage(page, 0U, page_size(), s_read_page);
    if (rd < 0) return Status::IoErr;
    if (rd == 1) {
        // MTD reports an erased/empty page separately; its data buffer is not
        // meaningful in that case, so only an all-FF expected page can match.
        return all_ff ? Status::Ok : Status::IoErr;
    }
    if (rd != 0 || memcmp(s_read_page, s_write_page, page_size()) != 0) return Status::IoErr;
    return Status::Ok;
}

}  // namespace

uint32_t hid_storage_caps() {
    using namespace flint::protocol;
    uint32_t caps = kCapInfo | kCapReboot | kCapPowerOff | kCapRebootBootloader;
    if (tud_speed_get() == TUSB_SPEED_HIGH) caps |= kCapUsbHighSpeed;
    if (ready()) {
        caps |= kCapNandRead | kCapNandWritable | kCapOtaFlash |
                flint::protocol::wire::kCapNandRestore | flint::protocol::wire::kCapLoaderImage;
    }
    return caps;
}

void hid_storage_reset() {
    clear_state();
}

bool hid_storage_disk_info(uint8_t body[13]) {
    if (!ready() || body == nullptr) return false;
    auto *info = Mtd::getDeviceInfo();
    flint::protocol::wire::store32(body, info->Blocks);
    flint::protocol::wire::store32(body + 4U, info->PagesPerBlock);
    flint::protocol::wire::store32(body + 8U, info->PageSize_B);
    body[12] = 0U;
    return true;
}

Status hid_storage_open(const OpenRequest &req, uint32_t &actual_size) {
    if (s_state.kind != ActiveKind::None) return Status::Busy;
    if (req.access == Access::Read) return validate_read_open(req, actual_size);
    return validate_write_open(req, actual_size);
}

Status hid_storage_read(uint32_t offset, uint8_t *out, uint16_t count, uint32_t &flags) {
    flags = 0U;
    if (!ready() || out == nullptr || s_state.kind != ActiveKind::NandRead) return Status::BadArg;
    const uint32_t ps = page_size();
    if (count != ps || (offset % ps) != 0U) return Status::BadArg;
    memset(s_read_page, 0xFF, ps);
    const int rr = Mtd::readPhyPage((s_state.base + offset) / ps, 0U, ps, s_read_page);
    if (rr < 0) {
        flags |= 1U;
    } else if (rr == 1) {
        memset(s_read_page, 0xFF, ps);
    }
    memcpy(out, s_read_page, count);
    return Status::Ok;
}

Status hid_storage_write(uint32_t offset, const uint8_t *data, uint16_t count) {
    if (!ready() || data == nullptr || s_state.kind == ActiveKind::None) return Status::BadArg;
    const uint32_t ps = page_size();
    if (offset >= s_state.size || (offset % ps) != 0U) return Status::BadArg;
    const uint32_t remaining = s_state.size - offset;
    const uint32_t expected = remaining < ps ? remaining : ps;
    if (count != expected) return Status::BadArg;

    if (offset == 0U && !validate_first_page(data)) return Status::InvalidImage;

    uint32_t page = 0U;
    bool stmp_meta = false;
    if (s_state.kind == ActiveKind::NandWrite) {
        page = (s_state.base + offset) / ps;
    } else if (s_state.kind == ActiveKind::SystemImage) {
        page = FLASH_SYSTEM_BLOCK * pages_per_block() + offset / ps;
    } else if (s_state.kind == ActiveKind::LoaderImage) {
        page = FLASH_LOADER_BLOCK * pages_per_block() + offset / ps;
        stmp_meta = true;
    } else {
        return Status::BadArg;
    }

    return program_page(page, data, count, stmp_meta);
}

Status hid_storage_close(Close action) {
    if (s_state.kind == ActiveKind::None) return Status::NotFound;
    if (action == Close::Abort) {
        clear_state();
        return Status::Ok;
    }
    if (action == Close::FinishAndBoot && s_state.kind != ActiveKind::SystemImage) {
        return Status::Unsupported;
    }
    if (s_state.kind == ActiveKind::LoaderImage) {
        const uint32_t pages = (s_state.size + page_size() - 1U) / page_size();
        if (!mkSTMPNandStructure(FLASH_LOADER_BLOCK, pages)) {
            clear_state();
            return Status::IoErr;
        }
    }
    clear_state();
    return Status::Ok;
}

void hid_storage_boot() {
    portBoardReset();
    for (;;) {}
}
