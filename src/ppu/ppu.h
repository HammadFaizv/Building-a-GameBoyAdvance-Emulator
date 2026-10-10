#ifndef GBA_PPU_PPU_H
#define GBA_PPU_PPU_H

/*
 * PPU scanline scheduler: advances the CPU one scanline at a time, generates HBlank/VBlank/VCount IRQs and DMA triggers, and presents the finished frame.
 *
 */

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    LAYER_BG0 = 0,
    LAYER_BG1 = 1,
    LAYER_BG2 = 2,
    LAYER_BG3 = 3,
    LAYER_OBJ = 4,
    LAYER_BACKDROP = 5
} ppu_layer_t;

typedef struct {
    uint16_t color;      // BGR555
    uint8_t layer;
    uint8_t priority;
    bool transparent;
    bool semi_transparent;
} ppu_pixel_t;

// Renderers submit native 15-bit colors; composition happens once per line.
uint16_t ppu_palette_color(uint16_t index);
void ppu_mark_obj_window(int x);
void ppu_submit_pixel(int x, ppu_pixel_t pixel);

extern void *picture_screen;
//Run one full 228-scanline frame, interleaving CPU execution with rendering and blanking events.
void run_frame(void);

#endif
