/**
 * @file Ports/hp39gii/bootloader/Src/msc_disk.cpp
 * @brief USB mass storage disk implementation
 */

/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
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
 */

#include "tusb.h"

#include "FTL_up.hpp"
#include "mtd_up.hpp"

#include <string.h>

#if CFG_TUD_MSC

//#define RAW_FLASH_ACCESS

static uint8_t msc_sector_buffer[2048] __attribute__((aligned(4)));
static uint8_t msc_edb_sector[512] __attribute__((aligned(4)));
static constexpr uint32_t MSC_EDB_BLOCK_SIZE = 512u;
static constexpr uint32_t MSC_EDB_IMAGE_START = 104u;
static constexpr uint32_t MSC_EDB_IMAGE_BLOCKS = 64u;

static uint32_t msc_data_sector_count(void) {
#ifndef RAW_FLASH_ACCESS
    const int total_pages = Ftl::getSectorCount();
    return total_pages > FLASH_FTL_DATA_SECTOR
               ? static_cast<uint32_t>(total_pages - FLASH_FTL_DATA_SECTOR)
               : 0u;
#else
    return 65536u;
#endif
}

static bool msc_sector_request_valid(uint32_t lba, uint32_t offset, uint32_t size) {
    return (lba < msc_data_sector_count()) && (offset <= sizeof(msc_sector_buffer)) &&
           (size <= sizeof(msc_sector_buffer) - offset);
}

// Some MCU doesn't have enough 8KB SRAM to store the whole disk
// We will use Flash as read-only disk with board that has
// CFG_EXAMPLE_MSC_READONLY defined

uint8_t msc_rec_disk_pbr[] =
    {
        0xEB, 0x3C, 0x90, 0x4D, 0x53, 0x44, 0x4F, 0x53, 0x35, 0x2E, 0x30, 0x00, 0x02, 0x40, 0x04, 0x00,
        0x02, 0x00, 0x02, /*sectors*/ 0x00, 0x01, /**/ 0xF8, 0x02, 0x00, 0x3F, 0x00, 0xFF, 0x00, 0x3F, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x29, 0x60, 0x4C, 0xE9, 0x1C, 0x45, 0x4F, 0x53, 0x5F, 0x52,
        0x45, 0x43, 0x44, 0x53, 0x4B, 0x20, 0x46, 0x41, 0x54, 0x31, 0x32, 0x20, 0x20, 0x20, 0x00, 0x00,
        /*... 0x55, 0xAA*/
};

/*
sector    item
0         Boot
1-3       Resv
4-5       FAT1
6-7       FAT2
8-39      ROOT  //cluster 1
40-103    cluster 2 //CMD
104-167   cluster 3 //DAT
168-231   cluster 4
...
*/


uint8_t msc_rec_disk_root[] =
    {
        // first entry is volume label (keep EOSRECDISK for Windows edb.exe compatibility)
        'E',
        'O',
        'S',
        'R',
        'E',
        'C',
        'D',
        'I',
        'S',
        'K',
        ' ',
        0x08,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x4F,
        0x6D,
        0x65,
        0x43,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,

        'C',
        'M',
        'D',
        '_',
        'P',
        'O',
        'R',
        'T',
        ' ',
        ' ',
        ' ',
        ' ',
        0x08,
        0xAE,
        0x15,
        0xAB,
        0xAE,
        0x54,
        0xAE,
        0x54,
        0x00,
        0x00,
        0xA3,
        0xAC,
        0xAE,
        0x54,
        /*cluster*/ 0x02,
        0x00,
        /*File size*/ 0x00,
        0x80,
        0x00,
        0x00,

        'D',
        'A',
        'T',
        '_',
        'P',
        'O',
        'R',
        'T',
        ' ',
        ' ',
        ' ',
        ' ',
        0x08,
        0xAE,
        0x15,
        0xAB,
        0xAE,
        0x54,
        0xAE,
        0x54,
        0x00,
        0x00,
        0xA3,
        0xAC,
        0xAE,
        0x54,
        /*cluster*/ 0x03,
        0x00,
        /*File size*/ 0x00,
        0x80,
        0x00,
        0x00,
};

