#ifndef GBA_APU_FIFO_CHANNEL_H
#define GBA_APU_FIFO_CHANNEL_H

/*
 * Direct Sound FIFO A/B: 32-byte FIFOs fed by DMA and drained on timer overflow for PCM playback.
 *
 * sound.c (fifo_a_ and fifo_b_ handling)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>

#define FIFO_CAPACITY 32

typedef struct {
    int8_t buffer[FIFO_CAPACITY];
    uint8_t read_index;
    uint8_t write_index;
    uint8_t size;
    
    int8_t current_sample;
} FifoChannel;

void fifo_channel_reset(FifoChannel *fifo);
void fifo_channel_push(FifoChannel *fifo, int8_t sample);
void fifo_channel_trigger_dma(FifoChannel *fifo); // Pops sample on timer overflow
int8_t fifo_channel_get_sample(FifoChannel *fifo);

#endif
