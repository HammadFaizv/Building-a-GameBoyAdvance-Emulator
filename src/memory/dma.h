#ifndef GBA_MEMORY_DMA_H
#define GBA_MEMORY_DMA_H

/*
 * DMA channels 0-3: memory-to-memory/memory-to-I/O transfers triggered by CPU writes to the DMA control registers or by PPU/timer/FIFO events.
 *
 * dma.c, dma.h
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Reset all DMA channel state.
void dma_init(void);

//Run any DMA channels armed for the given trigger (e.g. HBlank/VBlank/FIFO).
void dma_transfer(uint8_t trigger_condition);

//Handle a write to a DMA channel's control register, possibly arming an immediate transfer.
void dma_write_control(uint8_t channel, uint16_t value);

#endif
