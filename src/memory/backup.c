#include <string.h>
#include "backup.h"
#include "arm_bus.h"

// Cartridge backup/save memory: SRAM, Flash (64KB/128KB) and EEPROM emulation, ROM-signature save-type autodetection, and .sav load/save.
//
// arm_mem.c (backup_load_mem, backup_save_mem, flash_*, eeprom_* and backup_detect_type)

static bool rom_contains(const char *needle) {
    size_t needle_len = strlen(needle);

    int64_t i;
    for (i = 0; i <= cart_rom_size - (int64_t)needle_len; i++) {
        if (memcmp(rom + i, needle, needle_len) == 0) return true;
    }
    return false;
}

void backup_detect_type() {
    if (rom_contains("EEPROM_V")) {
        eeprom_used = true;
    } else if (rom_contains("FLASH512_V") || rom_contains("FLASH_V") || rom_contains("FLASH1M_V")) {
        flash_used = true;
    }
}

void backup_load_mem(const char *path) {
    backup_detect_type();

    FILE *f = fopen(path, "rb");
    if(!f) return;

    if (flash_used) fread(flash,  1, 0x20000, f);
    else if (eeprom_used) fread(eeprom, 1, 0x2000,  f);
    else fread(sram,   1, 0x10000, f);

    fclose(f);
}

void backup_save_mem(const char *path) {
    FILE *f = fopen(path, "wb");
    if(!f) return;
    if(flash_used) fwrite(flash, 1, 0x20000, f);
    else if(eeprom_used) fwrite(eeprom, 1, 0x2000, f);
    else fwrite(sram, 1, 0x10000, f);
    fclose(f);
}
