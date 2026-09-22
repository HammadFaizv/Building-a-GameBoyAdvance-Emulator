#ifndef GBA_IO_TIMER_H
#define GBA_IO_TIMER_H

/*
 * Timers 0-3: free-running counters with prescaler and cascade (count-up) support, overflow IRQ and FIFO-timer triggering.
 *
 * timer.c, timer.h
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Reset all timer channels.
void timer_init(void);

//Advance all enabled timers by `cycles` cycles, handling overflow/cascade/IRQ.
void timer_clock(uint32_t cycles);

//Handle a write to a timer's control register (start/stop, prescaler, cascade, IRQ enable).
void timer_write_control(uint8_t index, uint16_t value);

#endif
