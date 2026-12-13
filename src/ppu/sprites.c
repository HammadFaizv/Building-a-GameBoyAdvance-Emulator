#include "sprites.h"
#include "ppu.h"

#include "../memory/arm_bus.h"
#include "../io/io_regs.h"

// OBJ (sprite) rendering from OAM: regular and affine (rotation/scaling) sprites, tile/bitmap pixel fetch, and per-priority compositing.
// (render_obj)

static const uint8_t x_tiles_lookup[16] = { 1, 2, 4, 8, 2, 4, 4, 8, 1, 1, 2, 4, 0, 0, 0, 0 };
static const uint8_t y_tiles_lookup[16] = { 1, 2, 4, 8, 1, 1, 2, 4, 2, 4, 4, 8, 0, 0, 0, 0 };

static void render_sprites(uint8_t px_priority, bool window_pass) {
    if (!(disp_cnt.w & OBJ_ENB)) return;
    if (window_pass && !(disp_cnt.w & (1u << 15))) return;

    uint8_t sprite_index;
    uint32_t oam_offset = 0x3f8;


    for (sprite_index = 0; sprite_index < 128; sprite_index++) {
        uint16_t attribute_0 = oam[oam_offset + 0] | (oam[oam_offset + 1] << 8);
        uint16_t attribute_1 = oam[oam_offset + 2] | (oam[oam_offset + 3] << 8);
        uint16_t attribute_2 = oam[oam_offset + 4] | (oam[oam_offset + 5] << 8);

        oam_offset -= 8;

        int16_t  sprite_y       = (attribute_0 >>  0) & 0xff;
        bool     is_affine      = (attribute_0 >>  8) & 0x1;
        bool     is_double_size = (attribute_0 >>  9) & 0x1;
        bool     is_hidden      = (attribute_0 >>  9) & 0x1;
        uint8_t  sprite_shape   = (attribute_0 >> 14) & 0x3;
        uint8_t  affine_param   = (attribute_1 >>  9) & 0x1f;
        uint8_t  sprite_size    = (attribute_1 >> 14) & 0x3;
        uint8_t  sprite_priority= (attribute_2 >> 10) & 0x3;

        uint8_t obj_mode = (attribute_0 >> 10) & 3;
        if (obj_mode == 3 || (window_pass ? obj_mode != 2 : obj_mode == 2)) continue;
        if ((!window_pass && sprite_priority != px_priority) ||
            (!is_affine && is_hidden)) continue;

        int16_t affine_pa, affine_pb, affine_pc, affine_pd;

        affine_pa = affine_pd = 0x100; // 1.0
        affine_pb = affine_pc = 0x000; // 0.0

        if (is_affine) {
            uint32_t param_base = affine_param * 32;

            affine_pa = oam[param_base + 0x06] | (oam[param_base + 0x07] << 8);
            affine_pb = oam[param_base + 0x0e] | (oam[param_base + 0x0f] << 8);
            affine_pc = oam[param_base + 0x16] | (oam[param_base + 0x17] << 8);
            affine_pd = oam[param_base + 0x1e] | (oam[param_base + 0x1f] << 8);
        }

        uint8_t lookup_index = sprite_size | (sprite_shape << 2);

        uint8_t x_tiles = x_tiles_lookup[lookup_index];
        uint8_t y_tiles = y_tiles_lookup[lookup_index];

        int32_t half_width = x_tiles * 4;
        int32_t half_height = y_tiles * 4;

        if (is_affine && is_double_size) {
            half_width *= 2;
            half_height *= 2;
        }

        if (sprite_y + half_height * 2 > 0xff) sprite_y -= 0x100;

        if (sprite_y <= (int32_t)v_count.w && (sprite_y + half_height * 2 > (int32_t)v_count.w)) {
            bool     is_mosaic  = (attribute_0 >> 12) & 0x1;
            bool     is_256_col = (attribute_0 >> 13) & 0x1;
            int16_t  sprite_x   = (attribute_1 >>  0) & 0x1ff;
            bool     flip_x     = (attribute_1 >> 12) & 0x1;
            bool     flip_y     = (attribute_1 >> 13) & 0x1;
            uint16_t char_number= (attribute_2 >>  0) & 0x3ff;
            uint8_t  char_pal   = (attribute_2 >> 12) & 0xf;

            uint32_t char_base_addr = 0x10000 | char_number * 32;

            if (sprite_x >= 256) sprite_x -= 512;

            unsigned mosaic_h = is_mosaic ? ((mosaic.w >> 8) & 15) + 1 : 1;
            unsigned mosaic_v = is_mosaic ? ((mosaic.w >> 12) & 15) + 1 : 1;
            int32_t sample_y = v_count.w - v_count.w % mosaic_v - sprite_y;
            if (sample_y < 0) sample_y = 0;
            uint8_t tile_block_size = is_256_col ? 64 : 32;
            uint8_t pixel_row_size  = is_256_col ? 8 : 4;

            uint32_t tile_row_stride = (disp_cnt.w & MAP_1D_FLAG) ? x_tiles * tile_block_size : 1024;


            for (int x = 0; x < half_width * 2; x++) {
                int screen_x = sprite_x + x;
                if (screen_x < 0) continue;
                if (screen_x >= 240) break;
                int sample_x = screen_x - screen_x % mosaic_h - sprite_x;
                if (sample_x < 0) sample_x = 0;
                int32_t offset_x, offset_y;
                if (is_affine) {
                    offset_x = affine_pa * (sample_x - half_width) +
                               affine_pb * (sample_y - half_height) + (x_tiles << 10);
                    offset_y = affine_pc * (sample_x - half_width) +
                               affine_pd * (sample_y - half_height) + (y_tiles << 10);
                } else {
                    offset_x = (flip_x ? x_tiles * 8 - 1 - sample_x : sample_x) * 256;
                    offset_y = (flip_y ? y_tiles * 8 - 1 - sample_y : sample_y) * 256;
                }

                uint32_t vram_addr;
                uint32_t palette_idx;

                uint16_t tile_x = offset_x >> 11;
                uint16_t tile_y = offset_y >> 11;

                if (offset_x < 0 || tile_x >= x_tiles) continue;
                if (offset_y < 0 || tile_y >= y_tiles) continue;

                uint16_t pixel_x_in_tile = (offset_x >> 8) & 7;
                uint16_t pixel_y_in_tile = (offset_y >> 8) & 7;

                uint32_t char_addr =
                    char_base_addr  +
                    tile_y   * tile_row_stride +
                    pixel_y_in_tile * pixel_row_size;

                if (is_256_col) {
                    vram_addr = char_addr + tile_x * 64 + pixel_x_in_tile;
                    palette_idx = vram[vram_addr];
                } else {
                    vram_addr = char_addr + tile_x * 32 + (pixel_x_in_tile >> 1);
                    palette_idx = (vram[vram_addr] >> (pixel_x_in_tile & 1) * 4) & 0xf;
                }

                uint32_t pal_addr = 0x100 | palette_idx | (!is_256_col ? char_pal * 16 : 0);

                if (window_pass) {
                    if (palette_idx) ppu_mark_obj_window(sprite_x + x);
                    continue;
                }

                if (palette_idx) ppu_submit_pixel(sprite_x + x, (ppu_pixel_t){
                    ppu_palette_color(pal_addr), LAYER_OBJ,
                    sprite_priority, false, obj_mode == 1
                });
            }
        }
    }
}

void render_obj(uint8_t px_priority) {
    render_sprites(px_priority, false);
}

void render_obj_window(void) {
    render_sprites(0, true);
}
