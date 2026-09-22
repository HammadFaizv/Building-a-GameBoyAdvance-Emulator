#include "io_regs.h"

// Memory-mapped I/O register file (0x04000000-0x040003FE): DISPCNT, DISPSTAT, BGxCNT, interrupt registers, etc. and their write side effects.
//
// io.c, io.h

void io_init(void) {
    //TODO: implement
}

uint8_t io_read(uint32_t address) {
    //TODO: implement
    return 0;
}

void io_write(uint32_t address, uint8_t value) {
    //TODO: implement
}
