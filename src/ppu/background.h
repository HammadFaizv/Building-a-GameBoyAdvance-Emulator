#ifndef GBA_PPU_BACKGROUND_H
#define GBA_PPU_BACKGROUND_H

/*
 * Background layer rendering: text-mode tile maps, affine (rotation and scaling) backgrounds, and the mode 3/4/5 bitmap layers.
 *
*/

#include <stdint.h>
#include <stdbool.h>

void render_bg(void);

#endif
