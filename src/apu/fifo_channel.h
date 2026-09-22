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
#include <stdbool.h>

//Push a 32-bit word (4 samples) from a DMA transfer into FIFO A or B.
void fifo_channel_push(uint8_t channel, int32_t value);

//Pop the next sample from the FIFO on timer overflow.
void fifo_channel_load(uint8_t channel);

//Return the channel's current output sample.
int8_t fifo_channel_sample(uint8_t channel);

#endif
