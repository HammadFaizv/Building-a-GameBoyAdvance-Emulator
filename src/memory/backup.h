#ifndef GBA_MEMORY_BACKUP_H
#define GBA_MEMORY_BACKUP_H

/*
 * Cartridge backup/save memory: SRAM, Flash (64KB/128KB) and EEPROM emulation, ROM-signature save-type autodetection, and .sav load/save.
 *
 * arm_mem.c (backup_load_mem, backup_save_mem, flash_*, eeprom_* and backup_detect_type)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Allocate SRAM/Flash/EEPROM buffers.
void backup_init(void);

//Scan the ROM for EEPROM_V/SRAM_V/FLASH_V signature strings to determine the backup type before the first load.
void backup_detect_type(const uint8_t *rom, int64_t rom_size);

//Load the .sav file matching the detected backup type.
void backup_load(const char *path);

//Save the buffer matching the detected backup type.
void backup_save(const char *path);

//Read a byte from the active backup chip (SRAM/Flash) at `address`.
uint8_t backup_read(uint32_t address);

//Write a byte to the active backup chip (SRAM/Flash) at `address`.
void backup_write(uint32_t address, uint8_t value);

#endif
