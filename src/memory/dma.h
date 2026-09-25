#ifndef ARM_DMA_H
#define ARM_DMA_H

/*
 * DMA channels 0-3: memory-to-memory/memory-to-I/O transfers triggered by CPU writes to the DMA control registers or by PPU/timer/FIFO events.
 *
 */

#include <stdlib.h>
#include <stdint.h>

#define DMA_REP  (1 <<  9)
#define DMA_32   (1 << 10)
#define DMA_IRQ  (1 << 14)
#define DMA_ENB  (1 << 15)

typedef enum {
    IMMEDIATELY = 0,
    VBLANK      = 1,
    HBLANK      = 2,
    SPECIAL     = 3
} dma_timing_e;

extern uint32_t dma_src_addr[4];
extern uint32_t dma_dst_addr[4];

extern uint32_t dma_count[4];

void dma_transfer(dma_timing_e timing);
void dma_transfer_fifo(uint8_t ch);

#endif
