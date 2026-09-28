#include "background.h"
#include "ppu.h"
#include "sprites.h"

#include "../memory/arm_bus.h"

// Background layer rendering: text-mode tile maps, affine (rotation and scaling) backgrounds, and the mode 3/4/5 bitmap layers.
//
// (render_bg and mode 3/4 bitmap paths)

static const uint8_t bg_enable_mask[3] = { 0xf, 0x7, 0xc };

void render_bg(void) {
    uint8_t video_mode = disp_cnt.w & 7;

    uint32_t surface_address = v_count.w * 240 * 4;

    switch (video_mode) {
        case 0:
        case 1:
        case 2: {
            uint8_t enabled_bgs = (disp_cnt.w >> 8) & bg_enable_mask[video_mode];

            int8_t px_priority, bg_index;

            for (px_priority = 3; px_priority >= 0; px_priority--) {
                for (bg_index = 3; bg_index >= 0; bg_index--) {
                    if (!(enabled_bgs & (1 << bg_index))) continue;
                    if ((bg[bg_index].ctrl.w & 3) != px_priority) continue;

                    uint32_t char_base_addr   = ((bg[bg_index].ctrl.w >>  2) & 0x3)  << 14;
                    bool     is_256_col       =  (bg[bg_index].ctrl.w >>  7) & 0x1;
                    uint16_t screen_base_addr = ((bg[bg_index].ctrl.w >>  8) & 0x1f) << 11;
                    bool     affine_wrap      =  (bg[bg_index].ctrl.w >> 13) & 0x1;
                    uint16_t screen_size      =  (bg[bg_index].ctrl.w >> 14);

                    bool is_affine = video_mode == 2 || (video_mode == 1 && bg_index == 2);

                    uint32_t current_address = surface_address;

                    if (is_affine) {
                        int16_t affine_pa = bg_pa[bg_index].w;
                        int16_t affine_pb = bg_pb[bg_index].w;
                        int16_t affine_pc = bg_pc[bg_index].w;
                        int16_t affine_pd = bg_pd[bg_index].w;

                        int32_t offset_x = ((int32_t)bg_refxi[bg_index].w << 4) >> 4;
                        int32_t offset_y = ((int32_t)bg_refyi[bg_index].w << 4) >> 4;

                        bg_refxi[bg_index].w += affine_pb;
                        bg_refyi[bg_index].w += affine_pd;

                        uint8_t tile_map_size = 16 << screen_size;
                        uint8_t tile_map_mask = tile_map_size - 1;

                        uint8_t x;

                        for (x = 0; x < 240;
                            x++,
                            offset_x += affine_pa,
                            offset_y += affine_pc,
                            current_address += 4) {
                            
                            int32_t tile_map_x = offset_x >> 11;
                            int32_t tile_map_y = offset_y >> 11;

                            if (affine_wrap) {
                                tile_map_x &= tile_map_mask;
                                tile_map_y &= tile_map_mask;
                            } else {
                                if (tile_map_x < 0 || tile_map_x >= tile_map_size) continue;
                                if (tile_map_y < 0 || tile_map_y >= tile_map_size) continue;
                            }

                            uint16_t pixel_x_in_tile = (offset_x >> 8) & 7;
                            uint16_t pixel_y_in_tile = (offset_y >> 8) & 7;

                            uint32_t map_addr = screen_base_addr + tile_map_y * tile_map_size + tile_map_x;

                            uint32_t vram_addr = char_base_addr + vram[map_addr] * 64 + pixel_y_in_tile * 8 + pixel_x_in_tile;

                            uint16_t palette_idx = vram[vram_addr];

                            if (palette_idx) *(uint32_t *)(picture_screen + current_address) = palette[palette_idx];
                        }
                    } else {
                        uint16_t offset_y     = v_count.w + bg[bg_index].vofs.w;
                        uint16_t tile_map_y   = offset_y >> 3;
                        uint16_t screen_y     = (tile_map_y >> 5) & 1;

                        uint8_t x;

                        for (x = 0; x < 240; x++) {
                            uint16_t offset_x     = x + bg[bg_index].hofs.w;
                            uint16_t tile_map_x   = offset_x >> 3;
                            uint16_t screen_x     = (tile_map_x >> 5) & 1;

                            uint16_t pixel_x_in_tile = offset_x & 7;
                            uint16_t pixel_y_in_tile = offset_y & 7;

                            uint16_t palette_idx;
                            uint16_t palette_base = 0;

                            uint32_t map_addr = screen_base_addr + (tile_map_y & 0x1f) * 32 * 2 + (tile_map_x & 0x1f) * 2;

                            switch (screen_size) {
                                case 1: map_addr += screen_x * 2048; break;
                                case 2: map_addr += screen_y * 2048; break;
                                case 3: map_addr += screen_x * 2048 + screen_y * 4096; break;
                            }

                            uint16_t tile = vram[map_addr + 0] | (vram[map_addr + 1] << 8);

                            uint16_t char_number= (tile >>  0) & 0x3ff;
                            bool     flip_x     = (tile >> 10) & 0x1;
                            bool     flip_y     = (tile >> 11) & 0x1;
                            uint8_t  char_pal   = (tile >> 12) & 0xf;

                            if (!is_256_col) palette_base = char_pal * 16;

                            if (flip_x) pixel_x_in_tile ^= 7;
                            if (flip_y) pixel_y_in_tile ^= 7;

                            uint32_t vram_addr;

                            if (is_256_col) {
                                vram_addr = char_base_addr + char_number * 64 + pixel_y_in_tile * 8 + pixel_x_in_tile;
                                palette_idx = vram[vram_addr];
                            } else {
                                vram_addr = char_base_addr + char_number * 32 + pixel_y_in_tile * 4 + (pixel_x_in_tile >> 1);
                                palette_idx = (vram[vram_addr] >> (pixel_x_in_tile & 1) * 4) & 0xf;
                            }

                            uint32_t pal_addr = palette_idx | palette_base;

                            if (palette_idx) *(uint32_t *)(picture_screen + current_address) = palette[pal_addr];

                            current_address += 4;
                        }
                    }
                }

                render_obj(px_priority);
            }
        }
        break;

        case 3: {
            uint8_t x;
            uint32_t frame_address = v_count.w * 480;

            for (x = 0; x < 240; x++) {
                uint16_t pixel = vram[frame_address + 0] | (vram[frame_address + 1] << 8);

                uint8_t r = ((pixel >>  0) & 0x1f) << 3;
                uint8_t g = ((pixel >>  5) & 0x1f) << 3;
                uint8_t b = ((pixel >> 10) & 0x1f) << 3;

                uint32_t rgba = 0xff;

                rgba |= (r | (r >> 5)) <<  8;
                rgba |= (g | (g >> 5)) << 16;
                rgba |= (b | (b >> 5)) << 24;

                *(uint32_t *)(picture_screen + surface_address) = rgba;

                surface_address += 4;
                frame_address += 2;
            }
        }
        break;

        case 4: {
            uint8_t x, active_frame = (disp_cnt.w >> 4) & 1;
            uint32_t frame_address = 0xa000 * active_frame + v_count.w * 240;

            for (x = 0; x < 240; x++) {
                uint8_t palette_idx = vram[frame_address++];

                *(uint32_t *)(picture_screen + surface_address) = palette[palette_idx];

                surface_address += 4;
            }
        }
        break;
    }
}