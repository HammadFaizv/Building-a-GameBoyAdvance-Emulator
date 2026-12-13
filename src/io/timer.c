#include <string.h>

#include "timer.h"
#include "io_regs.h"
#include "../debug/debugger.h"
#include "../memory/dma.h"
#include "../apu/apu.h"

tmr_t tmr[4];

uint32_t tmr_icnt[4];
uint8_t  tmr_enb;

void timer_init(void) {
    memset(tmr, 0, sizeof(tmr));
    memset(tmr_icnt, 0, sizeof(tmr_icnt));

    tmr_enb = 0;
}

// Starting a stopped timer reloads its counter; the prescaler restarts from zero.
static void timer_write_ctrl(uint8_t idx, uint8_t value) {
    uint8_t old = tmr[idx].ctrl.b.b0;

    tmr[idx].ctrl.b.b0 = value;

    if (value & TMR_ENB)
        tmr_enb |=  (1 << idx);
    else
        tmr_enb &= ~(1 << idx);

    if ((old ^ value) & value & TMR_ENB) {
        tmr[idx].count.w = tmr[idx].reload.w;

        tmr_icnt[idx] = 0;
    }
}

// Each timer is 4 bytes: counter/reload (L) then control (H). Reads return the
// live counter, writes set the reload value.
uint8_t timer_read(uint32_t address) {
    tmr_t *t = &tmr[(address >> 2) & 3];

    switch (address & 3) {
        case 0:  return t->count.b.b0;
        case 1:  return t->count.b.b1;
        case 2:  return t->ctrl.b.b0 & 0xc7;
        default: return 0;
    }
}

void timer_write(uint32_t address, uint8_t value) {
    uint8_t idx = (address >> 2) & 3;

    switch (address & 3) {
        case 0: tmr[idx].reload.b.b0 = value;   break;
        case 1: tmr[idx].reload.b.b1 = value;   break;
        case 2: timer_write_ctrl(idx, value);   break;
        case 3: tmr[idx].ctrl.b.b1   = value;   break;
    }
}

static const uint8_t pscale_shift_lut[4]  = { 0, 6, 8, 10 };

static void timer_overflow(uint8_t idx) {
    if (idx < 2) {
        if (((apu.sound_cnt_h >> 10) & 1) == idx) {
            fifo_channel_trigger_dma(&apu.fifo_a);
            if (apu.fifo_a.size <= 0x10) dma_transfer_fifo(1);
        }
        if (((apu.sound_cnt_h >> 14) & 1) == idx) {
            fifo_channel_trigger_dma(&apu.fifo_b);
            if (apu.fifo_b.size <= 0x10) dma_transfer_fifo(2);
        }
    }
    if (dbg_enabled) dbg_on_timer_overflow(idx);
    if (tmr[idx].ctrl.w & TMR_IRQ) trigger_irq(TMR0_FLAG << idx);
}

void timers_clock(uint32_t cycles) {
    while (cycles) {
        uint32_t step = cycles;
        for (unsigned idx = 0; idx < 4; idx++) {
            if (!(tmr[idx].ctrl.w & TMR_ENB) ||
                (idx && (tmr[idx].ctrl.w & TMR_CASCADE))) continue;
            unsigned shift = pscale_shift_lut[tmr[idx].ctrl.w & 3];
            uint32_t until = ((0x10000u - tmr[idx].count.w) << shift) - tmr_icnt[idx];
            if (until < step) step = until;
        }
        cycles -= step;
        bool overflow = false;
        for (unsigned idx = 0; idx < 4; idx++) {
            if (!(tmr[idx].ctrl.w & TMR_ENB)) {
                overflow = false;
                continue;
            }
            uint32_t ticks;
            if (idx && (tmr[idx].ctrl.w & TMR_CASCADE)) {
                ticks = overflow;
            } else {
                unsigned shift = pscale_shift_lut[tmr[idx].ctrl.w & 3];
                uint64_t accumulated = (uint64_t)tmr_icnt[idx] + step;
                ticks = accumulated >> shift;
                tmr_icnt[idx] = accumulated & ((1u << shift) - 1);
            }
            uint32_t count = tmr[idx].count.w + ticks;
            overflow = count >= 0x10000;
            tmr[idx].count.w = overflow ? tmr[idx].reload.w + count - 0x10000 : count;
            if (overflow) timer_overflow(idx);
        }
    }
}
