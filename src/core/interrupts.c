#include "interrupts.h"
#include "../debug/debugger.h"

// Exception/interrupt entry: reset, undefined instruction, SWI, prefetch abort, IRQ and FIQ vectoring, plus IRQ request checking against IE/IF/IME.

void arm_int(uint32_t address, int8_t mode) {
    uint32_t cpsr = arm_registers.cpsr;

    arm_mode_set(mode);
    arm_spsr_set(cpsr);

    //Set FIQ Disable flag based on exception
    if (address == ARM_VEC_FIQ ||
        address == ARM_VEC_RESET)
        arm_flag_set(ARM_F, true);

    /*
     * Adjust PC based on exception
     *
     * Exc  ARM  Thumb
     * DA   $+8  $+8
     * FIQ  $+4  $+4
     * IRQ  $+4  $+4
     * PA   $+4  $+4
     * UND  $+4  $+2
     * SVC  $+4  $+2
     */
    if (address == ARM_VEC_UND ||
        address == ARM_VEC_SVC) {
        if (arm_in_thumb())
            arm_registers.reg[15] -= 2;
        else
            arm_registers.reg[15] -= 4;
    }

    if (address == ARM_VEC_FIQ ||
        address == ARM_VEC_IRQ ||
        address == ARM_VEC_PABT) {
        if (arm_in_thumb())
            arm_registers.reg[15] -= 0;
        else
            arm_registers.reg[15] -= 4;
    }

    arm_flag_set(ARM_T, false);
    arm_flag_set(ARM_I, true);

    arm_registers.reg[14] = arm_registers.reg[15];
    arm_registers.reg[15] = address;

    arm_load_pipe();

    if (dbg_enabled) dbg_on_exception(address);
}

void arm_check_irq() {
    if (!arm_flag_tst(ARM_I) &&
        (int_enb_m.w & 1) &&
        (int_enb.w & int_ack.w))
        arm_int(ARM_VEC_IRQ, ARM_IRQ);
}

void arm_reset() {
    arm_int(ARM_VEC_RESET, ARM_SVC);
}

//Undefined
void arm_und() {
    arm_int(ARM_VEC_UND, ARM_UND);
}