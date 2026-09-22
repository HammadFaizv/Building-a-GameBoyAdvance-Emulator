#include "cpu.h"

// CPU core state: registers, CPSR/SPSR, mode banking, pipeline, and the top-level fetch/decode/execute dispatch loop.
//
// arm.c, arm.h (register/mode/flag/pipeline portions)

void cpu_init(void) {
    //TODO: implement
}

void cpu_uninit(void) {
    //TODO: implement
}

void cpu_reset(void) {
    //TODO: implement
}

void cpu_exec(uint32_t cycles) {
    //TODO: implement
}

bool cpu_in_thumb(void) {
    //TODO: implement
    return false;
}

void cpu_mode_set(uint8_t mode) {
    //TODO: implement
}

void cpu_flag_set(uint32_t flag, bool value) {
    //TODO: implement
}

bool cpu_flag_test(uint32_t flag) {
    //TODO: implement
    return false;
}

void cpu_load_pipeline(void) {
    //TODO: implement
}
