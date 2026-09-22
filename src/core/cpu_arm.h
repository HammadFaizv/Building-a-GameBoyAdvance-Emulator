#ifndef GBA_CORE_CPU_ARM_H
#define GBA_CORE_CPU_ARM_H

/*
 * Decoder and executor for the 32-bit ARM instruction set.
 *
 * arm.c (ARM opcode handlers)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Decode and execute one ARM-encoded instruction.
void cpu_arm_step(uint32_t opcode);

#endif
