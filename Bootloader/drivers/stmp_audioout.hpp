/**
 * @file Bootloader/drivers/stmp_audioout.hpp
 * @brief Audio output driver (enabled when ENABLE_AUIDIOOUT is defined).
 */
#pragma once

#ifdef ENABLE_AUIDIOOUT

#include <stdint.h>

struct apb_dma_command_t
{
    struct apb_dma_command_t *next;
    uint32_t cmd;
    void *buffer;
    /* PIO words follow */
} __attribute__((packed));

struct pcm_dma_command_t
{
    struct apb_dma_command_t dma;
    /* padded to next multiple of cache line size (32 bytes) */
    uint32_t pad[5];
} __attribute__((packed));

// DAC completion IRQ (interrupt_up.cpp) and SWI audio fast path (vectors.cpp).
extern "C" {
void portDAC_IRQ(uint32_t IRQn);
bool is_pcm_buffer_idle();
void pcm_buffer_load(void *pcmdat);
}

class AudioOut {
public:
    static void init();

private:
    static inline uint32_t pcm_buffer1[4096] __attribute__((aligned(4)));
    static inline uint32_t pcm_buffer2[4096] __attribute__((aligned(4)));
    static inline pcm_dma_command_t dac_dma;

    // Group co-accessed state into one aggregate for base+offset addressing.
    struct SharedState {
        volatile bool  pcm_buffer_1_fin;
        volatile bool  pcm_buffer_2_fin;
        volatile bool  pcm_playing;
        volatile void *cur_pcm_buffer;
    };
    static inline SharedState st{ true, true, false, nullptr };

    static void pcm_dma_load();

    friend void ::portDAC_IRQ(uint32_t);
    friend bool ::is_pcm_buffer_idle();
    friend void ::pcm_buffer_load(void *);
};

#endif // ENABLE_AUIDIOOUT
