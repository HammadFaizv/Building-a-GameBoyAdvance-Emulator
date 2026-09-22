#include "bus.h"

// Unified memory bus: dispatches CPU reads/writes to BIOS, EWRAM, IWRAM, I/O, palette, VRAM, OAM, ROM or backup memory by address, and models wait-state cycle costs.
//
// arm_mem.c, arm_mem.h (bus dispatch/wait-state portions)

void bus_init(void) {
    //TODO: implement
}

void bus_uninit(void) {
    //TODO: implement
}

uint8_t bus_read8(uint32_t address) {
    //TODO: implement
    return 0;
}

uint16_t bus_read16(uint32_t address) {
    //TODO: implement
    return 0;
}

uint32_t bus_read32(uint32_t address) {
    //TODO: implement
    return 0;
}

void bus_write8(uint32_t address, uint8_t value) {
    //TODO: implement
}

void bus_write16(uint32_t address, uint16_t value) {
    //TODO: implement
}

void bus_write32(uint32_t address, uint32_t value) {
    //TODO: implement
}

uint8_t bus_wait_states(uint32_t address, bool sequential) {
    //TODO: implement
    return 0;
}
