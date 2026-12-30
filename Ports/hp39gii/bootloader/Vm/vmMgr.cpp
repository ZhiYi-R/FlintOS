/**
 * @file Ports/hp39gii/bootloader/Vm/vmMgr.cpp
 * @brief Virtual memory manager
 */



#include "SystemConfig.h"
//#include "ff.h"
#include "FTL_up.hpp"
#include "display_up.hpp"
#include "mtd_up.hpp"

#include "debug.h"

#include "llapi.h"
#include "llapi_code.h"
#include "mapList.h"
//#include "mem_malloc.h"
#include "mmu.h"
#include "queue.h"
#include "vmMgr.h"

#include "minilzo.h"
#include "tlsf.h"
#include "ZramCodec.hpp"

typedef struct CachePageInfo_t {
    struct CachePageInfo_t *prev;
    struct CachePageInfo_t *next;
    uint32_t mapToVirtAddr;
    uint32_t PageOnPhyAddr;
    uint32_t onPart;
    uint32_t onSector;
    uint32_t sectorOffset;
    bool dirty;
    bool lock;
} CachePageInfo_t;




static MapList_t *maplist;


static inline void mapListInit()
{
    maplist = (MapList_t *)pvPortMalloc(sizeof(MapList_t));
    memset(maplist, 0, sizeof(MapList_t));
}


static inline uint32_t mapList_AddPartitionMap(int part, uint32_t perm, uint32_t VMemStartAddr, uint32_t PartStartSector, uint32_t memSize)
{
    MapList_t *tmp = (MapList_t *)pvPortMalloc(sizeof(MapList_t));
    MapList_t *chain = maplist;
    if(tmp == NULL){
        return 1;
    }

    tmp->next = NULL;
    tmp->memSize = memSize;
    tmp->part = part;
    tmp->PartStartSector = PartStartSector;
    tmp->perm = perm;
    tmp->VMemStartAddr = VMemStartAddr;

    while(chain->next != NULL){
        chain = chain->next;
    }
    chain->next = tmp;
    return 0;
}

static inline MapList_t *mapList_findVirtAddrInWhichMap(uint32_t Addr)
{
    MapList_t *chain = maplist;
    if (chain == NULL) {
        return NULL;
    }

    if(  (Addr >= chain->VMemStartAddr) && (Addr < (chain->VMemStartAddr + chain->memSize))  ){
         return chain;
    }
    chain = chain->next;

    while(chain != NULL){
        if(  (Addr >= chain->VMemStartAddr) && (Addr < (chain->VMemStartAddr + chain->memSize))  ){
         return chain;
        }
        chain = chain->next;
    }
    
    return NULL;
}



#if SEPARATE_VMM_CACHE
#define VROM_SLOT_SIZE          (2048u)
#define NUM_VROM_SLOTS          ((NUM_CACHEPAGE_VROM * PAGE_SIZE) / VROM_SLOT_SIZE)
#define VROM_PINNED_BYTES       (24u * 1024u)
#define VROM_PINNED_SLOTS       (VROM_PINNED_BYTES / VROM_SLOT_SIZE)
#define VROM_PROBATION_SLOTS    (16u)
#define VROM_ACTIVE_MAX         (NUM_VROM_SLOTS - VROM_PINNED_SLOTS - VROM_PROBATION_SLOTS)

static constexpr uint8_t SLOT_NONE = 0xFFu;
static constexpr uint8_t VROM_STATE_FREE   = 0u;
static constexpr uint8_t VROM_STATE_PINNED = 1u;
static constexpr uint8_t VROM_STATE_ACTIVE = 2u;
static constexpr uint8_t VROM_STATE_PROB   = 3u;
static constexpr uint32_t VROM_HASH_SIZE   = 256u;
static constexpr uint32_t VRAM_HASH_SIZE   = 128u;

struct VromSlot_t {
    uint32_t mapToVirtAddr;
    uint32_t onSector;
    uint8_t prev;
    uint8_t next;
    uint8_t state;
    uint8_t _pad;
};
static_assert(NUM_VROM_SLOTS < 255u, "VROM slot index must fit in uint8_t");
static_assert(sizeof(VromSlot_t) == 12u, "Unexpected VromSlot_t padding");

struct VramSlot_t {
    uint32_t mapToVirtAddr;
    uint32_t onSector;
    uint16_t sectorOffset;
    uint8_t prev;
    uint8_t next;
    uint8_t dirty;
    uint8_t onPart;
    uint8_t _pad[2];
};
static_assert(NUM_CACHEPAGE_VRAM < 255u, "VRAM slot index must fit in uint8_t");
static_assert(sizeof(VramSlot_t) == 16u, "Unexpected VramSlot_t padding");

DMA_BSS_ATTR alignas(4096) uint8_t CachePageTotal[PAGE_SIZE * (NUM_CACHEPAGE_VROM + NUM_CACHEPAGE_VRAM)];
uint8_t *CachePageVROM = &CachePageTotal[0];
uint8_t *CachePageVRAM = &CachePageTotal[PAGE_SIZE * NUM_CACHEPAGE_VROM];
uint8_t ZRAM[ZRAM_SIZE] __attribute__((aligned(4)));

static_assert(ZRAM_SIZE <= (65535u * 4u), "ZRAM 4-byte aligned offset must fit in uint16_t");
#if MEM_COMPRESSION_ALGORITHM == MINILZO
static_assert(PAGE_SIZE == flint::vm::kZramPageSize, "ZRAM codec assumes 1 KiB PAGE_SIZE");
#endif
static uint16_t ZRAMOffset_Tab[ZRAM_COMPRESSED_SIZE / PAGE_SIZE];
static uint16_t ZRAMCompressedSize_Tab[ZRAM_COMPRESSED_SIZE / PAGE_SIZE];
static uint32_t zram_staging_buf[PAGE_SIZE / sizeof(uint32_t)] __attribute__((aligned(32)));
static VromSlot_t CachePageInfoVROM[NUM_VROM_SLOTS];
static VramSlot_t CachePageInfoVRAM[NUM_CACHEPAGE_VRAM];

static uint8_t vromHashTab[VROM_HASH_SIZE];
static uint8_t vramHashTab[VRAM_HASH_SIZE];

static uint8_t vromPinned[VROM_PINNED_SLOTS];
static uint8_t vromFreeHead;
static uint8_t vromActiveHead;
static uint8_t vromActiveTail;
static uint32_t vromActiveCount;
static uint8_t vromProbHead;
static uint8_t vromProbTail;
static uint32_t vromProbCount;

static uint8_t vramCur;
static uint8_t vramHead;
static uint8_t vramTail;

#define CACHEVROM_SLOTn_BASE(n) (uint32_t)(&CachePageVROM[(n) * VROM_SLOT_SIZE])
#define CACHEVRAM_PAGEn_BASE(n) (uint32_t)(&CachePageVRAM[(n) * PAGE_SIZE])

bool mem_swap_enable = 0;

#else
DMA_BSS_ATTR uint8_t CachePage[PAGE_SIZE * NUM_CACHEPAGE] __attribute__((aligned(PAGE_SIZE)));
static CachePageInfo_t CachePageInfo[NUM_CACHEPAGE];
static volatile CachePageInfo_t *CachePageCur;
static volatile CachePageInfo_t *CachePageHead;
static volatile CachePageInfo_t *CachePageTail;
#define CACHE_PAGEn_BASE(n) (uint32_t)(&CachePage[n * PAGE_SIZE])
#endif

#if (VMRAM_USE_FTL == 0)
uint8_t vm_ram_none_ftl[VM_RAM_SIZE_NONE_FTL] __attribute__((aligned(PAGE_SIZE)));
#endif

static bool vmMgrInit = false;

