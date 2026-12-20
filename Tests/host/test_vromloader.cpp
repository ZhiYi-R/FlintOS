#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#include "../../Ports/hp39gii/runtime/VROMLoader.cpp"

static FIL *last_file;
static uint32_t last_seek;
static uintptr_t last_read_address;

void *pvPortMalloc(size_t size) {
    return std::malloc(size);
}

void vPortFree(void *pointer) {
    std::free(pointer);
}

FRESULT f_lseek(FIL *file, uint32_t offset) {
    last_file = file;
    last_seek = offset;
    return FR_OK;
}

FRESULT f_read(FIL *file, void *buffer, UINT bytes_to_read, UINT *bytes_read) {
    last_file = file;
    last_read_address = reinterpret_cast<uintptr_t>(buffer);
    *bytes_read = bytes_to_read;
    return FR_OK;
}

bool g_system_in_emulator = false;

static void reset_maps() {
    while (vmmap_list != nullptr) {
        VROMMapInfo_t *next = vmmap_list->next;
        vPortFree(vmmap_list);
        vmmap_list = next;
    }
}

static void test_map_overlap_and_delete() {
    FIL file{};
    assert(VROMLoaderCreateFileMap(&file, 0, 0x1000, 0x100) == 0);
    assert(VROMLoaderCreateFileMap(&file, 0, 0x2000, 0x100) == 0);
    assert(VROMLoaderCreateFileMap(&file, 0, 0x3000, 0x100) == 0);
    assert(VROMLoaderCreateFileMap(&file, 0, 0x3080, 0x100) == -1);

    assert(VROMLoaderDeleteMap(0x2000) == 0);
    assert(findMappedMap(0x1000) != nullptr);
    assert(findMappedMap(0x2000) == nullptr);
    assert(findMappedMap(0x3000) != nullptr);
    reset_maps();
}

static void test_emulator_load_and_page_fault_bounds() {
    FIL file{};
    constexpr uint32_t memory_address = 0x10000000u;
    g_system_in_emulator = true;
    assert(VROMLoaderCreateFileMap(&file, 0x40, memory_address,
                                   2 * MEM_PAGE_SIZE) == 0);
    assert(last_file == &file);
    assert(last_read_address == memory_address);
    assert(last_seek == 0);

    assert(VROMIRQLoad(memory_address) == 0);
    assert(last_seek == 0x40);
    assert(VROMIRQLoad(memory_address + MEM_PAGE_SIZE) == 0);
    assert(last_seek == 0x40 + MEM_PAGE_SIZE);
    // Unaligned fault inside the 2nd mapped page aligns down to page_base
    assert(VROMIRQLoad(memory_address + MEM_PAGE_SIZE + 1) == 0);
    assert(last_seek == 0x40 + MEM_PAGE_SIZE);
    assert(last_read_address == memory_address + MEM_PAGE_SIZE);
    // Fault outside the mapped region fails
    assert(VROMIRQLoad(memory_address + 2 * MEM_PAGE_SIZE) == -1);
    assert(VROMIRQLoad(memory_address - 1) == -1);

    reset_maps();
    g_system_in_emulator = false;
}

int main() {
    test_map_overlap_and_delete();
    test_emulator_load_and_page_fault_bounds();
}
