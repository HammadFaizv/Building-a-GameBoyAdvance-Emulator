#ifndef GBA_MEMORY_BUS_H
#define GBA_MEMORY_BUS_H

/*
 * Unified memory bus: dispatches CPU reads/writes to BIOS, EWRAM, IWRAM, I/O, palette, VRAM, OAM, ROM or backup memory by address, and models wait-state cycle costs.
 *
 * arm_mem.c, arm_mem.h (bus dispatch/wait-state portions)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Allocate the address-space backing buffers.
void bus_init(void);

//Release the address-space backing buffers.
void bus_uninit(void);

//Read one byte from the given address.
uint8_t bus_read8(uint32_t address);

//Read one halfword from the given address.
uint16_t bus_read16(uint32_t address);

//Read one word from the given address.
uint32_t bus_read32(uint32_t address);

//Write one byte to the given address.
void bus_write8(uint32_t address, uint8_t value);

//Write one halfword to the given address.
void bus_write16(uint32_t address, uint16_t value);

//Write one word to the given address.
void bus_write32(uint32_t address, uint32_t value);

//Return the extra wait-state cycles for accessing `address`.
uint8_t bus_wait_states(uint32_t address, bool sequential);

#endif
