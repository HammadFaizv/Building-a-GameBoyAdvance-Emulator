#ifndef GBA_MEMORY_BACKUP_H
#define GBA_MEMORY_BACKUP_H

/*
 * Cartridge backup/save memory: SRAM, Flash (64KB/128KB) and EEPROM emulation, ROM-signature save-type autodetection, and .sav load/save.
 *
 */

#include <stdint.h>
#include <stdbool.h>

//Scan the ROM for EEPROM_V/SRAM_V/FLASH_V signature strings to determine the backup type before the first load.
void backup_detect_type();

//Load the .sav file of rom.
void backup_load_mem(const char *path);

//Save the memory buffer.
void backup_save_mem(const char *path);

#endif
