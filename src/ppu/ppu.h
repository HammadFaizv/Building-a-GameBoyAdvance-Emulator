#ifndef GBA_PPU_PPU_H
#define GBA_PPU_PPU_H

/*
 * PPU scanline scheduler: advances the CPU one scanline at a time, generates HBlank/VBlank/VCount IRQs and DMA triggers, and presents the finished frame.
 *
 */

#include <stdint.h>
#include <stdbool.h>

extern void *picture_screen;
//Run one full 228-scanline frame, interleaving CPU execution with rendering and blanking events.
void run_frame(void);

#endif
