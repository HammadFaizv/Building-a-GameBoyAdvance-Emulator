#ifndef GBA_IO_IO_REGS_H
#define GBA_IO_IO_REGS_H

/*
 * Memory-mapped I/O register file (0x04000000-0x040003FE): DISPCNT, DISPSTAT, BGxCNT, interrupt registers, etc. and their write side effects.
 *
 * io.c, io.h
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Reset all I/O registers to power-on values.
void io_init(void);

//Read one byte from an I/O register.
uint8_t io_read(uint32_t address);

//Write one byte to an I/O register, applying any side effects.
void io_write(uint32_t address, uint8_t value);

#endif
