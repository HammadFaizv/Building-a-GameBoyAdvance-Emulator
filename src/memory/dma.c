#include "dma.h"
#include "arm_bus.h"
#include "../io/io_regs.h"
#include "../debug/debugger.h"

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

        if (dma_count[ch]) {
            arm_cycles += 2;

            if (unit_size == 4) {
                arm_writeWord_nsq(dma_dst_addr[ch], arm_readWord_nsq(dma_src_addr[ch]));
                dma_dst_addr[ch] += dst_inc;
                dma_src_addr[ch] += src_inc;

                while (--dma_count[ch]) {
                    arm_writeWord_sq(dma_dst_addr[ch], arm_readWord_sq(dma_src_addr[ch]));
                    dma_dst_addr[ch] += dst_inc;
                    dma_src_addr[ch] += src_inc;
                }
            } else {
                arm_writeHalfWord_nsq(dma_dst_addr[ch], arm_readHalfWord_nsq(dma_src_addr[ch]));
                dma_dst_addr[ch] += dst_inc;
                dma_src_addr[ch] += src_inc;

                while (--dma_count[ch]) {
                    arm_writeHalfWord_sq(dma_dst_addr[ch], arm_readHalfWord_sq(dma_src_addr[ch]));
                    dma_dst_addr[ch] += dst_inc;
                    dma_src_addr[ch] += src_inc;
                }
            }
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

    int8_t src_inc = 0;
    switch ((dma_ch[ch].ctrl.w >> 7) & 3) {
        case 0: src_inc =  4; break;
        case 1: src_inc = -4; break;
    }

    arm_cycles += 2;
    arm_writeWord_nsq(dma_dst_addr[ch], arm_readWord_nsq(dma_src_addr[ch]));
    dma_src_addr[ch] += src_inc;

    for (i = 1; i < 4; i++) {
        arm_writeWord_sq(dma_dst_addr[ch], arm_readWord_sq(dma_src_addr[ch]));
        dma_src_addr[ch] += src_inc;
    }

    if (dma_ch[ch].ctrl.w & DMA_IRQ)
        trigger_irq(DMA0_FLAG << ch);
}