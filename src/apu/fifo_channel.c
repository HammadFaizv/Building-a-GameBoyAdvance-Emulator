#include "fifo_channel.h"

// Direct Sound FIFO A/B: 32-byte FIFOs fed by DMA and drained on timer overflow for PCM playback.
//
// sound.c (fifo_a_ and fifo_b_ handling)

void fifo_channel_push(uint8_t channel, int32_t value) {
    //TODO: implement
}

void fifo_channel_load(uint8_t channel) {
    //TODO: implement
}

int8_t fifo_channel_sample(uint8_t channel) {
    //TODO: implement
    return 0;
}
