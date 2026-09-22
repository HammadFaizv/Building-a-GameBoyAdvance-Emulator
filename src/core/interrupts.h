#ifndef GBA_CORE_INTERRUPTS_H
#define GBA_CORE_INTERRUPTS_H

/*
 * Exception/interrupt entry: reset, undefined instruction, SWI, prefetch abort, IRQ and FIQ vectoring, plus IRQ request checking against IE/IF/IME.
 *
 * arm.c (arm_int, arm_check_irq, arm_reset)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Enter an exception: bank registers, adjust the return address, and jump to `vector_address` in `mode`.
void cpu_exception(uint32_t vector_address, uint8_t mode);

//Raise a CPU IRQ exception if interrupts are enabled and a requested interrupt is pending.
void cpu_check_irq(void);

//Called by the PPU/timers/DMA/serial to request a specific interrupt.
void cpu_request_irq(uint16_t irq_flag);

#endif
