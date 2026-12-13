#include "cpu_ops.h"
#include "../memory/arm_bus.h"

static void arm_arith_set(arm_data_t op, uint64_t res, bool add) {
    if (op.rd == 15) {
        if (op.s) {
            arm_spsr_to_cpsr();
            arm_r15_align();
            arm_load_pipe();
            arm_check_irq();
        } else {
            arm_r15_align();
            arm_load_pipe();
        }
    } else if (op.s) {
        arm_setn(res);
        arm_setz(res);

        if (add) {
            arm_addc(res);
            arm_addv(op.lhs, op.rhs, res);
        } else {
            arm_subc(res);
            arm_subv(op.lhs, op.rhs, res);
        }
    }
}

void arm_arith_add(arm_data_t op, bool adc) {
    uint64_t res  = op.lhs + op.rhs;
    if (adc) res += arm_flag_tst(ARM_C);

    arm_registers.reg[op.rd] = res;

    arm_arith_set(op, res, ARM_ARITH_ADD);
}

static void arm_arith_subtract(arm_data_t op, bool sbc, bool rev) {
    if (rev) {
        uint64_t tmp = op.lhs;

        op.lhs = op.rhs;
        op.rhs = tmp;
    }

    uint64_t res  = op.lhs - op.rhs;
    if (sbc) res -= !arm_flag_tst(ARM_C);

    arm_registers.reg[op.rd] = res;

    arm_arith_set(op, res, ARM_ARITH_SUB);
}

void arm_arith_rsb(arm_data_t op) {
    arm_arith_subtract(op, ARM_ARITH_NO_C, ARM_ARITH_REVERSE);
}

void arm_arith_rsc(arm_data_t op) {
    arm_arith_subtract(op, ARM_ARITH_CARRY, ARM_ARITH_REVERSE);
}

void arm_arith_sbc(arm_data_t op) {
    arm_arith_subtract(op, ARM_ARITH_CARRY, ARM_ARITH_NO_REV);
}

void arm_arith_sub(arm_data_t op) {
    arm_arith_subtract(op, ARM_ARITH_NO_C, ARM_ARITH_NO_REV);
}

void arm_arith_cmn(arm_data_t op) {
    arm_arith_set(op, op.lhs + op.rhs, ARM_ARITH_ADD);
}

void arm_arith_cmp(arm_data_t op) {
    arm_arith_set(op, op.lhs - op.rhs, ARM_ARITH_SUB);
}

//==========Logic/Shift============
void arm_logic_set(arm_data_t op, uint32_t res) {
    if (op.rd == 15) {
        if (op.s) {
            arm_spsr_to_cpsr();
            arm_r15_align();
            arm_load_pipe();
            arm_check_irq();
        } else {
            arm_r15_align();
            arm_load_pipe();
        }
    } else if (op.s) {
        arm_setn(res);
        arm_setz(res);

        arm_flag_set(ARM_C, op.cout);
    }
}

void arm_logic(arm_data_t op, arm_logic_e inst) {
    uint32_t res = 0;

    switch (inst) {
        case AND: res = op.lhs &  op.rhs; break;
        case BIC: res = op.lhs & ~op.rhs; break;
        case EOR: res = op.lhs ^  op.rhs; break;
        case ORN: res = op.lhs | ~op.rhs; break;
        case ORR: res = op.lhs |  op.rhs; break;

        case MVN:   res = ~op.rhs; break;
        case SHIFT: res =  op.rhs; break;
    }

    arm_registers.reg[op.rd] = res;

    arm_logic_set(op, res);
}

void arm_asr(arm_data_t op) {
    uint32_t value = op.lhs;
    unsigned shift = (uint8_t)op.rhs;
    op.cout = arm_flag_tst(ARM_C);
    if (shift) {
        if (shift > 32) shift = 32;
        op.cout = (value >> (shift - 1)) & 1;
        value = (int64_t)(int32_t)value >> shift;
    }
    arm_registers.reg[op.rd] = value;
    arm_logic_set(op, value);
}

void arm_lsl(arm_data_t op) {
    uint64_t val = op.lhs;
    uint8_t sh = op.rhs;

    bool c = arm_flag_tst(ARM_C);

    op.rhs = val;
    op.cout = c;

    if (sh > 32) {
        op.rhs = 0;
        op.cout = 0;
    } else if (sh) {
        op.rhs = val << sh;
        op.cout = val & (1u << (32 - sh));
    }

    arm_registers.reg[op.rd] = op.rhs;

    arm_logic_set(op, op.rhs);
}

