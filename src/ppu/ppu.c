#include "ppu.h"
#include "../debug/debugger.h"

// PPU scanline scheduler: advances the CPU one scanline at a time, generates HBlank/VBlank/VCount IRQs and DMA triggers, and presents the finished frame.
//
// video.c (run_frame, vblank_start, hblank_start, vcount_match)

void ppu_init(void) {
    //TODO: implement
}

void ppu_uninit(void) {
    //TODO: implement
}

void ppu_run_frame(void) {
    //TODO: implement. At the start of each scanline: if (dbg_enabled) dbg_on_scanline(line);
    //      at the start of its HBlank:               if (dbg_enabled) dbg_on_hblank(line);
}
