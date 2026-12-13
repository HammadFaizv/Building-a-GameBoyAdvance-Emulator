/* Tests RGB555 alpha coefficients/clamping, target selection, sprite/backdrop blending, window effect gating and forced blank. Injects synthetic layer pixels into the real compositor and checks exact framebuffer colors. */
#include <assert.h>
#include <stdio.h>
#include "../../src/ppu/ppu.c"

io_reg disp_cnt, v_count, bld_cnt, bld_alpha, bld_bright;
io_reg win_h[2], win_v[2], win_in, win_out;
uint8_t palette_ram[1024];
uint8_t *pram = palette_ram;
static uint32_t framebuffer[SCREEN_WIDTH];
static ppu_pixel_t scene[4];
static unsigned scene_count;

void render_bg(void) {
    for (unsigned i = 0; i < scene_count; i++) ppu_submit_pixel(0, scene[i]);
}
void render_obj(uint8_t priority) { (void)priority; }
void render_obj_window(void) {}

static uint32_t render(void) {
    picture_screen = framebuffer;
    render_line();
    return framebuffer[0];
}

int main(void) {
    bld_alpha.w = 8 | (8 << 8);
    assert(alpha_blend(31, 31 << 10) == (15 | (15 << 10)));
    bld_alpha.w = 31 | (31 << 8);
    assert(alpha_blend(0x7fff, 0x7fff) == 0x7fff);
    bld_alpha.w = 0;
    assert(alpha_blend(0x7fff, 0x7fff) == 0);
    bld_alpha.w = 16;
    assert(alpha_blend(0x1234, 0x7fff) == 0x1234);

    scene[0] = (ppu_pixel_t){31, LAYER_BG0, 0, false, false};
    scene[1] = (ppu_pixel_t){31 << 10, LAYER_BG1, 1, false, false};
    scene_count = 2;
    bld_alpha.w = 8 | (8 << 8);
    bld_cnt.w = (1 << LAYER_BG0) | (1 << 6) | (1 << (8 + LAYER_BG1));
    assert(render() == rgb555_to_pixel(15 | (15 << 10)));
    bld_cnt.w &= ~(1 << LAYER_BG0);
    assert(render() == rgb555_to_pixel(31));

    // An intervening non-target must block blending with a deeper target.
    scene[2] = (ppu_pixel_t){31 << 5, LAYER_BG2, 2, false, false};
    scene_count = 3;
    bld_cnt.w = (1 << LAYER_BG0) | (1 << 6) | (1 << (8 + LAYER_BG2));
    assert(render() == rgb555_to_pixel(31));

    // Semi-transparent OBJ overrides effect mode and first-target selection.
    scene[0] = (ppu_pixel_t){31, LAYER_OBJ, 0, false, true};
    scene_count = 2;
    bld_cnt.w = 1 << (8 + LAYER_BG1);
    assert(render() == rgb555_to_pixel(15 | (15 << 10)));
    // A hidden OBJ is never a blend source, even if OBJ is a second target.
    scene[2] = (ppu_pixel_t){31 << 5, LAYER_OBJ, 1, false, false};
    scene_count = 3;
    bld_cnt.w = 1 << (8 + LAYER_OBJ);
    assert(render() == rgb555_to_pixel(31));

    // Backdrop can be the second target.
    scene_count = 1;
    palette_ram[1] = 0x7c;
    bld_cnt.w = 1 << (8 + LAYER_BACKDROP);
    assert(render() == rgb555_to_pixel(15 | (15 << 10)));
    // Window effect masks also gate semi-transparent OBJ blending.
    disp_cnt.w = 1 << 13;
    win_h[0].w = win_v[0].w = 1;
    win_in.w = 0x1f;
    assert(render() == rgb555_to_pixel(31));
    win_in.w |= 1 << 5;
    assert(render() == rgb555_to_pixel(15 | (15 << 10)));

    disp_cnt.w = 1 << 7;
    assert(render() == rgb555_to_pixel(0x7fff));
    puts("Alpha blending compositor tests passed");
}
