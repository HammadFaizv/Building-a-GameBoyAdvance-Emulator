#include "fifo_channel.h"

// Direct Sound FIFO A/B: 32-byte FIFOs fed by DMA and drained on timer overflow for PCM playback.
// fifo_a_ and fifo_b_ handling

void fifo_channel_reset(FifoChannel *fifo) {
    fifo->read_index = 0;
    fifo->write_index = 0;
    fifo->size = 0;
    fifo->current_sample = 0;
}

void fifo_channel_push(FifoChannel *fifo, int8_t sample) {
    if (fifo->size >= FIFO_CAPACITY) return; // Drop if full
    
    fifo->buffer[fifo->write_index] = sample;
    fifo->write_index = (fifo->write_index + 1) % FIFO_CAPACITY;
    fifo->size++;
}

void fifo_channel_trigger_dma(FifoChannel *fifo) {
    if (fifo->size > 0) {
        fifo->current_sample = fifo->buffer[fifo->read_index];
        fifo->read_index = (fifo->read_index + 1) % FIFO_CAPACITY;
        fifo->size--;
    }
}

int8_t fifo_channel_get_sample(FifoChannel *fifo) {
    return fifo->current_sample;
}