uint8_t msc_rec_disk_fat[] =
    {
        0xF8, 0xFF, 0xFF, /*Resv*/ 0xFF, 0xFF, 0xFF, 0x0F};

uint8_t MscCmdBuf[32];

// Invoked when received SCSI_CMD_INQUIRY
// Application fill vendor id, product id and revision with string up to 8, 16, 4 characters respectively
void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void)lun;

    const char vid[] = "FlintOS USB";
    const char pid[] = "Mass Storage";
    const char rev[] = "1.0";
    size_t len = 0;

    len = strlen(vid);
    memcpy(vendor_id, vid, len < 8 ? len : 8);
    len = strlen(pid);
    memcpy(product_id, pid, len < 16 ? len : 16);
    len = strlen(rev);
    memcpy(product_rev, rev, len < 4 ? len : 4);
}

// Invoked when received Test Unit Ready command.
// return true allowing host to read/write this LUN e.g SD card inserted

extern uint32_t CurMount;
extern uint32_t g_MSC_Configuration;
static volatile bool s_msc_media_changed = false;

extern "C" void MscNotifyMediaChanged(void) {
    s_msc_media_changed = true;
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    (void)lun;
    if (s_msc_media_changed) {
        s_msc_media_changed = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);
        return false;
    }
    return (g_MSC_Configuration != MSC_CONF_SYS_DATA) || Ftl::isInited();
}

// Invoked when received SCSI_CMD_READ_CAPACITY_10 and SCSI_CMD_READ_FORMAT_CAPACITY to determine the disk size
// Application update block count and block size

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size) {
    (void)lun;
    s_msc_media_changed = false;
    /**
        mtdInfo_t *info = Mtd::getDeviceInfo();
        *block_count = info->Blocks * info->PagesPerBlock;
        *block_size  = info->PageSize_B;
        return;
    */

    switch (g_MSC_Configuration) {
    case MSC_CONF_OSLOADER_EDB:
        *block_count = 256;
        *block_size = 512;
        break;
    case MSC_CONF_SYS_DATA:
    #ifndef RAW_FLASH_ACCESS
        *block_count = msc_data_sector_count();
        *block_size = Ftl::getSectorSize();
        
       #else
        *block_count = 65536;
        *block_size = 2048;
    #endif
        break;
    default:
        *block_count = 0;
        *block_size = 0;
        break;
    }

    // printf("MSC block_count %d,block_size %d\n",*block_count, *block_size);

    /*
      if(CurMount > 0){
        *block_count = MSCpartSectors;
        *block_size  = Ftl::getSectorSize();
      }else{
        *block_count = 0;
        *block_size  = 0;
      }
    */
}

// Invoked when received Start Stop Unit command
// - Start = 0 : stopped power mode, if load_eject = 1 : unload disk storage
// - Start = 1 : active mode, if load_eject = 1 : load disk storage
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void)lun;
    (void)power_condition;
    (void)load_eject;

    if ((g_MSC_Configuration == MSC_CONF_SYS_DATA) && !start && (Ftl::sync() != 0)) {
        tud_msc_set_sense(lun, SCSI_SENSE_HARDWARE_ERROR, 0x44, 0x00);
        return false;
    }

    return true;
}

extern char *binBuf;

static void msc_fill_edb_sector(uint32_t lba, uint8_t *sector) {
    memset(sector, 0, MSC_EDB_BLOCK_SIZE);

    switch (lba) {
    case 0:
        memcpy(sector, msc_rec_disk_pbr,
               sizeof(msc_rec_disk_pbr) < MSC_EDB_BLOCK_SIZE
                   ? sizeof(msc_rec_disk_pbr) : MSC_EDB_BLOCK_SIZE);
        sector[510] = 0x55;
        sector[511] = 0xAA;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
        memcpy(sector, msc_rec_disk_fat,
               sizeof(msc_rec_disk_fat) < MSC_EDB_BLOCK_SIZE
                   ? sizeof(msc_rec_disk_fat) : MSC_EDB_BLOCK_SIZE);
        break;
    case 8:
        memcpy(sector, msc_rec_disk_root,
               sizeof(msc_rec_disk_root) < MSC_EDB_BLOCK_SIZE
                   ? sizeof(msc_rec_disk_root) : MSC_EDB_BLOCK_SIZE);
        break;
    case 40:
        memcpy(sector, MscCmdBuf, sizeof(MscCmdBuf));
        break;
    default:
        if ((lba >= MSC_EDB_IMAGE_START) &&
            (lba < MSC_EDB_IMAGE_START + MSC_EDB_IMAGE_BLOCKS) &&
            (binBuf != NULL)) {
            memcpy(sector, &binBuf[MSC_EDB_BLOCK_SIZE * (lba - MSC_EDB_IMAGE_START)],
                   MSC_EDB_BLOCK_SIZE);
        }
        break;
    }
}

