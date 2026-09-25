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

static void render_line(void) {
    uint32_t addr;

    uint32_t addr_s = v_count.w * SCREEN_PITCH;
    uint32_t addr_e = addr_s + SCREEN_PITCH;

    for (addr = addr_s; addr < addr_e; addr += 0x10) {
        *(uint32_t *)(picture_screen + (addr | 0x0)) = palette[0];
        *(uint32_t *)(picture_screen + (addr | 0x4)) = palette[0];
        *(uint32_t *)(picture_screen + (addr | 0x8)) = palette[0];
        *(uint32_t *)(picture_screen + (addr | 0xc)) = palette[0];
    }

    if ((disp_cnt.w & 7) > 2) {
        render_bg();
        render_obj(0);
        render_obj(1);
        render_obj(2);
        render_obj(3);
    } else {
        render_bg();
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