// extern SemaphoreHandle_t LL_upSysContextMutex;
extern TaskHandle_t upSystem;
extern bool upSystemInException;
uint32_t g_page_vram_fault_cnt = 0;
uint32_t g_page_vrom_fault_cnt = 0;
uint32_t g_page_vrom_soft_fault_cnt = 0;

extern volatile bool g_vm_in_pagefault;

static tlsf_t tlsf_pool = nullptr;

uint8_t *VMMGR_GetCacheAddress() {
#if SEPARATE_VMM_CACHE
    return CachePageTotal;
#else
    return CachePage;
#endif
}
/*
uint8_t calc_chksum(uint8_t *buf, uint32_t size) {
    uint8_t result = 0;
    uint32_t i = 0;
    while (size--) {
        result ^= buf[i++];
    }
    return result;
}
*/
QueueHandle_t PageFaultQueue;

extern "C" void VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address);

static void taskAccessFaultAddr(pageFaultInfo_t *info, const char *res) {
    // VM_ERR("Fault Task:%s\n", pcTaskGetTaskName(info->FaultTask));
    VM_ERR("Access Invalid Address:%08lx\n", info->FaultMemAddr);
    VM_ERR("%s\n", res);

    uint32_t *regs = (uint32_t *)info->FaultTask;
    regs = (uint32_t *)regs[1];

    regs -= 16;
    for (int i = 0; i < 16; i++) {
        VM_ERR("SAVED REGS[%d]:%08lx\n", i, regs[i]);
    }
    switch (info->FSR) {
    case FSR_UNKNOWN:
        VM_Unconscious(info->FaultTask, "[UNK]", info->FaultMemAddr);
        break;
    case FSR_DATA_UNALIGN:
        VM_Unconscious(info->FaultTask, "[ACCESS UNALIGN]", info->FaultMemAddr);
        break;
    case FSR_INST_FETCH:
        VM_Unconscious(info->FaultTask, "[INS FETCH]", info->FaultMemAddr);
        break;
    case FSR_DATA_WR_RDONLY:
        VM_Unconscious(info->FaultTask, "[WR RO]", info->FaultMemAddr);
        break;
    case FSR_DATA_ACCESS_UNMAP_DAB:
    case FSR_DATA_ACCESS_UNMAP_PAB:
        VM_Unconscious(info->FaultTask, "[MEMORY UNMAP]", info->FaultMemAddr);
        break;
    case FSR_ZRAM_OOM:
        VM_Unconscious(info->FaultTask, "[ZRAM OOM]", info->FaultMemAddr);
        break;
    case FSR_SWAP_NOTENABLE:
        VM_Unconscious(info->FaultTask, "[SWAP NOT ENABLE]", info->FaultMemAddr);
        break;    
    case FSR_FTL_IO:
        VM_Unconscious(info->FaultTask, "[FLASH I/O ERROR]", info->FaultMemAddr);
        break;
    case FSR_ZRAM_CORRUPT:
        VM_Unconscious(info->FaultTask, "[ZRAM CORRUPT]", info->FaultMemAddr);
        break;
    default:
        VM_Unconscious(info->FaultTask, "[???]", info->FaultMemAddr);
        break;
    }
    // cdmp_dump_layout();
}

extern volatile uint32_t swapping;

inline static bool vmMgr_CheckAddrValid(uint32_t addr) {
    MapList_t *L;
    L = mapList_findVirtAddrInWhichMap(addr);

    if (L == NULL) {
        return false;
    }

    if ((addr - L->VMemStartAddr) >= L->memSize) {
        return false;
    }

    return true;
}

#if SEPARATE_VMM_CACHE

static uint32_t zram_free, zram_used, zram_total;

/**
static void zram_tlsf_walker(void* ptr, size_t size, int used, void* user)
{
    if(!used)
    {
        zram_free += size;
    }else{
        zram_used += size;
    }
}
*/

void zram_info(uint32_t *free, uint32_t *total)
{
    zram_used = tlsf_pool ? tlsf_used_size(tlsf_pool) : 0u;
    zram_total = ZRAM_SIZE;
    *free = (zram_used <= ZRAM_SIZE) ? (ZRAM_SIZE - zram_used) : 0u;
    *total = zram_total;
}

static inline uint32_t vrom_hash_idx(uint32_t va_2k) {
    return ((va_2k >> 11) ^ (va_2k >> 19)) & (VROM_HASH_SIZE - 1u);
}

static inline void vrom_hash_insert(uint32_t va_2k, uint8_t slot_idx) {
    if (va_2k == 0u) {
        return;
    }
    constexpr uint32_t mask = VROM_HASH_SIZE - 1u;
    uint32_t h = vrom_hash_idx(va_2k);
    for (uint32_t probe = 0u; probe < VROM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vromHashTab[pos];
        if (cur == SLOT_NONE || CachePageInfoVROM[cur].mapToVirtAddr == va_2k) {
            vromHashTab[pos] = slot_idx;
            return;
        }
    }
}

static inline uint8_t vrom_hash_find(uint32_t va_2k) {
    if (va_2k == 0u) {
        return SLOT_NONE;
    }
    constexpr uint32_t mask = VROM_HASH_SIZE - 1u;
    uint32_t h = vrom_hash_idx(va_2k);
    for (uint32_t probe = 0u; probe < VROM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vromHashTab[pos];
        if (cur == SLOT_NONE) {
            return SLOT_NONE;
        }
        if (CachePageInfoVROM[cur].mapToVirtAddr == va_2k) {
            return cur;
        }
    }
    return SLOT_NONE;
}

static inline void vrom_hash_remove(uint32_t va_2k) {
    if (va_2k == 0u) {
        return;
    }
    constexpr uint32_t mask = VROM_HASH_SIZE - 1u;
    uint32_t h = vrom_hash_idx(va_2k);
    for (uint32_t probe = 0u; probe < VROM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vromHashTab[pos];
        if (cur == SLOT_NONE) {
            return;
        }
        if (CachePageInfoVROM[cur].mapToVirtAddr == va_2k) {
            uint32_t empty = pos;
            uint32_t scan = pos;
            for (;;) {
                scan = (scan + 1u) & mask;
                uint8_t s = vromHashTab[scan];
                if (s == SLOT_NONE) {
                    vromHashTab[empty] = SLOT_NONE;
                    return;
                }
                uint32_t natural = vrom_hash_idx(CachePageInfoVROM[s].mapToVirtAddr);
                if (((scan - natural) & mask) >= ((scan - empty) & mask)) {
                    vromHashTab[empty] = s;
                    empty = scan;
                }
            }
        }
    }
}

static inline uint32_t vram_hash_idx(uint32_t va_1k) {
    return ((va_1k >> 10) ^ (va_1k >> 17)) & (VRAM_HASH_SIZE - 1u);
}

static inline void vram_hash_insert(uint32_t va_1k, uint8_t slot_idx) {
    if (va_1k == 0u) {
        return;
    }
    constexpr uint32_t mask = VRAM_HASH_SIZE - 1u;
    uint32_t h = vram_hash_idx(va_1k);
    for (uint32_t probe = 0u; probe < VRAM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vramHashTab[pos];
        if (cur == SLOT_NONE || CachePageInfoVRAM[cur].mapToVirtAddr == va_1k) {
            vramHashTab[pos] = slot_idx;
            return;
        }
    }
}

static inline uint8_t vram_hash_find(uint32_t va_1k) {
    if (va_1k == 0u) {
        return SLOT_NONE;
    }
    constexpr uint32_t mask = VRAM_HASH_SIZE - 1u;
    uint32_t h = vram_hash_idx(va_1k);
    for (uint32_t probe = 0u; probe < VRAM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vramHashTab[pos];
        if (cur == SLOT_NONE) {
            return SLOT_NONE;
        }
        if (CachePageInfoVRAM[cur].mapToVirtAddr == va_1k) {
            return cur;
        }
    }
    return SLOT_NONE;
}

