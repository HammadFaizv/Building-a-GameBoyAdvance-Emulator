#include "background.h"
#include "ppu.h"
#include "sprites.h"

#include "../memory/arm_bus.h"
#include "../io/io_regs.h"
#include "../platform/video_frontend.h"

#define BG_VRAM_SIZE  0x10000 // tiles and maps are in the first 64KB and rest in OBJ VRAM

// Per tiled mode: which BGs exist, and which of those are affine.
//          BG0   BG1   BG2     BG3
// mode 0   text  text  text    text
// mode 1   text  text  affine  -
// mode 2   -     -     affine  affine
static const uint8_t layers_in_mode[3] = { 0xf, 0x7, 0xc };
static const uint8_t affine_in_mode[3] = { 0x0, 0x4, 0xc };

// MOSAIC block sizes in pixels: bits 0-3 BG width, 4-7 BG height,
// 8-11 OBJ width, 12-15 OBJ height (each stored as size - 1).
static inline uint8_t bg_mosaic_h(void) {
    return (mosaic.b.b0 & 0xF) + 1;
}

static inline uint8_t bg_mosaic_v(void) {
    return ((mosaic.b.b0 >> 4) & 0xF) + 1;
}

// x = [R][L] y = [down][up]
static uint32_t text_map_block(uint8_t size, uint16_t x, uint16_t y) {
    uint32_t right  = (x >> 8) & 1;
    uint32_t bottom = (y >> 8) & 1;

    switch (size) {
        case 1:  return right * 2048;
        case 2:  return bottom * 2048;
        case 3:  return right * 2048 + bottom * 4096;
        default: return 0;
    }
}

static void draw_text_bg(uint8_t n) {
    uint16_t ctrl = bg[n].ctrl.w;
    uint32_t char_base = ((ctrl >> 2) & 0x03) << 14;
    bool mosaic_enb =  (ctrl >> 6) & 1;
    bool color_256 =  (ctrl >> 7) & 1;
    uint32_t screen_base = ((ctrl >> 8) & 0x1f) << 11;
    uint8_t  size =   ctrl >> 14;

    uint8_t  mosaic_h = mosaic_enb ? bg_mosaic_h() : 1;
    uint16_t mv_y = v_count.w;

    if (mosaic_enb) mv_y -= mv_y % bg_mosaic_v();

    uint16_t scroll = bg[n].hofs.w & 0x1ff;
    uint16_t y = (mv_y + bg[n].vofs.w) & 0x1ff;

    // One map fetch per pixel: a mosaic block can start mid-tile, so the
    // source pixel isn't always the next one in the current tile.
    for (uint16_t sx = 0; sx < SCREEN_WIDTH; sx++) {
        uint16_t x = (scroll + sx - sx % mosaic_h) & 0x1ff;

        uint32_t map_addr = screen_base + text_map_block(size, x, y) +
                            ((y >> 3) & 0x1f) * 64 + ((x >> 3) & 0x1f) * 2;
        uint16_t entry = vram[map_addr] | (vram[map_addr + 1] << 8);

        uint16_t tile     = entry & 0x3ff;
        uint8_t  col      = (x & 7) ^ ((entry & (1 << 10)) ? 7 : 0);
        uint8_t  row      = (y & 7) ^ ((entry & (1 << 11)) ? 7 : 0);
        uint16_t pal_base = color_256 ? 0 : (entry >> 12) * 16;

        uint32_t addr;
        uint8_t  index;

        if (color_256) {
            addr  = char_base + tile * 64 + row * 8 + col;
            index = addr < BG_VRAM_SIZE ? vram[addr] : 0;
        } else {
            addr  = char_base + tile * 32 + row * 4 + (col >> 1);
            index = addr < BG_VRAM_SIZE ? (vram[addr] >> ((col & 1) * 4)) & 0xf : 0;
        }

        ppu_pixel_t pxl;
        pxl.color = ppu_palette_color(pal_base | index);
        pxl.layer = LAYER_BG0 + n;
        pxl.priority = ctrl & 3;
        pxl.transparent = false;
        pxl.semi_transparent = false;

        if (index) ppu_submit_pixel(sx, pxl);
    }
}

