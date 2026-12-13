/* Tests normal, flipped and affine OBJ mosaic and OBJ-window coverage.
 * Synthetic tile rows use distinct colors; captured pixels verify screen-
 * aligned blocks, transparent texels, vertical repetition and the enable bit. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/ppu/sprites.c"
io_reg disp_cnt, v_count, mosaic;
static uint8_t attrs[1024], tiles[0x18000];
uint8_t *oam = attrs, *vram = tiles;
static unsigned colors[240];
static bool coverage[240];
uint16_t ppu_palette_color(uint16_t index) { return index; }
void ppu_submit_pixel(int x, ppu_pixel_t p) { colors[x] = p.color; }
void ppu_mark_obj_window(int x) { coverage[x] = true; }
static void attr(unsigned at, uint16_t value) { oam[at] = value; oam[at + 1] = value >> 8; }
static void draw(void) { memset(colors, 0, sizeof(colors)); render_obj(0); }
int main(void) {
    for (unsigned i = 0; i < 128; i++) attr(i * 8, 1 << 9);
    disp_cnt.w = OBJ_ENB; mosaic.w = (1 << 8) | (1 << 12);
    attr(0, 1 << 12); attr(2, 1); // Sprite begins halfway through a block.
    vram[0x10000] = 0x21; vram[0x10001] = 0x43;
    vram[0x10004] = 0x65;
    draw(); assert(colors[1] == 257 && colors[2] == 258 && colors[3] == 258);
    v_count.w = 1; draw(); assert(colors[2] == 258);
    attr(0, 0); draw(); assert(colors[1] == 261); // Mosaic disabled.
    v_count.w = 0; attr(0, 1 << 12); attr(2, 1 << 12);
    vram[0x10002] = 0x65; vram[0x10003] = 0x87;
    draw(); assert(colors[0] == 264 && colors[1] == 264 && colors[2] == 262);
    attr(0, (1 << 12) | (1 << 8)); attr(2, 0);
    attr(6, 256); attr(14, 0); attr(22, 0); attr(30, 256);
    draw(); assert(colors[0] == 257 && colors[1] == 257 && colors[2] == 259);
    attr(0, (1 << 12) | (2 << 10));
    disp_cnt.w |= 1 << 15; vram[0x10000] = 0x10;
    memset(coverage, 0, sizeof(coverage)); render_obj_window();
    assert(!coverage[0] && !coverage[1] && coverage[2] && coverage[3]);
    puts("OBJ mosaic tests passed");
}
