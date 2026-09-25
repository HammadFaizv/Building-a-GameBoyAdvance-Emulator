#include "dma.h"
#include "arm_bus.h"
#include "../io/io_regs.h"
#include "../debug/debugger.h"
// #include "arm from core"
// #include io
// #include sound

//TODO: Timing - DMA

uint32_t dma_src_addr[4];
uint32_t dma_dst_addr[4];

uint32_t dma_count[4];

void dma_transfer(dma_timing_e timing) {
    uint8_t ch;

    for (ch = 0; ch < 4; ch++) {
        if (!(dma_ch[ch].ctrl.w & DMA_ENB) ||
            ((dma_ch[ch].ctrl.w >> 12) & 3) != timing)
            continue;

        if (ch == 3)
            eeprom_idx = 0;

        int8_t unit_size = (dma_ch[ch].ctrl.w & DMA_32) ? 4 : 2;

        bool dst_reload = false;

        int8_t dst_inc = 0;
        int8_t src_inc = 0;

        switch ((dma_ch[ch].ctrl.w >> 5) & 3) {
            case 0: dst_inc =  unit_size; break;
            case 1: dst_inc = -unit_size; break;
            case 3:
                dst_inc = unit_size;
                dst_reload = true;
                break;
        }

        switch ((dma_ch[ch].ctrl.w >> 7) & 3) {
            case 0: src_inc =  unit_size; break;
            case 1: src_inc = -unit_size; break;
        }

        if (dbg_enabled)
            dbg_on_dma(ch, dma_src_addr[ch], dma_dst_addr[ch], dma_count[ch], unit_size == 4);

        while (dma_count[ch]--) {
            if (dma_ch[ch].ctrl.w & DMA_32)
                arm_writeWord(dma_dst_addr[ch],  arm_readWord(dma_src_addr[ch]));
            else
                arm_writeHalfWord(dma_dst_addr[ch], arm_readHalfWord(dma_src_addr[ch]));

            dma_dst_addr[ch] += dst_inc;
            dma_src_addr[ch] += src_inc;
        }

        if (dma_ch[ch].ctrl.w & DMA_IRQ)
            trigger_irq(DMA0_FLAG << ch);

        if (dma_ch[ch].ctrl.w & DMA_REP) {
            dma_count[ch] = dma_ch[ch].count.w;

            if (dst_reload) {
                dma_dst_addr[ch] = dma_ch[ch].dst.w;
            }

            continue;
        }

        dma_ch[ch].ctrl.w &= ~DMA_ENB;
    }
}

void dma_transfer_fifo(uint8_t ch) {
    if (!(dma_ch[ch].ctrl.w & DMA_ENB) ||
        ((dma_ch[ch].ctrl.w >> 12) & 3) != SPECIAL)
        return;

    uint8_t i;

    if (dbg_enabled) dbg_on_dma(ch, dma_src_addr[ch], dma_dst_addr[ch], 4, true);

    for (i = 0; i < 4; i++) {
        arm_writeWord(dma_dst_addr[ch], arm_readWord(dma_src_addr[ch]));

        if (ch == 1)
            fifo_a_copy();
        else
            fifo_b_copy();

        switch ((dma_ch[ch].ctrl.w >> 7) & 3) {
            case 0: dma_src_addr[ch] += 4; break;
            case 1: dma_src_addr[ch] -= 4; break;
        }
    }

    if (dma_ch[ch].ctrl.w & DMA_IRQ)
        trigger_irq(DMA0_FLAG << ch);
}