// Callback invoked when received READ10 command.
// Copy disk's data to buffer (up to bufsize) and return number of copied bytes.
int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
    if (bufsize == 0u) {
        return 0;
    }
    if (s_msc_media_changed) {
        s_msc_media_changed = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);
        return -1;
    }

    //
    //printf("RD:lba%d, off:%d, len:%d\n",lba, offset, bufsize);
    switch (g_MSC_Configuration) {
    case MSC_CONF_OSLOADER_EDB:
        if ((lba >= 256u) ||
            (offset >= MSC_EDB_BLOCK_SIZE) ||
            (bufsize > 2048u)) {
            tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
            return -1;
        }
        {
            uint32_t remaining = bufsize;
            uint32_t current_lba = lba;
            uint32_t current_offset = offset;
            uint32_t copied = 0;
            while (remaining != 0u) {
                if (current_lba >= 256u) {
                    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
                    return -1;
                }
                msc_fill_edb_sector(current_lba, msc_edb_sector);
                const uint32_t chunk =
                    (remaining < MSC_EDB_BLOCK_SIZE - current_offset)
                        ? remaining : MSC_EDB_BLOCK_SIZE - current_offset;
                memcpy((uint8_t *)buffer + copied, msc_edb_sector + current_offset, chunk);
                copied += chunk;
                remaining -= chunk;
                ++current_lba;
                current_offset = 0;
            }
        }
        break;

    case MSC_CONF_SYS_DATA:
        if (!msc_sector_request_valid(lba, offset, bufsize)) {
            tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
            return -1;
        }

#ifndef RAW_FLASH_ACCESS
        if ((Ftl::getSectorSize() != sizeof(msc_sector_buffer)) ||
            (Ftl::readSector(FLASH_FTL_DATA_SECTOR + lba, 1, msc_sector_buffer) != 0)) {
            tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
            return -1;
        }
#else
        if (Mtd::readPhyPage(lba, 0, sizeof(msc_sector_buffer), msc_sector_buffer) < 0) {
            tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
            return -1;
        }
#endif
        memcpy(buffer, msc_sector_buffer + offset, bufsize);
        break;

    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
        return -1;
    }
    return bufsize;
}

extern "C" void parseCDCCommand(char *cmd);
extern "C" void MscSetCmd(const char *cmd) {
    memset(MscCmdBuf, 0, sizeof(MscCmdBuf));
    if (!cmd)
        return;
    size_t len = strlen(cmd);
    if (len >= sizeof(MscCmdBuf))
        len = sizeof(MscCmdBuf) - 1;
    memcpy(MscCmdBuf, cmd, len);
}