static inline void vram_hash_remove(uint32_t va_1k) {
    if (va_1k == 0u) {
        return;
    }
    constexpr uint32_t mask = VRAM_HASH_SIZE - 1u;
    uint32_t h = vram_hash_idx(va_1k);
    for (uint32_t probe = 0u; probe < VRAM_HASH_SIZE; ++probe) {
        uint32_t pos = (h + probe) & mask;
        uint8_t cur = vramHashTab[pos];
        if (cur == SLOT_NONE) {
            return;
        }
        if (CachePageInfoVRAM[cur].mapToVirtAddr == va_1k) {
            uint32_t empty = pos;
            uint32_t scan = pos;
            for (;;) {
                scan = (scan + 1u) & mask;
                uint8_t s = vramHashTab[scan];
                if (s == SLOT_NONE) {
                    vramHashTab[empty] = SLOT_NONE;
                    return;
                }
                uint32_t natural = vram_hash_idx(CachePageInfoVRAM[s].mapToVirtAddr);
                if (((scan - natural) & mask) >= ((scan - empty) & mask)) {
                    vramHashTab[empty] = s;
                    empty = scan;
                }
            }
        }
    }
}

static inline void vrom_list_push_tail(
    uint8_t &head, uint8_t &tail, uint32_t &count, uint8_t idx) {
    VromSlot_t &node = CachePageInfoVROM[idx];
    node.prev = tail;
    node.next = SLOT_NONE;
    if (tail != SLOT_NONE) {
        CachePageInfoVROM[tail].next = idx;
    } else {
        head = idx;
    }
    tail = idx;
    ++count;
}

static inline uint8_t vrom_list_pop_head(
    uint8_t &head, uint8_t &tail, uint32_t &count) {
    uint8_t idx = head;
    if (idx == SLOT_NONE) {
        return SLOT_NONE;
    }
    VromSlot_t &node = CachePageInfoVROM[idx];
    head = node.next;
    if (head != SLOT_NONE) {
        CachePageInfoVROM[head].prev = SLOT_NONE;
    } else {
        tail = SLOT_NONE;
    }
    node.prev = SLOT_NONE;
    node.next = SLOT_NONE;
    --count;
    return idx;
}

static inline void vrom_list_remove(
    uint8_t &head, uint8_t &tail, uint32_t &count, uint8_t idx) {
    VromSlot_t &node = CachePageInfoVROM[idx];
    if (node.prev != SLOT_NONE) {
        CachePageInfoVROM[node.prev].next = node.next;
    } else {
        head = node.next;
    }
    if (node.next != SLOT_NONE) {
        CachePageInfoVROM[node.next].prev = node.prev;
    } else {
        tail = node.prev;
    }
    node.prev = SLOT_NONE;
    node.next = SLOT_NONE;
    --count;
}

static inline void vrom_unmap_and_invalidate(uint8_t idx) {
    uint32_t va = CachePageInfoVROM[idx].mapToVirtAddr;
    if (va) {
        mmu_unmap_page_pair(va);
        // VROM is strictly read-only, so clean-invalidate is unnecessary.
        mmu_invalidate_dcache(va, VROM_SLOT_SIZE);
        mmu_invalidate_icache_mva(va, VROM_SLOT_SIZE);
    }
}

static inline void vrom_demote_if_needed() {
    while (vromActiveCount > VROM_ACTIVE_MAX) {
        uint8_t demote = vrom_list_pop_head(vromActiveHead, vromActiveTail, vromActiveCount);
        vrom_unmap_and_invalidate(demote);
        CachePageInfoVROM[demote].state = VROM_STATE_PROB;
        vrom_list_push_tail(vromProbHead, vromProbTail, vromProbCount, demote);
    }
}

static inline void get_vram_page_and_move_to_tail() {
    vramCur = vramHead;
    vramHead = CachePageInfoVRAM[vramCur].next;
    CachePageInfoVRAM[vramHead].prev = SLOT_NONE;

    CachePageInfoVRAM[vramTail].next = vramCur;
    CachePageInfoVRAM[vramCur].prev = vramTail;
    CachePageInfoVRAM[vramCur].next = SLOT_NONE;
    vramTail = vramCur;
}

static inline void move_vram_cache_page_to_tail(uint8_t idx) {
    VramSlot_t &item = CachePageInfoVRAM[idx];
    if (item.next == SLOT_NONE) {
        return;
    }
    if (item.prev != SLOT_NONE) {
        CachePageInfoVRAM[item.prev].next = item.next;
    } else {
        vramHead = item.next;
    }
    CachePageInfoVRAM[item.next].prev = item.prev;
    item.prev = vramTail;
    item.next = SLOT_NONE;
    CachePageInfoVRAM[vramTail].next = idx;
    vramTail = idx;
}

static uint32_t compress_buffer[2048u / sizeof(uint32_t)] __attribute__((aligned(4)));
static uint32_t comp_wrkbuffer[2048u / sizeof(uint32_t)] __attribute__((aligned(4)));

extern uint32_t g_mem_comp_rate[16];
extern uint32_t g_mem_comp_rate_ptr;

static inline void *zram_slot_ptr(uint32_t ind) {
    const uint16_t off = ZRAMOffset_Tab[ind];
    return (off == 0u) ? nullptr : static_cast<void *>(ZRAM + (static_cast<uint32_t>(off) << 2));
}

static inline uint16_t zram_ptr_to_slot(const void *ptr) {
    if (ptr == nullptr) {
        return 0u;
    }
    return static_cast<uint16_t>((reinterpret_cast<uintptr_t>(ptr) - reinterpret_cast<uintptr_t>(ZRAM)) >> 2);
}

static inline void record_comp_rate(uint32_t stored_bytes) {
    g_mem_comp_rate[g_mem_comp_rate_ptr++] = (stored_bytes * 100u) / PAGE_SIZE;
    if (g_mem_comp_rate_ptr >= 16u) {
        g_mem_comp_rate_ptr = 0u;
    }
}

