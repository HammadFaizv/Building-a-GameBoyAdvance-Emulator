/* Tests BG2 affine sampling in bitmap modes 3/4/5, page selection,
 * transparent bounds/index zero, reference stepping and mosaic. Supplies
 * synthetic VRAM/registers and captures submitted pixels without SDL. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/ppu/background.c"

io_reg disp_cnt, v_count, mosaic;
bg_t bg[4];
io_reg bg_pa[4], bg_pb[4], bg_pc[4], bg_pd[4];
io_reg bg_refxi[4], bg_refyi[4];
static uint8_t ram[0x18000];
uint8_t *vram = ram;
static uint16_t colors[SCREEN_WIDTH];
static bool visible[SCREEN_WIDTH];
uint16_t ppu_palette_color(uint16_t index) { return index * 3; }
void render_obj(uint8_t p) { (void)p; }
void ppu_submit_pixel(int x, ppu_pixel_t p) { colors[x] = p.color; visible[x] = true; }
static void draw(unsigned mode, int x, int y) {
    memset(visible, 0, sizeof(visible));
    disp_cnt.w = mode | BG2_ENB | (disp_cnt.w & (1 << 4));
    bg_refxi[2].w = (uint32_t)x;
    bg_refyi[2].w = (uint32_t)y;
    render_bg();
}
static void put(unsigned addr, uint16_t value) {
    vram[addr] = value; vram[addr + 1] = value >> 8;
}
int main(void) {
    bg_pa[2].w = bg_pd[2].w = 256;
    put(0, 31); put(2, 0x7c00); put(240 * 2, 0x3e0);
    draw(3, 0, 0);
    assert(colors[0] == 31 && colors[1] == 0x7c00);
    assert(bg_refyi[2].w == 256);
    draw(3, 256, 0); assert(colors[0] == 0x7c00);
    bg_pa[2].w = 512;
    put(4, 123); draw(3, 0, 0); assert(colors[1] == 123);
    bg_pa[2].w = 0; bg_pc[2].w = 256;
    draw(3, 0, 0); assert(colors[1] == 0x3e0); // Rotation.
    bg_pc[2].w = 0; bg_pa[2].w = 256;
    bg[2].ctrl.w = 1 << 13; // Overflow never wraps bitmap modes.
    draw(3, -256, 0); assert(!visible[0] && colors[1] == 31);
    draw(3, 240 * 256, 0); assert(!visible[0]);
    draw(3, 0, 160 * 256); assert(!visible[0]);
    bg[2].ctrl.w = 0;
    disp_cnt.w = 1 << 4; vram[0xa000] = 7; vram[0xa001] = 0;
    draw(4, 0, 0); assert(colors[0] == 21 && !visible[1]);
    put(0xa000, 0x1234); draw(5, 0, 0);
    assert(colors[0] == 0x1234 && !visible[160]);
    draw(5, 0, 128 * 256); assert(!visible[0]);
    disp_cnt.w = 0; bg[2].ctrl.w = 1 << 6;
    mosaic.w = 1 | (1 << 4); v_count.w = 1;
    bg_pb[2].w = 256;
    draw(3, 256, 256);
    assert(colors[0] == 31 && colors[1] == 31);
    assert(bg_refxi[2].w == 512 && bg_refyi[2].w == 512);
    puts("Bitmap affine tests passed");
}
