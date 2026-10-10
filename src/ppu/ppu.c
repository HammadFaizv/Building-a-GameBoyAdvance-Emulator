#include "ppu.h"
#include "background.h"
#include "sprites.h"

#include "../memory/arm_bus.h"
#include "../debug/debugger.h"

#include "../memory/dma.h"
#include "../io/io_regs.h"

#include "../apu/apu.h"

#include "../platform/video_frontend.h"
// PPU scanline scheduler: advances the CPU one scanline at a time, generates HBlank/VBlank/VCount IRQs and DMA triggers, and presents the finished frame.
// (run_frame, vblank_start, hblank_start, vcount_match)

#define LINES_VISIBLE  160
#define LINES_TOTAL    228

#define CYC_LINE_TOTAL  1232
#define CYC_LINE_HBLK0  1006
#define CYC_LINE_HBLK1  (CYC_LINE_TOTAL - CYC_LINE_HBLK0)

void *picture_screen;

static ppu_pixel_t top[SCREEN_WIDTH], second[SCREEN_WIDTH];
static ppu_pixel_t objects[SCREEN_WIDTH];
static uint8_t window_mask[SCREEN_WIDTH];
static bool obj_window[SCREEN_WIDTH];

uint16_t ppu_palette_color(uint16_t index) {
    return pram[index * 2] | (pram[index * 2 + 1] << 8);
}

// brighten : channel + (31-channel) * strength / 16;
// darken : channel - channel * strength / 16;

static bool pixel_is_in_front(ppu_pixel_t a, ppu_pixel_t b) {
    if (b.transparent) return true;
    if (a.priority != b.priority) return a.priority < b.priority;
    if (a.layer == LAYER_OBJ) return true;
    if (b.layer == LAYER_OBJ) return false;
    return a.layer < b.layer;
}

// winin control win0/win1 for restrict effect in rectangular selection
// winout contrls outside/obj window areas
// priority => win0 > win1 > obj window > outside
static bool window_axis_contains(unsigned pos, uint16_t bounds){
    unsigned start = (bounds >> 8) & 255, end = bounds & 255;

    // Start inclusive, end exclusive.
    if (start <= end)
        return pos >= start && pos < end;

    // A reversed range wraps around.
    return pos >= start || pos < end;
}

static bool inside_window(unsigned index, unsigned x, unsigned y) {
    return window_axis_contains(x, win_h[index].w) &&
           window_axis_contains(y, win_v[index].w);
}

static void build_window_masks(void) {
    bool win0_enabled = disp_cnt.w & (1u << 13);
    bool win1_enabled = disp_cnt.w & (1u << 14);
    bool objwin_enabled = disp_cnt.w & (1u << 15);
    bool obj_enabled = disp_cnt.w & (1u << 12);

    for (unsigned x = 0; x < SCREEN_WIDTH; x++) {
        unsigned mask;

        if (!(win0_enabled || win1_enabled || objwin_enabled))
            mask = 0x3f; // all layers/effects permitted if win disabled
        else if (win0_enabled && inside_window(0, x, v_count.w))
            mask = win_in.w;
        else if (win1_enabled && inside_window(1, x, v_count.w))
            mask = win_in.w >> 8;
        else if (objwin_enabled && obj_enabled && obj_window[x])
            mask = win_out.w >> 8;
        else
            mask = win_out.w;

        window_mask[x] = mask & 0x3f;
    }
}

void ppu_mark_obj_window(int x) {
    if (x >= 0 && x < SCREEN_WIDTH) obj_window[x] = true;
}

void ppu_submit_pixel(int x, ppu_pixel_t pixel) {
    if (pixel.transparent) return;

    // backdrop remain available regardless of layer mask
    if(pixel.layer != LAYER_BACKDROP && !(window_mask[x] & (1 << pixel.layer))) return;

    // Only the winning OBJ participates: sprites cannot blend with sprites.
    // OAM is visited backwards, so later equal-priority submissions win.
    if (pixel.layer == LAYER_OBJ) {
        if (pixel_is_in_front(pixel, objects[x])) objects[x] = pixel;
    } else if (pixel_is_in_front(pixel, top[x])) {
        second[x] = top[x];
        top[x] = pixel;
    } else if (pixel_is_in_front(pixel, second[x])) {
        second[x] = pixel;
    }
}

static uint16_t brightness_effect(uint16_t color, bool brightness) {
    unsigned int strength = bld_bright.w & 31;
    if(strength > 16) strength = 16;

    uint16_t res = 0;

    for(int shift = 0; shift < 15; shift+=5) {
        uint32_t channel = (color >> shift) & 31;

        if(brightness) channel += ((31 - channel) * strength) >> 4;
        else channel -= (channel * strength) >> 4;

        res |= channel << shift;
    }
    return res;
}

