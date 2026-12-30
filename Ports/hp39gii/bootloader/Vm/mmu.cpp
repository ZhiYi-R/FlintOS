/**
 * @file Ports/hp39gii/bootloader/Vm/mmu.cpp
 * @brief MMU setup and page table management
 */


#include "FreeRTOS.h"
#include "task.h"

#include "reg_model.hpp"

#include "SystemConfig.h"
#include "mmu.h"
#include <stdbool.h>

#include "debug.h"

#define L1PTE_NUM       (2049)
 
#if USE_HARDWARE_DFLPT
    #define DFLPT_BASE  (0x800C0000)
    #define MAX_SEG_SUPPORTED (15U)
    #define INC_HW_MPTE_Ptr()  do{HW_MPTE_Ptr++;if(HW_MPTE_Ptr > 7)HW_MPTE_Ptr = 1;}while(0)
    uint32_t *L1PTE = (uint32_t *)DFLPT_BASE;

    uint32_t HW_MPTE_Ptr = 1;
    //uint32_t MPTE_Table[MAX_SEG_SUPPORTED][2]; //ind, [0]for_seg  [1]val(L2PTE ptr)

struct MPTE_Table_t
    {
        uint32_t seg;
        uint32_t val;
    };
  

//struct MPTE_Table_t MPTE_Table[15];
    

#else
    DMA_BSS_ATTR alignas(16384) uint32_t L1PTE[L1PTE_NUM]; // Must be 16 KiB aligned
    uint32_t DFLPT_BASE = reinterpret_cast<uint32_t>(L1PTE);
#endif

#if USE_TINY_PAGE

#if USE_HARDWARE_DFLPT
    DMA_BSS_ATTR alignas(4096) uint32_t L2PTE_BLOCK[TOTAL_VM_SEG * 1024];
    struct MPTE_Table_t MPTE_Table[MAX_SEG_SUPPORTED];
    #define SEGn_L2TAB_BASE(x)    ((uint32_t)(&L2PTE_BLOCK[(x) * 1024]))
#else
    DMA_BSS_ATTR alignas(4096) uint32_t L2PTE[TOTAL_VM_SEG * 1024];
    #define SEGn_L2TAB_BASE(x)    ((uint32_t)(&L2PTE[(x) * 1024]))
#endif
#else
    DMA_BSS_ATTR alignas(1024) uint32_t L2PTE[TOTAL_VM_SEG * 256];
    #define SEGn_L2TAB_BASE(x)    ((uint32_t)(&L2PTE[(x) * 256]))
#endif

static DMA_BSS_ATTR alignas(1024) uint32_t Seg0_L2PTE[256];

#define VADDR_TO_L1SEGn(addr)   ((addr) >> 20)

#define GetPTEMapType(x)  ((x)&0x3)

#define CACHE_LINE_SIZE     32

#define MMU_ALIGNED_1K_2K(op) do { \
    if ((size == 1024u || size == 2048u) && \
        ((buffer & 1023u) == 0u) && \
        (buffer <= (0xFFFFFFFFu - (size - 1u)))) { \
        uint32_t p = buffer; \
        const uint32_t end = buffer + size; \
        __asm__ volatile( \
            "1:\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            op "\n\t" "add %[p], %[p], #32\n\t" \
            "cmp %[p], %[end]\n\t" \
            "bne 1b" \
            : [p] "+&r"(p) \
            : [end] "r"(end) \
            : "cc", "memory"); \
        return; \
    } \
} while (0)

void mmu_clean_invalidated_cache_index(uint32_t index)
{
    __asm volatile ("mcr p15, 0, %0, c7, c14, 2" :: "r"(index) : "memory");
}

