#ifndef GBA_CORE_CPU_ARM_H
#define GBA_CORE_CPU_ARM_H

/*
 * Decoder and executor for the 32-bit ARM instruction set.
 *
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>

extern void (*arm_proc[2][4096])();

void arm_proc_fill(void (**arr)(void), void (*proc)(void), int32_t size);
void arm_proc_set(void (**arr)(), void (*proc)(), uint32_t op, uint32_t mask, int32_t bits);
void arm_proc_init(void);

#endif
