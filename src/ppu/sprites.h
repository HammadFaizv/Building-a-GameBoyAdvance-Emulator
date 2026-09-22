#ifndef GBA_PPU_SPRITES_H
#define GBA_PPU_SPRITES_H

/*
 * OBJ (sprite) rendering from OAM: regular and affine (rotation/scaling) sprites, tile/bitmap pixel fetch, and per-priority compositing.
 *
 * video.c (render_obj)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Render all visible OAM sprites at the given priority for one scanline.
void obj_render_line(uint8_t priority, uint16_t line);

#endif