void mmu_clean_invalidated_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0u) {
        return;
    }
    MMU_ALIGNED_1K_2K("mcr p15, 0, %[p], c7, c14, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1u);
    const uint32_t last = ((size - 1u) > (0xFFFFFFFFu - buffer)) ? 0xFFFFFFFFu : (buffer + (size - 1u));
    const uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1u);

    for (;;) {
        __asm volatile ("mcr p15, 0, %0, c7, c14, 1" :: "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_clean_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0u) {
        return;
    }

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1u);
    const uint32_t last = ((size - 1u) > (0xFFFFFFFFu - buffer)) ? 0xFFFFFFFFu : (buffer + (size - 1u));
    const uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1u);

    for (;;) {
        __asm volatile ("mcr p15, 0, %0, c7, c10, 1" :: "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_drain_buffer()
{
    uint32_t value = 0;
    __asm volatile("mcr p15,0,%0,c7,c10,4" :: "r"(value) : "memory");
}

void mmu_invalidate_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0u) {
        return;
    }
    MMU_ALIGNED_1K_2K("mcr p15, 0, %[p], c7, c6, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1u);
    const uint32_t last = ((size - 1u) > (0xFFFFFFFFu - buffer)) ? 0xFFFFFFFFu : (buffer + (size - 1u));
    const uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1u);

    for (;;) {
        __asm volatile ("mcr p15, 0, %0, c7, c6, 1" :: "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_invalidate_icache_mva(uint32_t buffer, uint32_t size)
{
    if (size == 0u) {
        return;
    }
    MMU_ALIGNED_1K_2K("mcr p15, 0, %[p], c7, c5, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1u);
    const uint32_t last = ((size - 1u) > (0xFFFFFFFFu - buffer)) ? 0xFFFFFFFFu : (buffer + (size - 1u));
    const uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1u);

    for (;;) {
        __asm volatile ("mcr p15, 0, %0, c7, c5, 1" :: "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_invalidate_tlb()
{
    uint32_t value = 0;
    __asm volatile ("mcr p15, 0, %0, c8, c7, 0" :: "r"(value) : "memory");

}

void mmu_invalidate_tlb_mva(uint32_t vaddr)
{
    uint32_t mva = vaddr & ~0x3FFu;
    __asm volatile ("mcr p15, 0, %0, c8, c7, 1" :: "r"(mva) : "memory");
}

void mmu_invalidate_icache()
{
    uint32_t value = 0;

    __asm volatile ("mcr p15, 0, %0, c7, c5, 0" :: "r"(value) : "memory");
}


void mmu_invalidate_dcache_all()
{
    uint32_t value = 0;

    __asm volatile (" mcr p15, 0, %0, c7, c6, 0 " :: "r"(value) : "memory");
}

void mmu_clean_invalidate_dcache_all(void)
{
    __asm volatile (
        "1: mrc p15, 0, r15, c7, c14, 3\n\t"
        "   bne 1b\n\t"
        ::: "cc", "memory"
    );
    mmu_drain_buffer();
}

void mmu_set_rs(uint32_t rs) {
    uint32_t c1_r;
    __asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(c1_r) :: "memory");
    c1_r &= ~(0x3U << 8);
    c1_r |= (rs & 0x3U) << 8;
    c1_r |= 0x78U; // ARM926EJ-S CP15 c1 SBO bits [6:3]
    __asm volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(c1_r) : "memory");
}

void mmu_SetDomainPermCheck(uint32_t domain, bool check)
{
    if (domain >= 16U) {
        return;
    }

    uint32_t c3;
    __asm volatile("mrc p15,0,%0,c3,c0,0" : "=r"(c3) :: "memory");


    c3 &= ~(0x3U << (domain * 2U));
    if(check)
    {
        c3 |= (0x1U << (domain * 2U));
    }else
    {
        c3 |= (0x3U << (domain * 2U));
    }

    __asm volatile("mcr p15,0,%0,c3,c0,0" :: "r"(c3) : "memory");
}

void mmu_enable(uint32_t base)
{
    uint32_t c1;

    __asm volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"(base) : "memory");    // Write L1 Trans-table base addr;

    mmu_invalidate_dcache_all();
    mmu_invalidate_icache();
    mmu_invalidate_tlb();
    mmu_drain_buffer();

    __asm volatile(
        "mrc p15, 0, %0, c1, c0, 0\n\t"     // Read MMU c1 Register;
        "orr %0, %0, #0x0005\n\t"           // Enable MMU and DATA Cache;
        "orr %0, %0, #0x1000\n\t"           // Enable Instruction Cache;
        "orr %0, %0, #0x0078\n\t"           // ARM926EJ-S CP15 c1 SBO bits [6:3]
        "mcr p15, 0, %0, c1, c0, 0\n\t"     // Write back to c1;
        "nop\n\t"
        "nop\n\t"
        : "=&r"(c1)
        :
        : "memory"
    );
}

static inline void SetMPTELoc(uint32_t mpte, uint32_t seg)
{
    VM_INFO("mv mpte %d to seg %d\n", mpte, seg);
    reg::DIGCTL_MPTEn_LOC::B(mpte).LOC = seg;
    
}

static inline uint32_t GetMPTELoc(uint32_t mpte)
{
    return reg::DIGCTL_MPTEn_LOC::B(mpte).LOC;
}

static inline void SetL1PTE(uint32_t pte, uint32_t interpret, uint32_t targetAddr, uint32_t domain, 
    uint32_t AP, bool cache, bool buffer)
{
    
#if USE_HARDWARE_DFLPT
    int i = 0;
    bool add = false;
    if((pte != 0x800) && (pte))
    {
        VM_INFO("ADD L1PTE:%08x\n", pte);
        for(i = 0; i < MAX_SEG_SUPPORTED; i++)
        {
            if((MPTE_Table[i].seg == 0xFFFFFFFFUL) || (MPTE_Table[i].seg == pte))
            {
                MPTE_Table[i].seg = pte;
                add = true;
                break;
            }
        }
        if(add)
        {
            SetMPTELoc(HW_MPTE_Ptr, pte);
            INC_HW_MPTE_Ptr();
        }
    }
#endif

    volatile uint32_t *PTE_LOC = (uint32_t *)L1PTE;
    PTE_LOC[pte] = 0;
    switch (interpret)
    {
    case L1PTE_INTERPRET_INVALID:
        PTE_LOC[pte] = 0;
        break;
    case L1PTE_INTERPRET_COARSE:
        PTE_LOC[pte] |= L1PTE_INTERPRET_COARSE;
        PTE_LOC[pte] |= targetAddr & 0xFFFFFC00;
        PTE_LOC[pte] |= (domain & 0xF) << 5;
        PTE_LOC[pte] |= 1 << 4;
        break;
    case L1PTE_INTERPRET_SECTION:
        PTE_LOC[pte] |= L1PTE_INTERPRET_SECTION;
        PTE_LOC[pte] |= targetAddr & 0xFFF00000;
        PTE_LOC[pte] |= (AP & 0x3) << 10 ;
        PTE_LOC[pte] |= (domain & 0xF) << 5;
        PTE_LOC[pte] |= 1 << 4;
        if(cache)
            PTE_LOC[pte] |= (1) << 3;
        if(buffer)
            PTE_LOC[pte] |= (1) << 2;
        break;
    case L1PTE_INTERPRET_FINE:
        PTE_LOC[pte] |= L1PTE_INTERPRET_FINE;
        PTE_LOC[pte] |= targetAddr & 0xFFFFF000;
        PTE_LOC[pte] |= (domain & 0xF) << 5;
        PTE_LOC[pte] |= 1 << 4;
        break;
    default:
        INFO("ERROR: Unexpected L1 Interpret:%u\n", interpret);
        break;
    }

#if USE_HARDWARE_DFLPT
    if(add){
        MPTE_Table[i].val = PTE_LOC[pte];
    }
#endif

    VM_INFO("WR PTE,:seg:%d, %08x\n",pte, PTE_LOC[pte]);
}

void mmu_dumpMapInfo()
{
    uint32_t *L1PTE = (uint32_t *)DFLPT_BASE;
    for(int i = 0; i < L1PTE_NUM; i++)
    {
        if(L1PTE[i] != 0){
            switch (GetPTEMapType(L1PTE[i]))
            {
            case L1PTE_INTERPRET_SECTION:
                INFO("L1PTE:  VirtAddr:%08x ~ %08x  MapTo  %08x ~ %08x\n",
                    i*SEG_SIZE,(i+1)*SEG_SIZE - 1, 
                    (L1PTE[i] & 0xFFF00000), (L1PTE[i] & 0xFFF00000) | (SEG_SIZE - 1));
                    
                break;
            case L1PTE_INTERPRET_COARSE:
            {
                INFO("L1PTE:  Seg %d(%08x) Reference L2 Table:%08x:\n",
                    i, i*SEG_SIZE, (L1PTE[i] & ~0x3FF));

                    uint32_t *L2PTE = ((uint32_t *)(L1PTE[i] & ~0x3FF));
                    for(int j=0; j<256; j++){
                        if(L2PTE[j] != 0){
                            INFO("\tL2PTE:  VirtAddr:%08x ~ %08x MapTo %08x ~ %08x, AP:%x, buffer:%u, cache:%u, VAL:%08x\n",
                                i*SEG_SIZE + j*4096u, i*SEG_SIZE + (j+1)*4096u - 1,
                                (L2PTE[j] & 0xFFFFF000), (L2PTE[j] & 0xFFFFF000) | (4096u - 1),
                                (L2PTE[j] >> 4) & 0xFF,
                                (L2PTE[j] >> 2) & 1,
                                (L2PTE[j] >> 3) & 1,
                                L2PTE[j]
                            );
                        }

                    }
                break;
            }
            default:
                break;
            }
        }
    }
}

#if USE_HARDWARE_DFLPT
static __attribute__((noinline)) uint32_t *mmu_resolve_l2pte_slow(uint32_t seg, bool *dflpt_rotated)
{
    uint32_t *L1PTE_ptr = (uint32_t *)DFLPT_BASE;
    bool found = false;
    for (int i = 1; i < 8; i++)
    {
        if (GetMPTELoc(i) == seg)
        {
            found = true;
            break;
        }
    }
    if (!found)
    {
        for (int i = 0; i < MAX_SEG_SUPPORTED; i++)
        {
            if (MPTE_Table[i].seg == seg)
            {
                SetMPTELoc(HW_MPTE_Ptr, seg);
                INC_HW_MPTE_Ptr();
                L1PTE_ptr[seg] = MPTE_Table[i].val;
                *dflpt_rotated = true;
                break;
            }
        }
    }
    return (uint32_t *)(L1PTE_ptr[seg] & ~0x3FFu);
}
#endif

[[gnu::always_inline]] static inline uint32_t *mmu_resolve_l2pte(uint32_t seg, bool *dflpt_rotated)
{
    *dflpt_rotated = false;

#if USE_HARDWARE_DFLPT
#if (VM_ROM_NUM_SEG + VM_RAM_NUM_SEG + VM_SYS_ROM_NUM_SEG) <= 7
    // All VM ROM + VM RAM segments permanently occupy HW MPTE slots 1..7,
    // so resolve L2 tables in O(1) without polling DIGCTL_MPTEn_LOC MMIO.
    const uint32_t rom_seg0 = VADDR_TO_L1SEGn(VM_ROM_BASE);
    if (seg >= rom_seg0 && seg < (rom_seg0 + VM_ROM_NUM_SEG)) {
        return reinterpret_cast<uint32_t *>(SEGn_L2TAB_BASE(seg - rom_seg0));
    }
    const uint32_t ram_seg0 = VADDR_TO_L1SEGn(VM_RAM_BASE);
    if (seg >= ram_seg0 && seg < (ram_seg0 + VM_RAM_NUM_SEG)) {
        return reinterpret_cast<uint32_t *>(SEGn_L2TAB_BASE(VM_ROM_NUM_SEG + (seg - ram_seg0)));
    }
#endif
    return mmu_resolve_l2pte_slow(seg, dflpt_rotated);
#else
    uint32_t *L1PTE_ptr = (uint32_t *)DFLPT_BASE;
    return (uint32_t *)(L1PTE_ptr[seg] & ~0x3FFu);
#endif
}

void mmu_unmap_all_vm(void)
{
#if USE_TINY_PAGE && USE_HARDWARE_DFLPT
    memset(L2PTE_BLOCK, 0, sizeof(L2PTE_BLOCK));
#else
    memset(L2PTE, 0, sizeof(L2PTE));
#endif
    mmu_drain_buffer();
    mmu_invalidate_tlb();
}

void mmu_unmap_page(uint32_t vaddr)
{
    uint32_t seg = vaddr >> 20;
    if (seg == 0)
    {
        INFO("Can not ummap seg 0!\n");
        return;
    }

    bool dflpt_rotated = false;
    uint32_t *l2 = mmu_resolve_l2pte(seg, &dflpt_rotated);

#if USE_TINY_PAGE
    l2[(vaddr >> 10) & 0x3FF] = 0;
#else
    l2[(vaddr >> 12) & 0xFF] = 0;
#endif

    if (dflpt_rotated) {
        mmu_invalidate_tlb();
    } else {
        mmu_invalidate_tlb_mva(vaddr);
    }
}

void mmu_unmap_page_pair(uint32_t vaddr)
{
    uint32_t seg = vaddr >> 20;
    if (seg == 0)
    {
        INFO("Can not ummap seg 0!\n");
        return;
    }

    bool dflpt_rotated = false;
    uint32_t *l2 = mmu_resolve_l2pte(seg, &dflpt_rotated);

#if USE_TINY_PAGE
    uint32_t idx = (vaddr >> 10) & 0x3FEu;
    l2[idx] = 0;
    l2[idx + 1] = 0;
#else
    l2[(vaddr >> 12) & 0xFF] = 0;
#endif

    if (dflpt_rotated) {
        mmu_invalidate_tlb();
    } else {
        mmu_invalidate_tlb_mva(vaddr);
#if USE_TINY_PAGE
        mmu_invalidate_tlb_mva(vaddr + 1024u);
#endif
    }
}

void mmu_map_page(uint32_t vaddr, uint32_t paddr,
    uint32_t AP, bool cache, bool buffer)
{
    uint32_t seg = vaddr >> 20;

    if (seg == 0)
    {
        INFO("Can not remap seg 0!\n");
        return;
    }

    bool dflpt_rotated = false;
    uint32_t *l2 = mmu_resolve_l2pte(seg, &dflpt_rotated);

    uint32_t val = 0;

#if USE_TINY_PAGE
    val  = (paddr & (~0x3FFu));
    val |= (AP & 0x3u) << 4;
    val |= (((int)cache & 1) << 3);
    val |= (((int)buffer & 1) << 2);
    val |= 3u;
    l2[(vaddr >> 10) & 0x3FF] = val;
#else
    val  = (paddr & (~0xFFFu));
    val |= (AP & 0x3u) << 4;
    val |= (AP & 0x3u) << 6;
    val |= (AP & 0x3u) << 8;
    val |= (AP & 0x3u) << 10;

    val |= ((cache & 1) << 3);
    val |= ((buffer & 1) << 2);
    val |= 2u;

    l2[(vaddr >> 12) & 0xFF] = val;
#endif
    VM_INFO("map page L2PTE:VAL:%08x\n", val);

    if (dflpt_rotated) {
        mmu_invalidate_tlb();
    } else {
        mmu_invalidate_tlb_mva(vaddr);
    }
}

void mmu_map_page_pair(uint32_t vaddr, uint32_t paddr,
    uint32_t AP, bool cache, bool buffer)
{
    uint32_t seg = vaddr >> 20;

    if (seg == 0)
    {
        INFO("Can not remap seg 0!\n");
        return;
    }

    bool dflpt_rotated = false;
    uint32_t *l2 = mmu_resolve_l2pte(seg, &dflpt_rotated);

#if USE_TINY_PAGE
    uint32_t flags = ((AP & 0x3u) << 4) |
                     (((uint32_t)(cache ? 1 : 0)) << 3) |
                     (((uint32_t)(buffer ? 1 : 0)) << 2) |
                     3u;
    uint32_t idx = (vaddr >> 10) & 0x3FEu;
    uint32_t pbase = paddr & ~0x3FFu;
    l2[idx]     = pbase | flags;
    l2[idx + 1] = (pbase + 1024u) | flags;
#else
    uint32_t val = (paddr & ~0xFFFu) |
                   ((AP & 0x3u) << 4) | ((AP & 0x3u) << 6) |
                   ((AP & 0x3u) << 8) | ((AP & 0x3u) << 10) |
                   (((uint32_t)(cache ? 1 : 0)) << 3) |
                   (((uint32_t)(buffer ? 1 : 0)) << 2) |
                   2u;
    l2[(vaddr >> 12) & 0xFF] = val;
#endif

    if (dflpt_rotated) {
        mmu_invalidate_tlb();
    } else {
        mmu_invalidate_tlb_mva(vaddr);
#if USE_TINY_PAGE
        mmu_invalidate_tlb_mva(vaddr + 1024u);
#endif
    }
}

void dump_MPTE()
{
    for(int i = 0; i < 8; i++)
    {
        printf("MPTE %d, at seg:%u\n", i, GetMPTELoc(i));
    }
}


#if USE_HARDWARE_DFLPT
void dump_DFLPT_rec()
{
    for(int j = 0; j < MAX_SEG_SUPPORTED; j++)
    {
        printf("ind:%d, seg:%d, val:%08x\n", j, MPTE_Table[j].seg, MPTE_Table[j].val);
    }
}

int reload_DFLPT_seg(uint32_t vseg)
{
    for(int i = 1; i <8; i++)
    {
        if(vseg == GetMPTELoc(i))
        {
            return 1;
        }
    }
    for(int j = 0; j < MAX_SEG_SUPPORTED; j++)
    {
        if(MPTE_Table[j].seg == vseg)
        {
            SetMPTELoc(HW_MPTE_Ptr, vseg);
            INC_HW_MPTE_Ptr();
            L1PTE[vseg] = MPTE_Table[j].val;
            mmu_invalidate_tlb();
            return 2;
        }
    }
    return 0;
}

#endif

bool mmu_is_user_range_mapped(uint32_t addr, uint32_t len, bool need_write)
{
    if ((len == 0u) || (addr < static_cast<uint32_t>(MEMORY_SIZE))) {
        return false;
    }

    uint32_t end = addr + (len - 1u);
    if (end < addr) {
        return false;
    }

    uint32_t cur = addr;
    for (;;) {
        uint32_t seg = VADDR_TO_L1SEGn(cur);
        if ((seg == 0u) || (seg >= 2048u)) {
            return false;
        }

#if USE_HARDWARE_DFLPT
        bool loaded = false;
        for (int slot = 1; slot < 8; slot++) {
            if (GetMPTELoc(slot) == seg) {
                loaded = true;
                break;
            }
        }
        if (!loaded) {
            return false;
        }
#else
        if (seg >= L1PTE_NUM) {
            return false;
        }
#endif

        uint32_t l1_val = L1PTE[seg];
        uint32_t l1_type = GetPTEMapType(l1_val);
        uint32_t next;

        if (l1_type == L1PTE_INTERPRET_FINE) {
            const volatile uint32_t *l2 = reinterpret_cast<const volatile uint32_t *>(l1_val & ~0xFFFu);
            if (l2 == nullptr) {
                return false;
            }
            uint32_t pte = l2[(cur >> 10) & 0x3FFu];
            if ((pte & 3u) != 3u) {
                return false;
            }
            if (need_write && (((pte >> 4) & 3u) != AP_SYSRW_USRRW)) {
                return false;
            }
            next = (cur & ~0x3FFu) + 1024u;
        } else if (l1_type == L1PTE_INTERPRET_COARSE) {
            const volatile uint32_t *l2 = reinterpret_cast<const volatile uint32_t *>(l1_val & ~0x3FFu);
            if (l2 == nullptr) {
                return false;
            }
            uint32_t pte = l2[(cur >> 12) & 0xFFu];
            if ((pte & 3u) != 2u) {
                return false;
            }
            if (need_write && (((pte >> 4) & 3u) != AP_SYSRW_USRRW)) {
                return false;
            }
            next = (cur & ~0xFFFu) + 4096u;
        } else {
            return false;
        }

        if ((next <= cur) || (next > end)) {
            break;
        }
        cur = next;
    }

    return true;
}

void mmu_init()
{
    //memset(L2PTE_BLOCK, 0, sizeof(L2PTE_BLOCK));

#if USE_HARDWARE_DFLPT
    SetMPTELoc(0, 0);
    memset(MPTE_Table, 0xFF, sizeof(struct MPTE_Table_t) * MAX_SEG_SUPPORTED);
#else
    memset(L1PTE, 0, sizeof(L1PTE));
#endif

    extern char __dma_start[];
    extern char __dma_end[];
    const uint32_t dma_start = reinterpret_cast<uint32_t>(__dma_start);
    const uint32_t dma_end   = reinterpret_cast<uint32_t>(__dma_end);
    for (uint32_t page = 0u; page < 256u; ++page) {
        const uint32_t paddr = page << 12;
        const bool cached = (paddr < static_cast<uint32_t>(MEMORY_SIZE)) &&
                            ((paddr < dma_start) || (paddr >= dma_end));
        uint32_t desc = paddr |
                        (AP_SYSRW_USROR << 4) | (AP_SYSRW_USROR << 6) |
                        (AP_SYSRW_USROR << 8) | (AP_SYSRW_USROR << 10) |
                        (cached ? ((1u << 3) | (1u << 2)) : 0u) |
                        2u;
        Seg0_L2PTE[page] = desc;
    }
    SetL1PTE(0      , L1PTE_INTERPRET_COARSE , reinterpret_cast<uint32_t>(Seg0_L2PTE), OSLOADER_MEMORY_DOMAIN, AP_SYSRW_USROR, false, false);
    SetL1PTE(0x800  , L1PTE_INTERPRET_SECTION, 0x80000000, HARDWARE_MEMORY_DOMAIN, AP_SYSRW_USRNONE, false, false);
    
    uint32_t j = 0;
    for(int i = 0; i < VM_ROM_NUM_SEG; i++)
    {
        #if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_ROM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
        #else
        SetL1PTE(VADDR_TO_L1SEGn(VM_ROM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
        #endif
    }
    for(int i = 0; i < VM_RAM_NUM_SEG; i++)
    {
        #if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_RAM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
        #else
        SetL1PTE(VADDR_TO_L1SEGn(VM_RAM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
        #endif
    }
    for(int i = 0; i < VM_SYS_ROM_NUM_SEG; i++)
    {
        #if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_SYS_ROM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USRRW, true, true);
        #else
        SetL1PTE(VADDR_TO_L1SEGn(VM_SYS_ROM_BASE + i * SEG_SIZE) ,
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
        #endif
    }

    mmu_SetDomainPermCheck(HARDWARE_MEMORY_DOMAIN, true);
    mmu_SetDomainPermCheck(OSLOADER_MEMORY_DOMAIN, true);
    mmu_SetDomainPermCheck(VM_RAM_DOMAIN, true);
    mmu_SetDomainPermCheck(VM_ROM_DOMAIN, true);

    mmu_set_rs(2);

    //mmu_dumpMapInfo();

    mmu_enable(DFLPT_BASE);

#if USE_TINY_PAGE && USE_HARDWARE_DFLPT
    VM_INFO("L2 PTE Size:%d\n", sizeof(L2PTE_BLOCK));
#else
    VM_INFO("L2 PTE Size:%d\n", sizeof(L2PTE));
#endif

#if USE_HARDWARE_DFLPT
    dump_DFLPT_rec();
    dump_MPTE();
#endif

}