static inline int save_cache_page(uint8_t slot_idx, bool *dcache_cleaned_out) {
    if (dcache_cleaned_out != nullptr) {
        *dcache_cleaned_out = false;
    }
    VramSlot_t *cache_page = &CachePageInfoVRAM[slot_idx];
    const uint32_t paddr = CACHEVRAM_PAGEn_BASE(slot_idx);
    int ret = 0;
    if ((cache_page->dirty != 0u) && (cache_page->onPart == MAP_PART_FTL)) {
        mmu_clean_invalidated_dcache(cache_page->mapToVirtAddr, PAGE_SIZE);
        mmu_drain_buffer();
        if (dcache_cleaned_out != nullptr) {
            *dcache_cleaned_out = true;
        }
        const uint32_t ind = (cache_page->onSector * 2048u + cache_page->sectorOffset) / PAGE_SIZE;
        if (ind < (ZRAM_COMPRESSED_SIZE / PAGE_SIZE)) {
#if MEM_COMPRESSION_ALGORITHM == MINILZO
            // Copy once from uncached .dma_bss into D-cached staging so zero-scan
            // and MiniLZO execute at full cache speed.
            memcpy(zram_staging_buf, reinterpret_cast<const void *>(paddr), PAGE_SIZE);
            const uint16_t tag = flint::vm::zram_pack(
                zram_staging_buf,
                reinterpret_cast<uint8_t *>(compress_buffer),
                sizeof(compress_buffer),
                comp_wrkbuffer);
            if (tag == flint::vm::kZramPackError) {
                printf("COMPERR\n");
                return -5;
            }
            if (ZRAMOffset_Tab[ind] != 0u) {
                tlsf_free(tlsf_pool, zram_slot_ptr(ind));
                ZRAMOffset_Tab[ind] = 0u;
                ZRAMCompressedSize_Tab[ind] = 0u;
            }
            if (tag == 0u) {
                record_comp_rate(0u);
                cache_page->dirty = 0u;
                return 0;
            }
            const uint16_t store_len = static_cast<uint16_t>(tag & flint::vm::kZramLenMask);
            const void *src_data = (tag == (flint::vm::kZramFlagRaw | PAGE_SIZE))
                                       ? static_cast<const void *>(zram_staging_buf)
                                       : static_cast<const void *>(compress_buffer);
            record_comp_rate(store_len);

            void *compressed_page = tlsf_malloc(tlsf_pool, store_len);
            if (compressed_page != nullptr) {
                ZRAMOffset_Tab[ind] = zram_ptr_to_slot(compressed_page);
                ZRAMCompressedSize_Tab[ind] = tag;
                memcpy(compressed_page, src_data, store_len);
            } else {
                printf("ZRAM OOM!\n");
                return -2;
            }
#else
            record_comp_rate(PAGE_SIZE);
            if (ZRAMOffset_Tab[ind] != 0u) {
                tlsf_free(tlsf_pool, zram_slot_ptr(ind));
                ZRAMOffset_Tab[ind] = 0u;
                ZRAMCompressedSize_Tab[ind] = 0u;
            }
            void *raw_page = tlsf_malloc(tlsf_pool, PAGE_SIZE);
            if (raw_page != nullptr) {
                ZRAMOffset_Tab[ind] = zram_ptr_to_slot(raw_page);
                ZRAMCompressedSize_Tab[ind] = static_cast<uint16_t>(flint::vm::kZramFlagRaw | PAGE_SIZE);
                memcpy(raw_page, reinterpret_cast<const void *>(paddr), PAGE_SIZE);
            } else {
                printf("ZRAM OOM!\n");
                return -2;
            }
#endif
        } else {
            if (mem_swap_enable) {
                ret = Ftl::readSector(cache_page->onSector, 1, reinterpret_cast<uint8_t *>(compress_buffer));
                if (ret != 0) {
                    return -4;
                }
                memcpy(reinterpret_cast<uint8_t *>(compress_buffer) + cache_page->sectorOffset,
                       reinterpret_cast<const uint8_t *>(paddr), PAGE_SIZE);
                ret = Ftl::writeSector(cache_page->onSector, 1, reinterpret_cast<uint8_t *>(compress_buffer));
                if (ret != 0) {
                    return -4;
                }
            } else {
                printf("SWAP IS NOT ENABLE!!\n");
                return -3;
            }
        }
        cache_page->dirty = 0u;
    }
    return ret;
}

#else

static inline __attribute__((target("thumb"))) void get_page_and_move_to_tail() {

    CachePageCur = CachePageHead;

    CachePageHead = CachePageHead->next;
    CachePageHead->prev = NULL;

    CachePageTail->next = (CachePageInfo_t *)CachePageCur;
    CachePageCur->prev = (CachePageInfo_t *)CachePageTail;
    CachePageCur->next = NULL;

    CachePageTail = CachePageCur;
}

static inline __attribute__((target("thumb"))) void move_cache_page_to_tail(CachePageInfo_t *item) {
    if ((!item->next) && (item->prev)) {
        return;
    }
    if ((item->prev) && (item->next)) {
        item->prev->next = item->next;
        item->next->prev = item->prev;
        item->prev = (CachePageInfo_t *)CachePageTail;
        CachePageTail->next = item;
        CachePageTail = item;
        return;
    }
    if ((item->next) && (!item->prev)) {
        get_page_and_move_to_tail();
    }
}

static inline __attribute__((target("thumb"))) CachePageInfo_t *search_cache_page_by_vaddr(uint32_t vaddr) {
    CachePageInfo_t *tmp = (CachePageInfo_t *)CachePageTail;
    do {
        if (tmp->mapToVirtAddr == vaddr) {
            return tmp;
        }
        tmp = tmp->prev;
    } while (tmp);
    return NULL;
}

#if USE_TINY_PAGE
static uint8_t page_save_wr_buf[2048];
static uint8_t page_save_rd_buf[2048];
static uint32_t pagebuf_last_rd = 0xFFFFFFFF;
#endif

static inline int save_cache_page(CachePageInfo_t *cache_page) {
    int ret = 0;
    if (
        (cache_page->dirty) &&
        (cache_page->onPart == MAP_PART_FTL)) {
        mmu_clean_invalidated_dcache(cache_page->mapToVirtAddr, PAGE_SIZE);
        mmu_drain_buffer();
#if USE_TINY_PAGE
        Ftl::readSector(cache_page->onSector, 1, page_save_wr_buf);
        memcpy(&page_save_wr_buf[CachePageCur->sectorOffset], (uint8_t *)cache_page->PageOnPhyAddr, PAGE_SIZE);
        ret = Ftl::writeSector(cache_page->onSector, 1, (uint8_t *)page_save_wr_buf);
        if (pagebuf_last_rd == cache_page->onSector) {
            pagebuf_last_rd = 0xFFFFFFFF;
        }
#else
        ret = Ftl::writeSector(cache_page->onSector, 2, (uint8_t *)cache_page->PageOnPhyAddr);
#endif
        cache_page->dirty = false;
    }
    return ret;
}

#endif

bool __attribute__((target("thumb"))) vmMgr_checkAddressValid(uint32_t address, uint32_t perm) {
    if (address < MEMORY_SIZE) {
        return true;
    }
#if (VMRAM_USE_FTL == 0)
    if ((address >= VM_RAM_BASE) && (address <= VM_RAM_BASE + VM_RAM_SIZE_NONE_FTL)) {
        return true;
    }

#endif
    MapList_t *ret = mapList_findVirtAddrInWhichMap(address);
    if (ret) {
        if (ret->perm & perm) {
            return true;
        }
    }
    return false;
}

bool __attribute__((target("thumb"))) vmMgr_checkAddressRangeValid(
    uint32_t address, uint32_t size, uint32_t perm) {
    if (size == 0u || size - 1u > UINT32_MAX - address) {
        return false;
    }

    const uint32_t last_address = address + size - 1u;
    if (address < MEMORY_SIZE) {
        return last_address < MEMORY_SIZE;
    }

#if (VMRAM_USE_FTL == 0)
    if ((address >= VM_RAM_BASE) &&
        (last_address < VM_RAM_BASE + VM_RAM_SIZE_NONE_FTL)) {
        return true;
    }
#endif

    MapList_t *map = mapList_findVirtAddrInWhichMap(address);
    if ((map == NULL) || ((map->perm & perm) != perm)) {
        return false;
    }

    return (last_address >= map->VMemStartAddr) &&
           (last_address - map->VMemStartAddr < map->memSize);
}

bool __attribute__((target("thumb"))) vmMgr_checkUserRangeValid(
    uint32_t addr, uint32_t len, uint32_t perm) {
    if ((len == 0u) || (addr < static_cast<uint32_t>(MEMORY_SIZE))) {
        return false;
    }

    const uint32_t end = addr + (len - 1u);
    if (end < addr) {
        return false;
    }

#if (VMRAM_USE_FTL == 0)
    if ((addr >= static_cast<uint32_t>(VM_RAM_BASE)) &&
        ((addr - static_cast<uint32_t>(VM_RAM_BASE)) < static_cast<uint32_t>(VM_RAM_SIZE_NONE_FTL)) &&
        ((end - static_cast<uint32_t>(VM_RAM_BASE)) < static_cast<uint32_t>(VM_RAM_SIZE_NONE_FTL))) {
        return ((perm & ~static_cast<uint32_t>(PERM_R | PERM_W)) == 0u);
    }
#endif

    MapList_t *entry = mapList_findVirtAddrInWhichMap(addr);
    if (entry == NULL) {
        return false;
    }
    if ((end - entry->VMemStartAddr) >= entry->memSize) {
        return false;
    }
    return ((entry->perm & perm) == perm);
}

