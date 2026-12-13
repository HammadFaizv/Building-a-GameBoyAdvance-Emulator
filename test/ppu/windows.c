/* Tests WIN0/WIN1/OBJ-window priority, exclusive and wrapped bounds, layer visibility, effect gating and real OBJ tile coverage. Supplies synthetic registers, OAM and VRAM and checks the resulting scanline pixels. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/ppu/ppu.c"
#include "../../src/ppu/sprites.c"

io_reg disp_cnt, v_count, bld_cnt, bld_alpha, bld_bright, mosaic;
io_reg win_h[2], win_v[2], win_in, win_out;
static uint8_t palette_ram[1024], sprite_ram[1024], video_ram[0x18000];
uint8_t *pram = palette_ram, *oam = sprite_ram, *vram = video_ram;
static uint32_t framebuffer[SCREEN_WIDTH * SCREEN_HEIGHT];

void render_bg(void) {
    for (int x = 0; x < SCREEN_WIDTH; x++) {
        ppu_submit_pixel(x, (ppu_pixel_t){31, LAYER_BG0, 0, false, false});
        ppu_submit_pixel(x, (ppu_pixel_t){31 << 10, LAYER_BG1, 1, false, false});
    }
}

static uint32_t pixel(int x) {
    return framebuffer[v_count.w * SCREEN_WIDTH + x];
}

static void write_oam(unsigned addr, uint16_t value) {
    oam[addr] = value;
    oam[addr + 1] = value >> 8;
}

int main(void) {
    picture_screen = framebuffer;
    for (unsigned i = 0; i < 128; i++) write_oam(i * 8, 1 << 9);
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31)); // No windows: ignore WININ/OUT.

    disp_cnt.w = (1 << 13) | (1 << 14);
    win_h[0].w = (10 << 8) | 20;
    win_h[1].w = (15 << 8) | 25;
    win_v[0].w = win_v[1].w = 1;
    win_in.w = 1 | (2 << 8);
    win_out.w = 0;
    render_line();
    assert(pixel(9) == rgb555_to_pixel(0));
    assert(pixel(10) == rgb555_to_pixel(31));
    assert(pixel(15) == rgb555_to_pixel(31)); // WIN0 wins overlap.
    assert(pixel(20) == rgb555_to_pixel(31 << 10)); // Hidden BG0 reveals BG1.
    assert(pixel(25) == rgb555_to_pixel(0));

    v_count.w = 1;
    render_line();
    assert(pixel(10) == rgb555_to_pixel(0)); // Bottom edge exclusive.
    v_count.w = 0;
    win_h[0].w = (230 << 8) | 10;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31));
    assert(pixel(230) == rgb555_to_pixel(31));
    assert(pixel(10) == rgb555_to_pixel(0));
    assert(!window_axis_contains(10, (10 << 8) | 10));
    assert(window_axis_contains(0, (150 << 8) | 5));

    disp_cnt.w = 1 << 13;
    win_h[0].w = 10;
    win_in.w = 1; // Same layer inside/outside, different effect enable.
    win_out.w = 0x21;
    bld_cnt.w = 1 | (3 << 6);
    bld_bright.w = 16;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31));
    assert(pixel(10) == rgb555_to_pixel(0));

    // Actual OBJ-window tile fetch: first texel opaque, second transparent.
    bld_cnt.w = 0;
    disp_cnt.w = (1 << 12) | (1 << 15);
    win_out.w = 1 | (2 << 8);
    write_oam(0, 2 << 10);
    write_oam(2, 0);
    write_oam(4, 3 << 10); // Coverage ignores sprite priority.
    vram[0x10000] = 1;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31 << 10));
    assert(pixel(1) == rgb555_to_pixel(31));
    assert(objects[0].transparent); // Window sprite contributes no color.

    disp_cnt.w |= 1 << 13;
    win_in.w = 1;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31)); // WIN0 beats OBJ window.
    disp_cnt.w = 1 << 15;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31)); // OBJ global enable required.

    disp_cnt.w = (1 << 12) | (1 << 15);
    write_oam(2, 511); // x=-1: opaque texel at local x=1 lands at screen x=0.
    vram[0x10000] = 0x10;
    render_line();
    assert(pixel(0) == rgb555_to_pixel(31 << 10));
    puts("Window compositor tests passed");
}
