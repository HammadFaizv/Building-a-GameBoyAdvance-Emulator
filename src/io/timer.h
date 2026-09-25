#ifndef GBA_IO_TIMER_H
#define GBA_IO_TIMER_H

/*
 * Timers 0-3 (TMxCNT_L/H, 0x04000100-0x0400010F): free-running counters with
 * prescaler and cascade (count-up) support, overflow IRQ and FIFO-timer
 * triggering. Owns the timer registers; io_regs.c routes that address range here.
 */

#include <stdint.h>

#include "io_regs.h"

#define TMR_CASCADE  (1 << 2)
#define TMR_IRQ      (1 << 6)
#define TMR_ENB      (1 << 7)

typedef struct {
    io_reg count;
    io_reg reload;
    io_reg ctrl;
} tmr_t;

extern tmr_t tmr[4];

extern uint32_t tmr_icnt[4]; // cycles accumulated towards the next prescaler tick
extern uint8_t  tmr_enb;     // bit per running timer, lets the CPU skip clocking when all are off

void timer_init(void);

uint8_t timer_read(uint32_t address);
void timer_write(uint32_t address, uint8_t value);

void timers_clock(uint32_t cycles);

#endif