void arm_lsr(arm_data_t op) {
    uint64_t val = op.lhs;
    uint8_t sh = op.rhs;

    bool c = arm_flag_tst(ARM_C);

    op.rhs = val;
    op.cout = c;

    if (sh > 32) {
        op.rhs = 0;
        op.cout = 0;
    } else if (sh) {
        op.rhs = val >> sh;
        op.cout = val & (1u << (sh - 1));
    }

    arm_registers.reg[op.rd] = op.rhs;

    arm_logic_set(op, op.rhs);
}

void arm_ror(arm_data_t op) {
    uint64_t val = op.lhs;
    uint8_t sh = op.rhs;

    bool c = arm_flag_tst(ARM_C);

    op.rhs = val;
    op.cout = c;

    if (sh) {
        sh &= 0x1f;
        if (sh == 0) sh = 32;

        op.rhs = ROR(val, sh);
        op.cout = val & (1u << (sh - 1));
    }

    arm_registers.reg[op.rd] = op.rhs;

    arm_logic_set(op, op.rhs);
}

void arm_count_zeros(uint8_t rd) {
    uint8_t rm = arm_op & 0xf;
    uint32_t m = arm_registers.reg[rm];
    uint32_t i, cnt = 32;

    for (i = 0; i < 32; i++) {
        if (m & (1 << i)) cnt = i ^ 0x1f;
    }

    arm_registers.reg[rd] = cnt;
}

void arm_logic_teq(arm_data_t op) {
    arm_logic_set(op, op.lhs ^ op.rhs);
}

void arm_logic_tst(arm_data_t op) {
    arm_logic_set(op, op.lhs & op.rhs);
}

//=============Multiply================
static void arm_mpy_inc_cycles(uint64_t rhs, bool u) {
    uint32_t m1 = rhs & 0xffffff00;
    uint32_t m2 = rhs & 0xffff0000;
    uint32_t m3 = rhs & 0xff000000;

    if      (m1 == 0 || (!u && m1 == 0xffffff00))
        arm_cycles += 1;
    else if (m2 == 0 || (!u && m2 == 0xffff0000))
        arm_cycles += 2;
    else if (m3 == 0 || (!u && m3 == 0xff000000))
        arm_cycles += 3;
    else
        arm_cycles += 4;

    arm_cycles_s_to_n();
}

