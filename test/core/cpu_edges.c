/* Tests CPU shift boundaries/carry, rotated immediates, arithmetic flags,
 * pipeline reload/alignment, PC+12 register operands and load/store writeback
 * overlap. Calls real decoders/executors using allocated emulator RAM, with
 * table-driven expected results; no ROM, BIOS image or SDL window is needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/core/cpu_arm.c"
#include "../../src/core/cpu_thumb.h"

static void reset(void) {
    memset(&arm_registers, 0, sizeof(arm_registers));
    arm_registers.cpsr = ARM_SYS | ARM_C;
    arm_registers.reg[15] = 0x03000008;
    memset(iwram, 0, 0x8000); arm_cycles = 0; pipe_reload = false;
}
int main(void) {
    arm_init(); reset();
    unsigned shifts[] = {0, 1, 31, 32, 33, 64, 255};
    uint32_t values[] = {0, 1, 0x80000000, 0x87654321, UINT32_MAX};
    for (unsigned c = 0; c < 2; c++)
    for (unsigned v = 0; v < 5; v++) for (unsigned n = 0; n < 7; n++) {
        unsigned sh = shifts[n]; uint32_t value = values[v];
        for (unsigned type = 0; type < 4; type++) {
            arm_registers.reg[0] = value; arm_registers.reg[1] = sh;
            arm_flag_set(ARM_C, c);
            arm_shifter_t result = arm_data_regr(0, type, 1);
            uint32_t expected = value; bool carry = c;
            // Reference uses single-bit steps rather than decoder formulas.
            for (unsigned k = 0; k < sh; k++) {
                if (type == 0) { carry = expected >> 31; expected <<= 1; }
                else if (type == 1) { carry = expected & 1; expected >>= 1; }
                else if (type == 2) { carry = expected & 1; expected = (expected >> 1) | (expected & 0x80000000); }
                else { carry = expected & 1; expected = (expected >> 1) | ((uint32_t)carry << 31); }
            }
            assert(result.val == expected && result.cout == carry);
            arm_data_t op = {.lhs=value, .rhs=sh, .rd=2, .s=true};
            void (*ops[])(arm_data_t) = {arm_lsl, arm_lsr, arm_asr, arm_ror};
            arm_flag_set(ARM_C, c); ops[type](op);
            assert(arm_registers.reg[2] == expected && arm_flag_tst(ARM_C) == carry);
        }
    }
    reset(); arm_op = 7;
    assert(arm_data_imm_op().cout); // Zero rotation preserves incoming C.
    assert(ROR(0x12345678, 0) == 0x12345678 && ROR(1, 32) == 1);
    arm_registers.reg[1] = 1;
    arm_shifter_t pc = arm_data_regr(15, 0, 1);
    assert(pc.val == 0x06000018);
    arm_op = (15 << 16) | (1 << 8);
    assert(arm_data_regr_op().lhs == 0x0300000c);
    arm_data_t add = {.lhs=0x7fffffff, .rhs=1, .rd=0, .s=true};
    arm_arith_add(add, false); assert(arm_flag_tst(ARM_V) && arm_flag_tst(ARM_N));
    add.lhs = UINT32_MAX; add.rhs = 0; arm_flag_set(ARM_C, true);
    arm_arith_add(add, true); assert(arm_registers.reg[0] == 0 && arm_flag_tst(ARM_C) && arm_flag_tst(ARM_Z));
    add.lhs = 0x80000000; add.rhs = 1; arm_arith_sub(add);
    assert(arm_registers.reg[0] == 0x7fffffff && arm_flag_tst(ARM_V));
    reset(); arm_registers.reg[0] = 0x03000100;
    arm_writeWord(0x03000100, 0x12345678);
    arm_op = 0xe4900004; // LDR r0,[r0],#4: loaded value wins writeback.
    arm_ldr_imm(); assert(arm_registers.reg[0] == 0x12345678);
    reset(); arm_registers.reg[0] = 0x03000100;
    arm_op = 0xe4800004; // STR r0,[r0],#4: store the original base.
    arm_str_imm(); assert(arm_readWord(0x03000100) == 0x03000100);
    assert(arm_registers.reg[0] == 0x03000104);
    arm_registers.reg[15] = 0x03000103; arm_r15_align();
    assert(arm_registers.reg[15] == 0x03000100);
    arm_load_pipe(); assert(pipe_reload && arm_registers.reg[15] == 0x03000108);
    arm_flag_set(ARM_T, true); arm_registers.reg[15] = 0x03000103;
    arm_r15_align(); assert(arm_registers.reg[15] == 0x03000102);
    // Real fetch/decode execution preserves flags on Thumb logical operations.
    reset(); arm_flag_set(ARM_T, true);
    arm_op = 0x4008; // AND r0,r1.
    arm_registers.reg[0] = 3; arm_registers.reg[1] = 1;
    thumb_proc[arm_op >> 5]();
    assert(arm_registers.reg[0] == 1 && arm_flag_tst(ARM_C));
    reset(); arm_pipe[0] = 0xe2800001; // ADD r0,r0,#1.
    arm_pipe[1] = 0xe1a00000;
    arm_exec(1);
    assert(arm_registers.reg[0] == 1 && arm_registers.reg[15] == 0x0300000c);
    assert(arm_cycles == 0);
    reset(); arm_registers.reg[1] = 0x03000100;
    arm_writeWord(0x03000100, 0x03000203);
    arm_op = 0xe591f000; arm_ldr_imm(); // LDR pc,[r1], align and refill.
    assert(arm_registers.reg[15] == 0x03000208 && pipe_reload);
    arm_uninit(); puts("CPU edge tests passed");
}