// Callback invoked when received WRITE10 command.
// Process data in buffer to disk's storage and return number of written bytes
uint32_t last_lba = 0xFFFFFFFF;
int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
    if (bufsize == 0u) {
        return 0;
    }
    if (s_msc_media_changed) {
        s_msc_media_changed = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);
        return -1;
    }

    switch (g_MSC_Configuration) {
    case MSC_CONF_OSLOADER_EDB:
        if ((lba >= 256u) || (offset >= MSC_EDB_BLOCK_SIZE) ||
            (bufsize > 2048u)) {
            tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x24, 0x00);
            return -1;
        }
        {
            uint32_t remaining = bufsize;
            uint32_t current_lba = lba;
            uint32_t current_offset = offset;
            uint32_t consumed = 0;
            while (remaining != 0u) {
                if (current_lba >= 256u) {
                    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
                    return -1;
                }
                const uint32_t chunk =
                    (remaining < MSC_EDB_BLOCK_SIZE - current_offset)
                        ? remaining : MSC_EDB_BLOCK_SIZE - current_offset;

                if (current_lba == 40u) {
                    memset(msc_edb_sector, 0, sizeof(msc_edb_sector));
                    memcpy(msc_edb_sector + current_offset, buffer + consumed, chunk);
                    msc_edb_sector[MSC_EDB_BLOCK_SIZE - 1] = 0;
                    const size_t command_length =
                        strnlen((const char *)msc_edb_sector, sizeof(msc_edb_sector));
                    if (command_length > 1u) {
                        msc_edb_sector[command_length - 1u] = 0;
                        parseCDCCommand((char *)msc_edb_sector);
                    }
                }

                if ((current_lba >= MSC_EDB_IMAGE_START) &&
                    (current_lba < MSC_EDB_IMAGE_START + MSC_EDB_IMAGE_BLOCKS)) {
                    if (binBuf == NULL) {
                        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
                        return -1;
                    }
                    const uint32_t image_offset =
                        MSC_EDB_BLOCK_SIZE * (current_lba - MSC_EDB_IMAGE_START) +
                        current_offset;
                    memcpy(&binBuf[image_offset], buffer + consumed, chunk);
                }

                consumed += chunk;
                remaining -= chunk;
                ++current_lba;
                current_offset = 0;
            }
        }
        break;

    case MSC_CONF_SYS_DATA:
        if (!msc_sector_request_valid(lba, offset, bufsize)) {
            tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
            return -1;
        }

#ifndef RAW_FLASH_ACCESS
        if (Ftl::getSectorSize() != sizeof(msc_sector_buffer)) {
            tud_msc_set_sense(lun, SCSI_SENSE_HARDWARE_ERROR, 0x44, 0x00);
            return -1;
        }
        if ((offset != 0u) || (bufsize != sizeof(msc_sector_buffer))) {
            if (Ftl::readSector(FLASH_FTL_DATA_SECTOR + lba, 1, msc_sector_buffer) != 0) {
                tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
                return -1;
            }
        }
        memcpy(msc_sector_buffer + offset, buffer, bufsize);
        if (Ftl::writeSector(FLASH_FTL_DATA_SECTOR + lba, 1, msc_sector_buffer) != 0) {
            tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);
            return -1;
        }
#else
        if ((offset != 0u) || (bufsize != sizeof(msc_sector_buffer))) {
            if (Mtd::readPhyPage(lba, 0, sizeof(msc_sector_buffer), msc_sector_buffer) < 0) {
                tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
                return -1;
            }
            memcpy(msc_sector_buffer + offset, buffer, bufsize);
            buffer = msc_sector_buffer;
        }
        if (Mtd::writePhyPage(lba, buffer) != 0) {
            tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);
            return -1;
        }
#endif
        break;

    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
        return -1;
    }

    return bufsize;
}

// Callback invoked when received an SCSI command not in built-in list below
// - READ_CAPACITY10, READ_FORMAT_CAPACITY, INQUIRY, MODE_SENSE6, REQUEST_SENSE
// - READ10 and WRITE10 has their own callbacks
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize) {
    // read10 & write10 has their own callback and MUST not be handled here

    void const *response = NULL;
    int32_t resplen = 0;

    // most scsi handled is input
    bool in_xfer = true;

    switch (scsi_cmd[0]) {
    case SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL:
        // Host is about to read/write etc ... better not to disconnect disk
        resplen = 0;
        break;

    case 0x35: // SYNCHRONIZE CACHE (10)
        if ((g_MSC_Configuration == MSC_CONF_SYS_DATA) && (Ftl::sync() != 0)) {
            tud_msc_set_sense(lun, SCSI_SENSE_HARDWARE_ERROR, 0x44, 0x00);
            resplen = -1;
        }
        break;

    default:
        // Set Sense = Invalid Command Operation
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);

        // negative means error -> tinyusb could stall and/or response with failed status
        resplen = -1;
        break;
    }

    // return resplen must not larger than bufsize
    if (resplen > bufsize)
        resplen = bufsize;

    if (response && (resplen > 0)) {
        if (in_xfer) {
            memcpy(buffer, response, resplen);
        } else {
            // SCSI output
        }
    }

    return resplen;
}

#endif
