#include "dma.h"

// DMA channels 0-3: memory-to-memory/memory-to-I/O transfers triggered by CPU writes to the DMA control registers or by PPU/timer/FIFO events.
//
// dma.c, dma.h

void dma_init(void) {
    //TODO: implement
}

void dma_transfer(uint8_t trigger_condition) {
    //TODO: implement
}

void dma_write_control(uint8_t channel, uint16_t value) {
    //TODO: implement
}
