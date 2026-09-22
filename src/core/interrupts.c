#include "interrupts.h"

// Exception/interrupt entry: reset, undefined instruction, SWI, prefetch abort, IRQ and FIQ vectoring, plus IRQ request checking against IE/IF/IME.
//
// arm.c (arm_int, arm_check_irq, arm_reset)

void cpu_exception(uint32_t vector_address, uint8_t mode) {
    //TODO: implement
}

void cpu_check_irq(void) {
    //TODO: implement
}

void cpu_request_irq(uint16_t irq_flag) {
    //TODO: implement
}
