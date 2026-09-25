#ifndef GBA_DEBUG_DISASM_H
#define GBA_DEBUG_DISASM_H

/*
 * ARM7TDMI (ARMv4T) disassembler, plus the few ARMv5 encodings the CPU core
 * decodes (BLX, CLZ, BKPT). Pure functions: no emulator state is touched, the
 * caller supplies the opcode(s) and the address they were fetched from.
 */

#include <stddef.h>
#include <stdint.h>

// Returns the instruction size in bytes (always 4).
int disasm_arm(uint32_t addr, uint32_t op, char *buf, size_t len);

// `next` is the halfword after `op`; a BL/BLX prefix+suffix pair is decoded as
// one instruction. Returns the number of bytes consumed (2 or 4).
int disasm_thumb(uint32_t addr, uint16_t op, uint16_t next, char *buf, size_t len);

#endif
