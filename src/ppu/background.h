#ifndef GBA_PPU_BACKGROUND_H
#define GBA_PPU_BACKGROUND_H

/*
 * Background layer rendering: text-mode tile maps, affine (rotation and scaling) backgrounds, and the mode 3/4/5 bitmap layers.
 *
 * video.c (render_bg and mode 3/4 bitmap paths)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Render all enabled tile-mode background layers at the given priority for one scanline.
void bg_render_line(uint8_t priority, uint16_t line);

//Render a mode 3/4/5 bitmap background for one scanline.
void bg_render_bitmap_line(uint16_t line);

#endif
