#ifndef GBA_DEBUG_DEBUGGER_H
#define GBA_DEBUG_DEBUGGER_H

/*
 * Interactive command-line debugger.
 *
 * Every subsystem reports into the debugger from its own choke point, guarded
 * by a single flag so the cost is one branch when debugging is off:
 *
 *   cpu.c        arm_exec loop  -> dbg_before_instruction / dbg_while_halted
 *   arm_bus.c    read/write     -> dbg_on_mem_read / dbg_on_mem_write
 *   interrupts.c arm_int        -> dbg_on_exception
 *   dma.c        transfer start -> dbg_on_dma
 *   ppu.c        line / hblank  -> dbg_on_scanline / dbg_on_hblank
 *   timer.c      overflow       -> dbg_on_timer_overflow
 *
 * Event hooks never stop mid-instruction: they record why the debugger should
 * stop, and the prompt opens at the next instruction boundary with memory and
 * registers in a consistent state.
 */

#include <stdbool.h>
#include <stdint.h>

extern bool dbg_enabled;      // all hooks are live
extern bool dbg_watch_active; // at least one watchpoint is set

// Enable the debugger and install the Ctrl+C handler that breaks into it.
void dbg_init(void);

// Stop at the next instruction boundary (safe to call from a signal handler).
void dbg_request_break(void);

void dbg_before_instruction(void);
void dbg_while_halted(void);

void dbg_on_mem_read(uint32_t addr, uint8_t size, uint32_t value);
void dbg_on_mem_write(uint32_t addr, uint8_t size, uint32_t value);

void dbg_on_exception(uint32_t vector);
void dbg_on_dma(uint8_t ch, uint32_t src, uint32_t dst, uint32_t count, bool word);
void dbg_on_scanline(uint16_t line);
void dbg_on_hblank(uint16_t line);
void dbg_on_timer_overflow(uint8_t timer);

#endif