// volatile uint8_t m_test_read;
/*
uint32_t vmMgr_LoadPageGetPAddr(uint32_t vaddr) {
    if (!vmMgr_checkAddressValid(vaddr, PERM_R)) {
        return 0;
    }
    // m_test_read = *((uint8_t *)vaddr);
    // m_test_read--;

    for (int i = 0; i < NUM_CACHEPAGE; i++) {
#if USE_TINY_PAGE
        if (((CachePageInfo[i].mapToVirtAddr & 0xFFFFFC00) == (vaddr & 0xFFFFFC00))) {
            mmu_clean_invalidated_dcache(vaddr & 0xFFFFFC00, PAGE_SIZE);
            return (CachePageInfo[i].PageOnPhyAddr + (vaddr & (PAGE_SIZE - 1)));
        }
#else
        if (((CachePageInfo[i].mapToVirtAddr & 0xFFFFF000) == (vaddr & 0xFFFFF000))) {
            mmu_clean_invalidated_dcache(vaddr & 0xFFFFF000, PAGE_SIZE);
            return (CachePageInfo[i].PageOnPhyAddr + (vaddr & (PAGE_SIZE - 1)));
        }
#endif
    }

    return 0;
}
*/
#if SEPARATE_VMM_CACHE

void vmMgr_ReleaseAllPage() {
    mmu_clean_invalidate_dcache_all();
    mmu_invalidate_icache();
    mmu_unmap_all_vm();

    // _boot already zeroed all of .dma_bss; reset ZRAM pool/tables and cache on VM restart.
    if (vmMgrInit) {
        memset(CachePageTotal, 0, sizeof(CachePageTotal));
        tlsf_pool = tlsf_create_with_pool(ZRAM, sizeof(ZRAM));
        memset(ZRAMOffset_Tab, 0, sizeof(ZRAMOffset_Tab));
        memset(ZRAMCompressedSize_Tab, 0, sizeof(ZRAMCompressedSize_Tab));
    }
    memset(CachePageInfoVRAM, 0, sizeof(CachePageInfoVRAM));
    memset(CachePageInfoVROM, 0, sizeof(CachePageInfoVROM));
    memset(vromHashTab, SLOT_NONE, sizeof(vromHashTab));
    memset(vramHashTab, SLOT_NONE, sizeof(vramHashTab));
    for (uint32_t i = 0; i < NUM_VROM_SLOTS; i++) {
        CachePageInfoVROM[i].mapToVirtAddr = 0u;
        CachePageInfoVROM[i].onSector = 0u;
        CachePageInfoVROM[i].prev = SLOT_NONE;
        CachePageInfoVROM[i].next = (i + 1u < NUM_VROM_SLOTS) ? static_cast<uint8_t>(i + 1u) : SLOT_NONE;
        CachePageInfoVROM[i].state = VROM_STATE_FREE;
    }

    vromFreeHead = 0u;
    memset(vromPinned, SLOT_NONE, sizeof(vromPinned));
    vromActiveHead = vromActiveTail = SLOT_NONE;
    vromActiveCount = 0u;
    vromProbHead = vromProbTail = SLOT_NONE;
    vromProbCount = 0u;

    for (uint32_t i = 0; i < NUM_CACHEPAGE_VRAM; i++) {
        CachePageInfoVRAM[i].dirty = 0u;
        CachePageInfoVRAM[i].onPart = 0xFFu;
        CachePageInfoVRAM[i].onSector = 0u;
        CachePageInfoVRAM[i].sectorOffset = 0u;
        CachePageInfoVRAM[i].mapToVirtAddr = 0u;
        CachePageInfoVRAM[i].prev = (i > 0u) ? static_cast<uint8_t>(i - 1u) : SLOT_NONE;
        CachePageInfoVRAM[i].next = (i + 1u < NUM_CACHEPAGE_VRAM) ? static_cast<uint8_t>(i + 1u) : SLOT_NONE;
    }

    vramCur = vramHead = 0u;
    vramTail = static_cast<uint8_t>(NUM_CACHEPAGE_VRAM - 1u);
}

#else

void vmMgr_ReleaseAllPage() {
    memset(CachePage, 0, sizeof(CachePage));
    memset(CachePageInfo, 0, sizeof(CachePageInfo));
    for (int i = 0; i < NUM_CACHEPAGE; i++) {
        CachePageInfo[i].dirty = false;
        CachePageInfo[i].onPart = -1;
        CachePageInfo[i].onSector = 0;
        CachePageInfo[i].sectorOffset = 0;
        CachePageInfo[i].PageOnPhyAddr = CACHE_PAGEn_BASE(i);
        CachePageInfo[i].mapToVirtAddr = 0;
        CachePageInfo[i].lock = false;
        if (i > 0) {
            CachePageInfo[i - 1].next = &CachePageInfo[i];
            CachePageInfo[i].prev = &CachePageInfo[i - 1];
        }
    }

    CachePageCur = CachePageHead = &CachePageInfo[0];
    CachePageTail = &CachePageInfo[NUM_CACHEPAGE - 1];

    mmu_drain_buffer();

    for (uint32_t i = VM_ROM_BASE; i < VM_ROM_BASE + VM_ROM_SIZE; i += PAGE_SIZE) {
        mmu_unmap_page(i);
        mmu_clean_invalidated_dcache(i, PAGE_SIZE);
    }
    for (uint32_t i = VM_RAM_BASE; i < VM_RAM_BASE + VM_RAM_SIZE; i += PAGE_SIZE) {
        mmu_unmap_page(i);
        mmu_clean_dcache(i, PAGE_SIZE);
        mmu_clean_invalidated_dcache(i, PAGE_SIZE);
    }

    mmu_invalidate_tlb();
    mmu_invalidate_icache();
    mmu_clean_invalidate_dcache_all();
}

#endif

