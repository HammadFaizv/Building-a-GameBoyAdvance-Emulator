#ifndef GBA_PPU_PPU_H
#define GBA_PPU_PPU_H

/*
 * PPU scanline scheduler: advances the CPU one scanline at a time, generates HBlank/VBlank/VCount IRQs and DMA triggers, and presents the finished frame.
 *
 * video.c (run_frame, vblank_start, hblank_start, vcount_match)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Allocate PPU-side framebuffer resources.
void ppu_init(void);

//Release PPU-side framebuffer resources.
void ppu_uninit(void);

//Run one full 228-scanline frame, interleaving CPU execution with rendering and blanking events.
void ppu_run_frame(void);

#endif
