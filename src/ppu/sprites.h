#ifndef GBA_PPU_SPRITES_H
#define GBA_PPU_SPRITES_H

/*
 * OBJ (sprite) rendering from OAM: regular and affine (rotation/scaling) sprites, tile/bitmap pixel fetch, and per-priority compositing.
 *
 */

#include <stdint.h>
#include <stdbool.h>

//Render all visible OAM sprites at the given priority for one scanline.
void render_obj(uint8_t px_priority);
// Mark nontransparent OBJ-window texels before normal layer composition.
void render_obj_window(void);

#endif
