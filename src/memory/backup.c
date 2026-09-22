#include "backup.h"

// Cartridge backup/save memory: SRAM, Flash (64KB/128KB) and EEPROM emulation, ROM-signature save-type autodetection, and .sav load/save.
//
// arm_mem.c (backup_load_mem, backup_save_mem, flash_*, eeprom_* and backup_detect_type)

void backup_init(void) {
    //TODO: implement
}

void backup_detect_type(const uint8_t *rom, int64_t rom_size) {
    //TODO: implement
}

void backup_load(const char *path) {
    //TODO: implement
}

void backup_save(const char *path) {
    //TODO: implement
}

uint8_t backup_read(uint32_t address) {
    //TODO: implement
    return 0;
}

void backup_write(uint32_t address, uint8_t value) {
    //TODO: implement
}
