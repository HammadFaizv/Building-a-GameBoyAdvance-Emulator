#ifndef GBA_CORE_CPU_H
#define GBA_CORE_CPU_H

/*
 * CPU core state: registers, CPSR/SPSR, mode banking, pipeline, and the top-level fetch/decode/execute dispatch loop.
 *
 * arm.c, arm.h (register/mode/flag/pipeline portions)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Allocate CPU state and working memory buffers.
void cpu_init(void);

//Release CPU state and working memory buffers.
void cpu_uninit(void);

//Reset registers to power-on state and enter the reset vector.
void cpu_reset(void);

//Run the CPU for approximately `cycles` clock cycles, dispatching to the ARM or Thumb decoder as appropriate.
void cpu_exec(uint32_t cycles);

//Return whether the CPU is currently in Thumb state.
bool cpu_in_thumb(void);

//Switch banked registers/SPSR to the given CPU mode.
void cpu_mode_set(uint8_t mode);

//Set or clear a CPSR condition/control flag.
void cpu_flag_set(uint32_t flag, bool value);

//Test a CPSR condition/control flag.
bool cpu_flag_test(uint32_t flag);

//Refill the fetch pipeline after a branch or mode change.
void cpu_load_pipeline(void);

#endif