static uint16_t alpha_blend(uint16_t front, uint16_t back) {
    unsigned eva = bld_alpha.w & 31;
    unsigned evb = (bld_alpha.w >> 8) & 31;
    if (eva > 16) eva = 16;
    if (evb > 16) evb = 16;
    uint16_t result = 0;
    for (unsigned shift = 0; shift < 15; shift += 5) {
        unsigned channel = (((front >> shift) & 31) * eva +
                            ((back >> shift) & 31) * evb) >> 4;
        if (channel > 31) channel = 31;
        result |= channel << shift;
    }
    return result;
}

static uint32_t rgb555_to_pixel(uint16_t color) {
    unsigned r = color & 31, g = (color >> 5) & 31, b = (color >> 10) & 31;
    return 0xff | ((r << 3) | (r >> 2)) << 8 |
           ((g << 3) | (g >> 2)) << 16 | ((b << 3) | (b >> 2)) << 24;
}

static void render_line(void) {
    uint32_t *line = (uint32_t *)((uint8_t *)picture_screen + v_count.w * SCREEN_PITCH);
    ppu_pixel_t backdrop = {ppu_palette_color(0), LAYER_BACKDROP, 4, false, false};
    for (int x = 0; x < SCREEN_WIDTH; x++) {
        top[x] = backdrop;
        second[x] = (ppu_pixel_t){.transparent = true};
        objects[x] = (ppu_pixel_t){.transparent = true};
    }
    if (disp_cnt.w & (1 << 7)) {
        for (int x = 0; x < SCREEN_WIDTH; x++) line[x] = rgb555_to_pixel(0x7fff);
        return;
    }
    for (int x = 0; x < SCREEN_WIDTH; x++) obj_window[x] = false;
    render_obj_window();
    build_window_masks();

    render_bg();
    if ((disp_cnt.w & 7) > 2) {
        for (int priority = 3; priority >= 0; priority--) render_obj(priority);
    }
    for (int x = 0; x < SCREEN_WIDTH; x++) {
        ppu_pixel_t obj = objects[x];
        if (!obj.transparent) {
            if (pixel_is_in_front(obj, top[x])) {
                second[x] = top[x];
                top[x] = obj;
            } else if (pixel_is_in_front(obj, second[x])) second[x] = obj;
        }
        ppu_pixel_t front = top[x];
        ppu_pixel_t back = second[x];
        bool first_target = bld_cnt.w & (1 << front.layer);
        bool second_target = !back.transparent && (bld_cnt.w & (1 << (8 + back.layer)));
        unsigned effect = (bld_cnt.w >> 6) & 3;
        // bool alpha_mode = ((bld_cnt.w >> 6) & 3) == 1;
        uint16_t color = front.color;
        bool effects_enabled = window_mask[x] & (1 << 5);

        if(effects_enabled){
            if (second_target && (front.semi_transparent || (effect == 1 && first_target))){
                color = alpha_blend(color, back.color);
            } else if (first_target && (effect == 2 || effect == 3)) {
                color = brightness_effect(color, effect == 2);
            }
        }
        line[x] = rgb555_to_pixel(color);
    }
}

static void vblank_start(void) {
    if (disp_stat.w & VBLK_IRQ) trigger_irq(VBLK_FLAG);

    disp_stat.w |= VBLK_FLAG;
}

static void hblank_start(void) {
    if (disp_stat.w & HBLK_IRQ) trigger_irq(HBLK_FLAG);

    disp_stat.w |= HBLK_FLAG;
}

static void vcount_match(void) {
    if (disp_stat.w & VCNT_IRQ) trigger_irq(VCNT_FLAG);

    disp_stat.w |= VCNT_FLAG;
}

void run_frame(void) {
    disp_stat.w &= ~VBLK_FLAG;

    picture_screen = video_frontend_lock_framebuffer();

    for (v_count.w = 0; v_count.w < LINES_TOTAL; v_count.w++) {
        disp_stat.w &= ~(HBLK_FLAG | VCNT_FLAG);

        if (dbg_enabled) dbg_on_scanline(v_count.w);

        //V-Count match and V-Blank start
        if (v_count.w == disp_stat.b.b1) vcount_match();

        if (v_count.w == LINES_VISIBLE) {
            bg_refxi[2].w = bg_refxe[2].w;
            bg_refyi[2].w = bg_refye[2].w;

            bg_refxi[3].w = bg_refxe[3].w;
            bg_refyi[3].w = bg_refye[3].w;

            vblank_start();
            dma_transfer(VBLANK);
        }

        arm_exec(CYC_LINE_HBLK0);

        //H-Blank start
        if (v_count.w < LINES_VISIBLE) {
            render_line();
            dma_transfer(HBLANK);
        }

        hblank_start();

        if (dbg_enabled) dbg_on_hblank(v_count.w);

        arm_exec(CYC_LINE_HBLK1);

        apu_clock(&apu, CYC_LINE_TOTAL);
    }

    video_frontend_present();

    apu_buffer_wrap(&apu);
}