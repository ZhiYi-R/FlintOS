/**
 * @file Tests/memtest.cpp
 * @brief Simple heap block write/verify memory test.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALLOCATE_BLOCK_SIZE (32768)
#define MAX_BLOCK           (32)

static uint32_t _randSeed = 1;

static void testRandSetSeed(uint32_t seed) {
    _randSeed = seed;
}

static uint32_t testRand(void) {
    return (_randSeed++) & 0xF8U;
}

static int blkTestWrite(void *adr) {
    uint8_t *bytes = static_cast<uint8_t *>(adr);
    testRandSetSeed(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(adr)));
    for (int i = 0; i < ALLOCATE_BLOCK_SIZE; i++) {
        bytes[i] = static_cast<uint8_t>(testRand());
    }
    return 0;
}

static void *blkCheck(void *adr) {
    uint8_t *bytes = static_cast<uint8_t *>(adr);
    testRandSetSeed(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(adr)));
    for (int i = 0; i < ALLOCATE_BLOCK_SIZE; i++) {
        uint8_t tst_val = static_cast<uint8_t>(testRand());
        if (bytes[i] != tst_val) {
            printf("ERROR Detected at: %8s, %02x == %02x\n",
                   reinterpret_cast<const char *>(&bytes[i]), tst_val, bytes[i]);
            return &bytes[i];
        }
    }
    return nullptr;
}

void memtest(uint32_t testSize) {
    void *addr[MAX_BLOCK];

    uint32_t blks = testSize / ALLOCATE_BLOCK_SIZE;
    if (blks == 0) {
        blks++;
    }

    for (uint32_t i = 0; i < blks; i++) {
        addr[i] = malloc(ALLOCATE_BLOCK_SIZE);
        if (addr[i] == nullptr) {
            printf("Failed to allocate mem block:%lu\n", static_cast<unsigned long>(i));
            for (uint32_t j = i; j > 0; j--) {
                free(addr[j - 1]);
            }
            return;
        }
    }

    for (uint32_t i = 0; i < blks; i++) {
        blkTestWrite(addr[i]);
    }

    for (uint32_t i = 0; i < blks; i++) {
        if (blkCheck(addr[i]) != nullptr) {
            break;
        }
    }

    for (uint32_t i = 0; i < blks; i++) {
        free(addr[i]);
    }

    printf("MEMTEST FINISH.\n");
}