void __attribute__((optimize("-Os"))) vmMgr_task() {
    pageFaultInfo_t currentFault;
    MapList_t *mapinfo;

    for (;;) {
        while (xQueueReceive(PageFaultQueue, &currentFault, portMAX_DELAY) == pdTRUE) {
            vTaskSuspend(currentFault.FaultTask);

            VM_INFO("PAGE FAULT TASK [%s]. access %08x, FSR:%08x\n",
                    pcTaskGetName(currentFault.FaultTask), currentFault.FaultMemAddr, currentFault.FSR);

#if USE_HARDWARE_DFLPT
            if (reload_DFLPT_seg(currentFault.FaultMemAddr >> 20) == 2) {
                vTaskResume(currentFault.FaultTask);
                g_vm_in_pagefault = false;
                swapping = 0;
                continue;
            }
#endif

            if (vmMgr_CheckAddrValid(currentFault.FaultMemAddr) == false) {
                taskAccessFaultAddr(&currentFault, "Area is not mapped.");
                if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_PAB) {
                    printf("PAB\n");
                }
                if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_DAB) {
                    printf("DAB\n");
                }
                g_vm_in_pagefault = false;
                swapping = 0;
                continue;
            }

            switch (currentFault.FSR) {
            case FSR_DATA_ACCESS_UNMAP_PAB:
            case FSR_DATA_ACCESS_UNMAP_DAB: {
                VM_INFO("Catch UnMap Mem:%s,%08x\n", pcTaskGetName(currentFault.FaultTask), currentFault.FaultMemAddr);
                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if (mapinfo) {
#if SEPARATE_VMM_CACHE
                    switch (mapinfo->part) {
                    case MAP_PART_RAWFLASH: {
                        const uint32_t fault_va_2k = currentFault.FaultMemAddr & ~(VROM_SLOT_SIZE - 1u);

                        // 0. First-24 KB VROM hot-page pinning (FreeRTOS kernel + hot text).
                        if ((fault_va_2k >= static_cast<uint32_t>(VM_ROM_BASE)) &&
                            (fault_va_2k < (static_cast<uint32_t>(VM_ROM_BASE) + VROM_PINNED_BYTES))) {
                            const uint32_t pin_idx = (fault_va_2k - static_cast<uint32_t>(VM_ROM_BASE)) / VROM_SLOT_SIZE;
                            uint8_t slot_idx = vromPinned[pin_idx];
                            if (slot_idx != SLOT_NONE) {
                                VromSlot_t &slot = CachePageInfoVROM[slot_idx];
                                mmu_map_page_pair(
                                    slot.mapToVirtAddr,
                                    CACHEVROM_SLOTn_BASE(slot_idx),
                                    AP_READONLY,
                                    VM_CACHE_ENABLE,
                                    VM_BUFFER_ENABLE);
                                vTaskResume(currentFault.FaultTask);
                                break;
                            }

                            g_page_vrom_fault_cnt++;
                            if (vromFreeHead != SLOT_NONE) {
                                slot_idx = vromFreeHead;
                                vromFreeHead = CachePageInfoVROM[slot_idx].next;
                                CachePageInfoVROM[slot_idx].prev = SLOT_NONE;
                                CachePageInfoVROM[slot_idx].next = SLOT_NONE;
                            } else if (vromProbHead != SLOT_NONE) {
                                slot_idx = vrom_list_pop_head(vromProbHead, vromProbTail, vromProbCount);
                                vrom_hash_remove(CachePageInfoVROM[slot_idx].mapToVirtAddr);
                            } else {
                                slot_idx = vrom_list_pop_head(vromActiveHead, vromActiveTail, vromActiveCount);
                                vrom_hash_remove(CachePageInfoVROM[slot_idx].mapToVirtAddr);
                                vrom_unmap_and_invalidate(slot_idx);
                            }

                            VromSlot_t &slot = CachePageInfoVROM[slot_idx];
                            slot.mapToVirtAddr = fault_va_2k;
                            slot.onSector = mapinfo->PartStartSector + (fault_va_2k - mapinfo->VMemStartAddr) / VROM_SLOT_SIZE;
                            slot.state = VROM_STATE_PINNED;
                            const uint32_t paddr = CACHEVROM_SLOTn_BASE(slot_idx);
                            Mtd::readPhyPage(slot.onSector, 0, VROM_SLOT_SIZE, (uint8_t *)paddr);

                            vromPinned[pin_idx] = slot_idx;
                            mmu_map_page_pair(
                                slot.mapToVirtAddr,
                                paddr,
                                AP_READONLY,
                                VM_CACHE_ENABLE,
                                VM_BUFFER_ENABLE);

                            vTaskResume(currentFault.FaultTask);
                            break;
                        }

                        // 1. O(1) lookup across probation and active VROM slots.
                        uint8_t slot_idx = vrom_hash_find(fault_va_2k);
                        if (slot_idx != SLOT_NONE) {
                            VromSlot_t &slot = CachePageInfoVROM[slot_idx];
                            const uint32_t paddr = CACHEVROM_SLOTn_BASE(slot_idx);
                            if (slot.state == VROM_STATE_PROB) {
                                // Second-chance LRU rescue from probation (zero Flash I/O).
                                g_page_vrom_soft_fault_cnt++;
                                vrom_list_remove(vromProbHead, vromProbTail, vromProbCount, slot_idx);
                                slot.state = VROM_STATE_ACTIVE;
                                mmu_map_page_pair(
                                    slot.mapToVirtAddr,
                                    paddr,
                                    AP_READONLY,
                                    VM_CACHE_ENABLE,
                                    VM_BUFFER_ENABLE);
                                vrom_list_push_tail(vromActiveHead, vromActiveTail, vromActiveCount, slot_idx);
                                vrom_demote_if_needed();
                            } else {
                                // Guard against duplicate concurrent faults on the same 2 KiB page.
                                mmu_map_page_pair(
                                    slot.mapToVirtAddr,
                                    paddr,
                                    AP_READONLY,
                                    VM_CACHE_ENABLE,
                                    VM_BUFFER_ENABLE);
                            }
                            vTaskResume(currentFault.FaultTask);
                            break;
                        }

                        // 2. Hard miss: read full 2 KiB NAND page directly into VROM SRAM slot.
                        g_page_vrom_fault_cnt++;
                        if (vromFreeHead != SLOT_NONE) {
                            slot_idx = vromFreeHead;
                            vromFreeHead = CachePageInfoVROM[slot_idx].next;
                            CachePageInfoVROM[slot_idx].prev = SLOT_NONE;
                            CachePageInfoVROM[slot_idx].next = SLOT_NONE;
                        } else if (vromProbHead != SLOT_NONE) {
                            // Already unmapped and cache-invalidated upon demotion.
                            slot_idx = vrom_list_pop_head(vromProbHead, vromProbTail, vromProbCount);
                            vrom_hash_remove(CachePageInfoVROM[slot_idx].mapToVirtAddr);
                        } else {
                            slot_idx = vrom_list_pop_head(vromActiveHead, vromActiveTail, vromActiveCount);
                            vrom_hash_remove(CachePageInfoVROM[slot_idx].mapToVirtAddr);
                            vrom_unmap_and_invalidate(slot_idx);
                        }

                        VromSlot_t &slot = CachePageInfoVROM[slot_idx];
                        slot.mapToVirtAddr = fault_va_2k;
                        slot.onSector = mapinfo->PartStartSector + (fault_va_2k - mapinfo->VMemStartAddr) / VROM_SLOT_SIZE;
                        slot.state = VROM_STATE_ACTIVE;
                        const uint32_t paddr = CACHEVROM_SLOTn_BASE(slot_idx);
                        Mtd::readPhyPage(slot.onSector, 0, VROM_SLOT_SIZE, (uint8_t *)paddr);
                        vrom_hash_insert(fault_va_2k, slot_idx);

                        mmu_map_page_pair(
                            slot.mapToVirtAddr,
                            paddr,
                            AP_READONLY,
                            VM_CACHE_ENABLE,
                            VM_BUFFER_ENABLE);

                        vrom_list_push_tail(vromActiveHead, vromActiveTail, vromActiveCount, slot_idx);
                        vrom_demote_if_needed();

                        vTaskResume(currentFault.FaultTask);
                        break;
                    }

                    case MAP_PART_FTL: {
                        g_page_vram_fault_cnt++;
                        get_vram_page_and_move_to_tail();
                        bool dcache_cleaned = false;
                        int ret = save_cache_page(vramCur, &dcache_cleaned);
                        if (ret == -2) {
                            currentFault.FSR = FSR_ZRAM_OOM;
                            taskAccessFaultAddr(&currentFault, "ZRAM OUT OF MEMORY");
                            break;
                        } else if (ret == -3) {
                            currentFault.FSR = FSR_SWAP_NOTENABLE;
                            taskAccessFaultAddr(&currentFault, "SWAP NOT ENABLE");
                            break;
                        } else if (ret == -4) {
                            currentFault.FSR = FSR_FTL_IO;
                            taskAccessFaultAddr(&currentFault, "SWAP PAGE WRITE FAILED");
                            break;
                        } else if (ret == -5) {
                            currentFault.FSR = FSR_ZRAM_CORRUPT;
                            taskAccessFaultAddr(&currentFault, "ZRAM COMPRESS ERROR");
                            break;
                        }
                        VramSlot_t &vslot = CachePageInfoVRAM[vramCur];
                        const uint32_t paddr = CACHEVRAM_PAGEn_BASE(vramCur);
                        if (vslot.mapToVirtAddr) {
                            vram_hash_remove(vslot.mapToVirtAddr);
                            if (!dcache_cleaned) {
                                mmu_invalidate_dcache(vslot.mapToVirtAddr, PAGE_SIZE);
                                mmu_drain_buffer();
                            }
                            mmu_unmap_page(vslot.mapToVirtAddr);
                            vslot.mapToVirtAddr = 0u;
                            vslot.dirty = 0u;
                            vslot.onPart = 0xFFu;
                        }
                        const uint32_t fault_va = currentFault.FaultMemAddr & ~(PAGE_SIZE - 1u);
                        const uint32_t on_sector = mapinfo->PartStartSector + ((currentFault.FaultMemAddr - mapinfo->VMemStartAddr) & 0xFFFFFC00u) / 2048u;
                        const uint16_t sector_off = ((currentFault.FaultMemAddr / 1024u) % 2u) ? 1024u : 0u;
                        const uint32_t zram_ind = (on_sector * 2048u + sector_off) / PAGE_SIZE;
                        bool map_rw = false;
                        uint8_t dirty = 0u;
                        if (zram_ind < (ZRAM_COMPRESSED_SIZE / PAGE_SIZE)) {
                            void *zptr = zram_slot_ptr(zram_ind);
                            if (zptr != nullptr) {
#if MEM_COMPRESSION_ALGORITHM == MINILZO
                                const uint16_t tag = ZRAMCompressedSize_Tab[zram_ind];
                                if (tag == 0u) {
                                    currentFault.FSR = FSR_ZRAM_CORRUPT;
                                    taskAccessFaultAddr(&currentFault, "ZRAM CORRUPT TAG");
                                    break;
                                }
                                if (tag == (flint::vm::kZramFlagRaw | PAGE_SIZE)) {
                                    memcpy(reinterpret_cast<void *>(paddr), zptr, PAGE_SIZE);
                                } else {
                                    if (!flint::vm::zram_unpack(
                                            reinterpret_cast<uint8_t *>(zram_staging_buf),
                                            static_cast<const uint8_t *>(zptr),
                                            tag)) {
                                        currentFault.FSR = FSR_ZRAM_CORRUPT;
                                        taskAccessFaultAddr(&currentFault, "ZRAM DECOMPRESS ERROR");
                                        break;
                                    }
                                    memcpy(reinterpret_cast<void *>(paddr), zram_staging_buf, PAGE_SIZE);
                                }
#else
                                memcpy(reinterpret_cast<void *>(paddr), zptr, PAGE_SIZE);
#endif
                            } else {
                                memset(reinterpret_cast<void *>(paddr), 0, PAGE_SIZE);
#if MEM_COMPRESSION_ALGORITHM == MINILZO
                                // Under MiniLZO an unmodified zero page packs to tag=0 (0 bytes),
                                // so mapping RW directly avoids a redundant write-fault trap.
                                map_rw = true;
                                dirty = 1u;
#endif
                            }
                        } else {
                            if (mem_swap_enable) {
                                int read_result = Ftl::readSector(
                                    on_sector, 1, reinterpret_cast<uint8_t *>(compress_buffer));
                                if (read_result != 0) {
                                    currentFault.FSR = FSR_FTL_IO;
                                    taskAccessFaultAddr(&currentFault, "SWAP PAGE READ FAILED");
                                    break;
                                }
                                memcpy(reinterpret_cast<uint8_t *>(paddr),
                                       reinterpret_cast<uint8_t *>(compress_buffer) + sector_off,
                                       PAGE_SIZE);
                            } else {
                                currentFault.FSR = FSR_SWAP_NOTENABLE;
                                taskAccessFaultAddr(&currentFault, "SWAP NOT ENABLE");
                                break;
                            }
                        }

                        vslot.mapToVirtAddr = fault_va;
                        vslot.onPart = static_cast<uint8_t>(mapinfo->part);
                        vslot.onSector = on_sector;
                        vslot.sectorOffset = sector_off;
                        vslot.dirty = dirty;
                        vram_hash_insert(fault_va, vramCur);

                        mmu_map_page(
                            vslot.mapToVirtAddr,
                            paddr,
                            map_rw ? AP_SYSRW_USRRW : AP_READONLY,
                            VM_CACHE_ENABLE,
                            VM_BUFFER_ENABLE);

                        if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_PAB)
                            mmu_invalidate_icache_mva(vslot.mapToVirtAddr, PAGE_SIZE);
                        vTaskResume(currentFault.FaultTask);
                        break;

                    } break;
                    default:
                        printf("VMMGR: Unknown map!\n");
                        break;
                    }
                    break;

#else
                    get_page_and_move_to_tail();
                    save_cache_page((CachePageInfo_t *)CachePageCur);
                    if (CachePageCur->mapToVirtAddr) {
                        mmu_unmap_page(CachePageCur->mapToVirtAddr);
                    }
#if USE_TINY_PAGE
                    CachePageCur->mapToVirtAddr = currentFault.FaultMemAddr & ~(PAGE_SIZE - 1);
                    CachePageCur->onPart = mapinfo->part;
                    CachePageCur->onSector = mapinfo->PartStartSector + ((currentFault.FaultMemAddr - mapinfo->VMemStartAddr) & 0xFFFFFC00) / 2048;
                    CachePageCur->sectorOffset = (currentFault.FaultMemAddr / 1024) % 2 ? 1024 : 0;
                    CachePageCur->dirty = false;
#else
                    CachePageCur->mapToVirtAddr = currentFault.FaultMemAddr & 0xFFFFF000;
                    CachePageCur->onPart = mapinfo->part;
                    CachePageCur->onSector = mapinfo->PartStartSector + ((currentFault.FaultMemAddr - mapinfo->VMemStartAddr) & 0xFFFFF000) / 2048;
                    CachePageCur->dirty = false;
#endif
                    int ret = 0;

                    switch (mapinfo->part) {
                    case MAP_PART_RAWFLASH:
                        g_page_vrom_fault_cnt++;
#if USE_TINY_PAGE
                        ret = Mtd::readPhyPage(CachePageCur->onSector, CachePageCur->sectorOffset, PAGE_SIZE, (uint8_t *)CachePageCur->PageOnPhyAddr);
#else
                        ret = Mtd::readPhyPage(CachePageCur->onSector, 0, 2048, (uint8_t *)CachePageCur->PageOnPhyAddr);
                        ret = Mtd::readPhyPage(CachePageCur->onSector + 1, 0, 2048, (uint8_t *)(CachePageCur->PageOnPhyAddr + 2048));
#endif
                        // INFO("rom:%d\n", CachePageCur->onSector );
                        break;
                    case MAP_PART_FTL:
                        g_page_vram_fault_cnt++;
#if USE_TINY_PAGE
                        if (pagebuf_last_rd != CachePageCur->onSector) {
                            ret = Ftl::readSector(CachePageCur->onSector, 1, (uint8_t *)page_save_rd_buf);
                        }

                        {
                            memcpy((uint8_t *)CachePageCur->PageOnPhyAddr, &page_save_rd_buf[CachePageCur->sectorOffset], PAGE_SIZE);
                            pagebuf_last_rd = CachePageCur->onSector;
                        }

#else
                        ret = Ftl::readSector(CachePageCur->onSector, 2, (uint8_t *)CachePageCur->PageOnPhyAddr);
#endif
                        // INFO("ram:%d\n", CachePageCur->onSector );
                        break;

                    case MAP_PART_SYS: {
                        void vm_set_irq_num(uint32_t IRQNum, uint32_t r1, uint32_t r2, uint32_t r3);
                        void vm_jump_irq();
                        void vm_save_context();

                        vm_save_context();
                        vm_jump_irq();
                        vm_set_irq_num(LL_IRQ_MMU, CachePageCur->mapToVirtAddr, 0, 0);
                    }

                    break;
                    default:
                        ret = -1;
                        break;
                    }

                    if (ret >= 0) {

                        mmu_map_page(
                            CachePageCur->mapToVirtAddr,
                            CachePageCur->PageOnPhyAddr,
                            AP_READONLY,
                            VM_CACHE_ENABLE,
                            VM_BUFFER_ENABLE);

                        if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_DAB)
                            mmu_clean_invalidated_dcache(CachePageCur->mapToVirtAddr, PAGE_SIZE);
                        if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_PAB)
                            mmu_invalidate_icache();
                        mmu_invalidate_tlb();

                        // LL_CheckIRQAndTrap();
                        vTaskResume(currentFault.FaultTask);
                        g_vm_in_pagefault = false;
                        break;
                    }
                    taskAccessFaultAddr(&currentFault, "Remap Failed.");
                    break;
#endif
                }
                taskAccessFaultAddr(&currentFault, "Unknown Map.");
                break;
            }

            case FSR_DATA_WR_RDONLY: {
                VM_INFO("Catch WR RO Mem:%s,%08x\n", pcTaskGetName(currentFault.FaultTask), currentFault.FaultMemAddr);
                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if (mapinfo) {
                    if (mapinfo->perm & PERM_W) {
#if SEPARATE_VMM_CACHE
                        uint8_t gotIdx = vram_hash_find(currentFault.FaultMemAddr & 0xFFFFFC00u);
                        if (gotIdx != SLOT_NONE) {
                            VramSlot_t &gotCache = CachePageInfoVRAM[gotIdx];
                            // The resident copy becomes authoritative once writable; release
                            // its obsolete ZRAM slot immediately to keep pool headroom high.
                            const uint32_t zind = (gotCache.onSector * 2048u + gotCache.sectorOffset) / PAGE_SIZE;
                            if (zind < (ZRAM_COMPRESSED_SIZE / PAGE_SIZE) && ZRAMOffset_Tab[zind] != 0u) {
                                tlsf_free(tlsf_pool, zram_slot_ptr(zind));
                                ZRAMOffset_Tab[zind] = 0u;
                                ZRAMCompressedSize_Tab[zind] = 0u;
                            }
                            gotCache.dirty = 1u;
                            move_vram_cache_page_to_tail(gotIdx);
                            mmu_map_page(gotCache.mapToVirtAddr,
                                         CACHEVRAM_PAGEn_BASE(gotIdx),
                                         AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);

                            g_page_vram_fault_cnt++;
                            vTaskResume(currentFault.FaultTask);
                        } else {
                            printf("search_vram_cache_page_by_vaddr failed\n");
                            taskAccessFaultAddr(&currentFault, "VRAM cache miss.");
                        }
#else

#if USE_TINY_PAGE
                        CachePageInfo_t *gotCache = search_cache_page_by_vaddr(currentFault.FaultMemAddr & 0xFFFFFC00);
#else
                        CachePageInfo_t *gotCache = search_cache_page_by_vaddr(currentFault.FaultMemAddr & 0xFFFFF000);
#endif
                        if (gotCache) {
                            // INFO("Get:%08x\n", gotCache->mapToVirtAddr);
                            gotCache->dirty = true;
                            move_cache_page_to_tail(gotCache);
                            // mmu_unmap_page(gotCache->mapToVirtAddr);
                            mmu_map_page(gotCache->mapToVirtAddr,
                                         gotCache->PageOnPhyAddr,
                                         AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);

                            mmu_clean_invalidated_dcache(gotCache->mapToVirtAddr, PAGE_SIZE);

                            mmu_invalidate_tlb();

                            // LL_CheckIRQAndTrap();
                            g_page_vram_fault_cnt++;
                            vTaskResume(currentFault.FaultTask);
                            g_vm_in_pagefault = false;
                        } else {
                            taskAccessFaultAddr(&currentFault, "VRAM cache miss.");
                        }
#endif
                    } else {
                        taskAccessFaultAddr(&currentFault, "Memory can not be written.");
                        // INFO("Read Only Page!\n");
                    }
                } else {
                    taskAccessFaultAddr(&currentFault, "Unknown Map.");
                }
                // mmu_dumpMapInfo();
                // vTaskResume(currentFault.FaultTask);
                // vTaskSuspend(vmBlockTask);

            } break;
            default:
                VM_ERR("Unknown Task Fault Reason.\n");
                taskAccessFaultAddr(&currentFault, "Unhandled fault FSR.");
                break;
            }
            g_vm_in_pagefault = false;
            swapping = 0;
        }
    }
}