// Rotating/scaling layer. Each screen pixel maps to a BG coordinate through
// the 8.8 matrix (PA PB; PC PD): +PA/+PC per pixel right, +PB/+PD per line
// down (applied to the internal reference point, reloaded at VBlank). Maps are
// square, one byte per entry, always 256 colours, no flips.
static void draw_affine_bg(uint8_t n) {
    uint16_t ctrl = bg[n].ctrl.w;
    uint32_t char_base   = ((ctrl >> 2) & 0x03) << 14;
    bool mosaic_enable = ((ctrl >> 6) & 1);
    uint32_t screen_base = ((ctrl >> 8) & 0x1f) << 11;
    bool wrap =  (ctrl >> 13) & 1;
    int32_t  map_tiles   = 16 << (ctrl >> 14); // 16-128 tiles per side

    int16_t pa = bg_pa[n].w;
    int16_t pb = bg_pb[n].w;
    int16_t pc = bg_pc[n].w;
    int16_t pd = bg_pd[n].w;

    // Reference points are 28-bit signed 20.8 fixed point
    int32_t x = (int32_t)((bg_refxi[n].w & 0x07ffffff) - (bg_refxi[n].w & 0x08000000));
    int32_t y = (int32_t)((bg_refyi[n].w & 0x07ffffff) - (bg_refyi[n].w & 0x08000000));

    bg_refxi[n].w += pb;
    bg_refyi[n].w += pd;

    uint8_t mosaic_h = 1;

    // Vertical mosaic repeats the first line of each block: step the
    // reference point back to where it was on that line.
    if (mosaic_enable) {
        uint8_t lines_into_block = v_count.w % bg_mosaic_v();

        x -= pb * lines_into_block;
        y -= pd * lines_into_block;
        mosaic_h = bg_mosaic_h();
    }

    for (uint16_t sx = 0; sx < SCREEN_WIDTH; sx++) {
        int32_t mx       = sx - sx % mosaic_h;
        int32_t sample_x = x + pa * mx;
        int32_t sample_y = y + pc * mx;

        int32_t tile_x = sample_x >> 11;
        int32_t tile_y = sample_y >> 11;

        if (wrap) {
            tile_x &= map_tiles - 1;
            tile_y &= map_tiles - 1;
        } else if (tile_x < 0 || tile_x >= map_tiles || tile_y < 0 || tile_y >= map_tiles) {
            continue;
        }

        uint8_t tile  = vram[screen_base + tile_y * map_tiles + tile_x];
        uint8_t index = vram[char_base + tile * 64 + ((sample_y >> 8) & 7) * 8 + ((sample_x >> 8) & 7)];

        ppu_pixel_t pxl;
        pxl.color = ppu_palette_color(index);
        pxl.layer = LAYER_BG0 + n;
        pxl.priority = ctrl & 3;
        pxl.transparent = false;
        pxl.semi_transparent = false;

        if (index) ppu_submit_pixel(sx, pxl);
    }
}

// Painter's algorithm: priority 3 (back) to 0 (front); within a priority BG3
// first so BG0 ends on top; sprites of each priority go over its BGs.
static void draw_tiled_layers(uint8_t mode) {
    uint8_t enabled = (disp_cnt.w >> 8) & layers_in_mode[mode];

    for (int8_t priority = 3; priority >= 0; priority--) {
        for (int8_t n = 3; n >= 0; n--) {
            if (!(enabled & (1 << n)) || (int8_t)(bg[n].ctrl.w & 3) != priority) continue;

            if (affine_in_mode[mode] & (1 << n))
                draw_affine_bg(n);
            else
                draw_text_bg(n);
        }

        render_obj(priority);
    }
}

// Modes 3-5 share BG2's affine transform. Out-of-bitmap samples are
// transparent even when the tiled-background overflow bit is set.
static int32_t affine_reference(uint32_t value) {
    value &= 0x0fffffff;
    return value & 0x08000000 ? (int32_t)(value | 0xf0000000) : (int32_t)value;
}

static void draw_bitmap(uint8_t mode) {
    unsigned width = mode == 5 ? 160 : 240;
    unsigned height = mode == 5 ? 128 : 160;
    unsigned page = mode == 3 ? 0 : ((disp_cnt.w >> 4) & 1) * 0xa000;
    int16_t pa = bg_pa[2].w, pb = bg_pb[2].w;
    int16_t pc = bg_pc[2].w, pd = bg_pd[2].w;
    int32_t ref_x = affine_reference(bg_refxi[2].w);
    int32_t ref_y = affine_reference(bg_refyi[2].w);
    bg_refxi[2].w += pb;
    bg_refyi[2].w += pd;

    unsigned mosaic_h = 1;
    if (bg[2].ctrl.w & (1 << 6)) {
        unsigned rows = v_count.w % bg_mosaic_v();
        ref_x -= pb * (int32_t)rows;
        ref_y -= pd * (int32_t)rows;
        mosaic_h = bg_mosaic_h();
    }
    for (int sx = 0; sx < SCREEN_WIDTH; sx++) {
        int mx = sx - sx % mosaic_h;
        int32_t x = (ref_x + pa * mx) >> 8;
        int32_t y = (ref_y + pc * mx) >> 8;
        if (x < 0 || y < 0 || x >= (int)width || y >= (int)height) continue;
        unsigned offset = y * width + x;
        uint16_t color;
        if (mode == 4) {
            uint8_t index = vram[page + offset];
            if (!index) continue;
            color = ppu_palette_color(index);
        } else {
            unsigned addr = page + offset * 2;
            color = (vram[addr] | (vram[addr + 1] << 8)) & 0x7fff;
        }
        ppu_submit_pixel(sx, (ppu_pixel_t){color, LAYER_BG2,
                         bg[2].ctrl.w & 3, false, false});
    }
}

void render_bg(void) {
    uint8_t   mode = disp_cnt.w & 7;

    if (mode >= 3 && !(disp_cnt.w & BG2_ENB)) return;

    switch (mode) {
        case 0:
        case 1:
        case 2: draw_tiled_layers(mode); break;
        case 3:
        case 4:
        case 5: draw_bitmap(mode);         break;
    }
}
