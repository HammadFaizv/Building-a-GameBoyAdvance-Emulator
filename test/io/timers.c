/* Tests reloads, prescalers, repeated overflows, cascades, IRQs and sound
 * FIFO events. Runs identical timer setups in one batch and one cycle at a
 * time, comparing counters and the exact event sequence through stub hooks. */
#include <assert.h>
#include <stdio.h>
#include "../../src/io/timer.c"
APU apu;
bool dbg_enabled = true;
static unsigned events[4096], event_count;
static unsigned irqs;
void dbg_on_timer_overflow(uint8_t i) { assert(event_count < 4096); events[event_count++] = i; }
void trigger_irq(uint16_t flag) { irqs |= flag; }
void fifo_channel_trigger_dma(FifoChannel *f) { if (f->size) f->size--; }
void dma_transfer_fifo(uint8_t ch) { events[event_count++] = 10 + ch; }
static void setup(void) {
    timer_init(); event_count = irqs = 0;
    memset(&apu, 0, sizeof(apu));
    apu.sound_cnt_h = 1 << 14; // A timer0, B timer1.
    for (unsigned i = 0; i < 4; i++) {
        tmr[i].reload.w = 0xfffc + i;
        timer_write_ctrl(i, TMR_ENB | TMR_IRQ | (i ? TMR_CASCADE : 0));
    }
}
int main(void) {
    setup(); timers_clock(40);
    assert(tmr[0].count.w == 0xfffc);
    assert(tmr[1].count.w == 0xfffe);
    assert(irqs & TMR0_FLAG);
    unsigned saved[4096], n = event_count;
    memcpy(saved, events, sizeof(events));
    tmr_t expected[4]; memcpy(expected, tmr, sizeof(tmr));
    setup(); for (unsigned i = 0; i < 40; i++) timers_clock(1);
    assert(event_count == n && !memcmp(saved, events, n * sizeof(unsigned)));
    assert(!memcmp(expected, tmr, sizeof(tmr)));
    timer_init(); event_count = 0;
    tmr[0].reload.w = 0xffff;
    timer_write_ctrl(0, TMR_ENB | 1 | TMR_CASCADE); // Timer0 ignores cascade.
    timers_clock(63); assert(event_count == 0);
    timers_clock(1); assert(tmr[0].count.w == 0xffff);
    timers_clock(128); assert(tmr[0].count.w == 0xffff);
    timer_write_ctrl(0, 0); tmr[0].reload.w = 123;
    timer_write_ctrl(0, TMR_ENB); assert(tmr[0].count.w == 123 && tmr_icnt[0] == 0);
    // Independent timers with different prescalers must interleave events.
    setup(); timer_write_ctrl(1, TMR_ENB | TMR_IRQ | 1);
    timers_clock(1000);
    n = event_count; memcpy(saved, events, sizeof(events));
    memcpy(expected, tmr, sizeof(tmr));
    setup(); timer_write_ctrl(1, TMR_ENB | TMR_IRQ | 1);
    for (unsigned i = 0; i < 1000; i++) timers_clock(1);
    assert(event_count == n && !memcmp(saved, events, n * sizeof(unsigned)));
    assert(!memcmp(expected, tmr, sizeof(tmr)));
    for (unsigned prescaler = 0; prescaler < 4; prescaler++) {
        timer_init(); event_count = 0;
        tmr[0].reload.w = 0xfffe;
        timer_write_ctrl(0, TMR_ENB | prescaler);
        unsigned period = 1u << pscale_shift_lut[prescaler];
        timers_clock(period * 5 - 1);
        assert(tmr[0].count.w == 0xfffe && tmr_icnt[0] == period - 1);
    }
    puts("Timer tests passed");
}