void vmMgr_init() {
    PageFaultQueue = xQueueCreate(32, sizeof(pageFaultInfo_t));
#if SEPARATE_VMM_CACHE
    tlsf_pool = tlsf_create_with_pool(ZRAM, sizeof(ZRAM));
    memset(ZRAMOffset_Tab, 0, sizeof(ZRAMOffset_Tab));
    memset(ZRAMCompressedSize_Tab, 0, sizeof(ZRAMCompressedSize_Tab));
#endif
    mapListInit();
    mmu_init();

    vmMgr_ReleaseAllPage();

    // Display::putStr(0, 16 * 1, "Waiting for Flash GC...", 0, 255, 16);
    Display::fillBox(48, 80, 208, 96, 200);
    Display::fillBox(50, 82, 206, 94, 255);
    // Display::fillBox(32, 32, 224, 64, 128);
    // Display::putStr(60, 42, "Wait for Flash GC ", 255, 128, 16);

    Display::fillBox(48, 80, 208, 96, 200);
    Display::fillBox(50, 82, 206, 94, 255);

    // Display::fillBox(52, 84, 90, 92, 16);
    for (int i = 54; i <= 90; ++i)
        Display::fillBox(i - 2, 84, i, 92, 72);
    for (int i = 0; i < FLASH_FTL_DATA_SECTOR; i++) {
        // Ftl::trimSector(i);
    }

    mapList_AddPartitionMap(MAP_PART_RAWFLASH, PERM_R, VM_ROM_BASE, FLASH_SYSTEM_BLOCK * 64, VM_ROM_SIZE);

#if (VMRAM_USE_FTL == 1)
    mapList_AddPartitionMap(MAP_PART_FTL, PERM_R | PERM_W, VM_RAM_BASE, 0, VM_RAM_SIZE);
#else
    uint32_t paddr = (uint32_t)vm_ram_none_ftl;
    for (uint32_t vaddr = VM_RAM_BASE; vaddr < (VM_RAM_BASE + VM_RAM_SIZE_NONE_FTL); vaddr += PAGE_SIZE) {
        mmu_map_page(vaddr, paddr, AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
        paddr += PAGE_SIZE;
    }
    mmu_invalidate_tlb();
    //

#endif

    // mapList_AddPartitionMap(MAP_PART_SYS, PERM_R | PERM_W, VM_SYS_ROM_BASE, 0, VM_SYS_ROM_SIZE);

    // xTaskCreate(vVmBlockTask, "VM Swap IO Waiting", 12, NULL, 6, &vmBlockTask);
    // vTaskSuspend(vmBlockTask);
    /*
        for (int i = 0; i < NUM_CACHEPAGE_VROM; i++) {
            INFO("CACHEVROM_PAGEn_BASE:%d,%p\n", i, CACHEVROM_PAGEn_BASE(i));
        }

        for (int i = 0; i < NUM_CACHEPAGE_VRAM; i++) {
            INFO("CACHEVRAM_PAGEn_BASE:%d,%p\n", i, CACHEVRAM_PAGEn_BASE(i));
        }
        */

    INFO("Virtual Memory Enable.\n");
    vmMgrInit = true;
}

bool vmMgrInited() {
    return vmMgrInit;
}