void arm_mpy_add(arm_mpy_t op) {
    uint32_t a = arm_registers.reg[op.ra];

    uint32_t res = a + op.lhs * op.rhs;

    arm_registers.reg[op.rd] = res;

    if (op.s) {
        arm_setn(res);
        arm_setz(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles++;
}

void arm_mpy(arm_mpy_t op) {
    uint32_t res = op.lhs * op.rhs;

    arm_registers.reg[op.rd] = res;

    if (op.s) {
        arm_setn(res);
        arm_setz(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);
}

void arm_mpy_smla__(arm_mpy_t op, bool m, bool n) {
    if (m) op.lhs >>= 16;
    if (n) op.rhs >>= 16;

    int64_t l = (int16_t)op.lhs;
    int64_t r = (int16_t)op.rhs;

    int64_t res = arm_registers.reg[op.ra] + l * r;

    arm_registers.reg[op.rd] = res;

    int32_t d = arm_registers.reg[op.rd];

    if (d != res) arm_flag_set(ARM_Q, true);

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles++;
}

void arm_mpy_smlal(arm_mpy_t op) {
    int64_t l = (int32_t)op.lhs;
    int64_t r = (int32_t)op.rhs;

    int64_t a = arm_registers.reg[op.ra];
    int64_t d = arm_registers.reg[op.rd];

    a |= d << 32;

    int64_t res = a + l * r;

    arm_registers.reg[op.ra] = res;
    arm_registers.reg[op.rd] = res >> 32;

    if (op.s) {
        arm_setn64(res);
        arm_setz64(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles += 2;
}

void arm_mpy_smlal__(arm_mpy_t op, bool m, bool n) {
    if (m) op.lhs >>= 16;
    if (n) op.rhs >>= 16;

    int64_t l = (int16_t)op.lhs;
    int64_t r = (int16_t)op.rhs;

    int64_t a = arm_registers.reg[op.ra];
    int64_t d = arm_registers.reg[op.rd];

    a |= d << 32;

    int64_t res = a + l * r;

    arm_registers.reg[op.ra] = res;
    arm_registers.reg[op.rd] = res >> 32;

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles += 2;
}

void arm_mpy_smlaw_(arm_mpy_t op, bool m) {
    if (m) op.lhs >>= 16;

    int64_t l = (int16_t)op.lhs;
    int64_t a = arm_registers.reg[op.ra];

    int64_t res = (a << 16) + l * op.rhs;

    arm_registers.reg[op.rd] = res >> 16;

    int32_t d = (int32_t)arm_registers.reg[op.rd];

    if (d != res) arm_flag_set(ARM_Q, true);

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles++;
}

void arm_mpy_smul(arm_mpy_t op, bool m, bool n) {
    if (m) op.lhs >>= 16;
    if (n) op.rhs >>= 16;

    int64_t l = (int16_t)op.lhs;
    int64_t r = (int16_t)op.rhs;

    int64_t res = l * r;

    arm_registers.reg[op.rd] = res;

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);
}

void arm_mpy_smull(arm_mpy_t op) {
    int64_t l = (int32_t)op.lhs;
    int64_t r = (int32_t)op.rhs;

    int64_t res = l * r;

    arm_registers.reg[op.ra] = res;
    arm_registers.reg[op.rd] = res >> 32;

    if (op.s) {
        arm_setn64(res);
        arm_setz64(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);

    arm_cycles++;
}

void arm_mpy_smulw_(arm_mpy_t op, bool m) {
    if (m) op.lhs >>= 16;

    int64_t res =  (int16_t)op.lhs * op.rhs;

    arm_registers.reg[op.rd] = res >> 16;

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_SIGNED);
}

void arm_mpy_umlal(arm_mpy_t op) {
    uint64_t l = op.lhs;
    uint64_t r = op.rhs;

    uint64_t a = arm_registers.reg[op.ra];
    uint64_t d = arm_registers.reg[op.rd];

    a |= d << 32;

    uint64_t res = a + l * r;

    arm_registers.reg[op.ra] = res;
    arm_registers.reg[op.rd] = res >> 32;

    if (op.s) {
        arm_setn64(res);
        arm_setz64(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_UNSIGN);

    arm_cycles += 2;
}

void arm_mpy_umull(arm_mpy_t op) {
    uint64_t l = op.lhs;
    uint64_t r = op.rhs;

    uint64_t res = l * r;

    arm_registers.reg[op.ra] = res;
    arm_registers.reg[op.rd] = res >> 32;

    if (op.s) {
        arm_setn64(res);
        arm_setz64(res);
    }

    arm_mpy_inc_cycles(op.rhs, ARM_MPY_UNSIGN);

    arm_cycles++;
}

uint32_t arm_memio_reg_get(uint8_t reg) {
    if (reg == 15)
        return arm_registers.reg[15] + 4;
    else
        return arm_registers.reg[reg];
}

void arm_memio_ldm(arm_memio_t op) {
    uint8_t i;

    arm_registers.reg[op.rn] += op.disp;

    for (i = 0; i < 16; i++) {
        if (op.regs & (1 << i)) {
            arm_registers.reg[i] = arm_readWord_sq(op.addr);

            op.addr += 4;
        }
    }

    if (op.regs & 0x8000) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldm_usr(arm_memio_t op) {
    if (arm_op & 0x8000) {
        arm_memio_ldm(op);
        arm_spsr_to_cpsr();
        arm_check_irq();
    } else {
        int8_t mode = arm_registers.cpsr & 0x1f;

        arm_mode_set(ARM_USR);
        arm_memio_ldm(op);
        arm_mode_set(mode);
    }
}

void arm_memio_stm(arm_memio_t op) {
    bool first = true;
    uint8_t i;

    for (i = 0; i < 16; i++) {
        if (op.regs & (1 << i)) {
            arm_writeWord_sq(op.addr, arm_memio_reg_get(i));

            if (first) {
                arm_registers.reg[op.rn] += op.disp;

                first = false;
            }

            op.addr += 4;
        }
    }

    arm_cycles_s_to_n();
}

void arm_memio_stm_usr(arm_memio_t op) {
    int8_t mode = arm_registers.cpsr & 0x1f;

    arm_mode_set(ARM_USR);
    arm_memio_stm(op);
    arm_mode_set(mode);
}

static void arm_memio_writeback(arm_memio_t op) {
    if (op.writeback) arm_registers.reg[op.rn] = op.writeback_value;
}

void arm_memio_ldr(arm_memio_t op) {
    uint32_t value = arm_readWord_nsq(op.addr);
    arm_memio_writeback(op);
    arm_registers.reg[op.rt] = value;

    if (op.rt == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldrb(arm_memio_t op) {
    uint32_t value = arm_readByte_nsq(op.addr);
    arm_memio_writeback(op);
    arm_registers.reg[op.rt] = value;

    if (op.rt == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldrh(arm_memio_t op) {
    uint32_t value = arm_readHalfWord_nsq(op.addr);
    arm_memio_writeback(op);
    arm_registers.reg[op.rt] = value;

    if (op.rt == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldrsb(arm_memio_t op) {
    int32_t value = (int8_t)arm_readByte_nsq(op.addr);
    arm_memio_writeback(op);

    arm_registers.reg[op.rt] = value;

    if (op.rt == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldrsh(arm_memio_t op) {
    uint32_t raw = arm_readHalfWord_nsq(op.addr);
    int32_t value = op.addr & 1 ? (int8_t)raw : (int16_t)raw;
    arm_memio_writeback(op);

    arm_registers.reg[op.rt] = value;

    if (op.rt == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_ldrd(arm_memio_t op) {
    uint32_t low = arm_readWord_nsq(op.addr);
    uint32_t high = arm_readWord_sq(op.addr + 4);
    arm_memio_writeback(op);
    arm_registers.reg[op.rt] = low;
    arm_registers.reg[op.rt2] = high;

    if (op.rt2 == 15) {
        arm_r15_align();
        arm_load_pipe();
    }

    arm_cycles++;

    arm_cycles_s_to_n();
}

void arm_memio_str(arm_memio_t op) {
    arm_writeWord_nsq(op.addr, arm_memio_reg_get(op.rt));
    arm_memio_writeback(op);

    arm_cycles_s_to_n();
}

void arm_memio_strb(arm_memio_t op) {
    arm_writeByte_nsq(op.addr, arm_memio_reg_get(op.rt));
    arm_memio_writeback(op);

    arm_cycles_s_to_n();
}

void arm_memio_strh(arm_memio_t op) {
    arm_writeHalfWord_nsq(op.addr, arm_memio_reg_get(op.rt));
    arm_memio_writeback(op);

    arm_cycles_s_to_n();
}

void arm_memio_strd(arm_memio_t op) {
    arm_writeWord_nsq(op.addr + 0, arm_memio_reg_get(op.rt));
    arm_writeWord_sq(op.addr + 4, arm_memio_reg_get(op.rt2));
    arm_memio_writeback(op);

    arm_cycles_s_to_n();
}

static void arm_memio_load_usr(arm_memio_t op, arm_size_e size) {
    int8_t mode = arm_registers.cpsr & 0x1f;

    arm_mode_set(ARM_USR);

    switch (size) {
        case BYTE:  arm_memio_ldrb(op); break;
        case HWORD: arm_memio_ldrh(op); break;
        case WORD:  arm_memio_ldr(op);  break;
        case DWORD: arm_memio_ldrd(op); break;
    }

    arm_mode_set(mode);
}

static void arm_memio_store_usr(arm_memio_t op, arm_size_e size) {
    int8_t mode = arm_registers.cpsr & 0x1f;

    arm_mode_set(ARM_USR);

    switch (size) {
        case BYTE:  arm_memio_strb(op); break;
        case HWORD: arm_memio_strh(op); break;
        case WORD:  arm_memio_str(op);  break;
        case DWORD: arm_memio_strd(op); break;
    }

    arm_mode_set(mode);
}

void arm_memio_ldrbt(arm_memio_t op) {
    arm_memio_load_usr(op, BYTE);
}

void arm_memio_strbt(arm_memio_t op) {
    arm_memio_store_usr(op, BYTE);
}
