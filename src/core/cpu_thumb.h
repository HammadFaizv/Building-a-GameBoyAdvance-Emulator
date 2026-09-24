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

#include "../memory/arm_bus.h"
#include "cpu.h"

extern void (*thumb_proc[2048])();

void thumb_proc_init();

#endif
