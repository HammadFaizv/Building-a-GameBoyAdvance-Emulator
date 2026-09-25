#ifndef ARM_MEMORY_H
#define ARM_MEMORY_H

/*
 * Unified memory bus: dispatches CPU reads/writes to BIOS, EWRAM, IWRAM, I/O, palette, VRAM, OAM, ROM or backup memory by address, and models wait-state cycle costs.
 *
 * arm_mem.c, arm_mem.h (bus dispatch/wait-state portions)
 *
 */

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "../core/cpu.h"

extern uint8_t *bios;
extern uint8_t *wram;
extern uint8_t *iwram;
extern uint8_t *pram;
extern uint8_t *vram;
extern uint8_t *oam;
extern uint8_t *rom;
extern uint8_t *eeprom;
extern uint8_t *sram;
extern uint8_t *flash;

extern uint32_t flash_bank;
extern bool flash_used;
extern bool eeprom_used;

extern uint32_t palette[0x200];
extern uint32_t bios_op;
extern int64_t cart_rom_size;
extern uint32_t cart_rom_mask;
extern uint16_t eeprom_idx;

typedef enum {
    NON_SEQ,
    SEQUENTIAL
} access_type_e;

uint8_t arm_readByte(uint32_t address);
uint32_t arm_readHalfWord(uint32_t address);
uint32_t arm_readWord(uint32_t address);
uint8_t arm_readByte_nsq(uint32_t address);
uint32_t arm_readHalfWord_nsq(uint32_t address);
uint32_t arm_readWord_nsq(uint32_t address);
uint8_t arm_readByte_sq(uint32_t address);
uint32_t arm_readHalfWord_sq(uint32_t address);
uint32_t arm_readWord_sq(uint32_t address);

void arm_writeByte(uint32_t address, uint8_t value);
void arm_writeHalfWord(uint32_t address, uint16_t value);
void arm_writeWord(uint32_t address, uint32_t value);
void arm_writeByte_nsq(uint32_t address, uint8_t value);
void arm_writeHalfWord_nsq(uint32_t address, uint16_t value);
void arm_writeWord_nsq(uint32_t address, uint32_t value);
void arm_writeByte_sq(uint32_t address, uint8_t value);
void arm_writeHalfWord_sq(uint32_t address, uint16_t value);
void arm_writeWord_sq(uint32_t address, uint32_t value);

#endif
