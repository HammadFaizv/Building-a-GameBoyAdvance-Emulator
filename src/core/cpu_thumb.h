#ifndef GBA_CORE_CPU_THUMB_H
#define GBA_CORE_CPU_THUMB_H

/*
 * Decoder and executor for the 16-bit Thumb instruction set.
 *
 * arm.c (Thumb opcode handlers)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Decode and execute one Thumb-encoded instruction.
void cpu_thumb_step(uint16_t opcode);

#endif
