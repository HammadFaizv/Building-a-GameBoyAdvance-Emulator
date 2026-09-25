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

#include "cpu.h"
#include "../io/io_regs.h"

//Interrupt addresses
#define ARM_VEC_RESET   0x00 //Reset
#define ARM_VEC_UND     0x04 //Undefined
#define ARM_VEC_SVC     0x08 //Supervisor Call
#define ARM_VEC_PABT    0x0c //Prefetch Abort
#define ARM_VEC_DABT    0x10 //Data Abort
#define ARM_VEC_ADDR26  0x14 //Address exceeds 26 bits (legacy)
#define ARM_VEC_IRQ     0x18 //IRQ
#define ARM_VEC_FIQ     0x1c //Fast IRQ

void arm_int(uint32_t address, int8_t mode);
void arm_check_irq();
void arm_reset();
void arm_und();

#endif
