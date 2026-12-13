#include "cpu_arm.h"
#include "cpu_ops.h"
#include "cpu.h"
#include "../memory/arm_bus.h"

void (*arm_proc[2][4096])();

// Arithmetic, logic/shift, multiply and memory-access execution now live in
// cpu_ops.c, shared with cpu_thumb.c. This file keeps only the ARM-specific
// 32-bit instruction field decoders and the arm_proc[] opcode table.

//==========Op Decode============
static arm_data_t arm_data_imm_op() {
    uint32_t imm   = (arm_op >>  0) & 0xff;
    uint8_t  shift = (arm_op >>  7) & 0x1e;
    uint8_t  rd    = (arm_op >> 12) & 0xf;
    uint8_t  rn    = (arm_op >> 16) & 0xf;

    imm = ROR(imm, shift);

    arm_data_t op = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn],
        .rhs  = imm,
        .cout = shift ? (imm >> 31) : arm_flag_tst(ARM_C),
        .s    = SBIT(arm_op)
    };

    return op;
}

static arm_shifter_t arm_data_regi(uint8_t rm, uint8_t type, uint8_t imm) {
    arm_shifter_t out;

    out.val = arm_registers.reg[rm];
    out.cout = arm_flag_tst(ARM_C);

    uint32_t m = out.val;
    uint8_t c = out.cout;

    switch (type) {
        case 0: //LSL
            if (imm) {
                out.val = m << imm;
                out.cout = m & (1u << (32 - imm));
            }
            break;

        case 1: //LSR
        case 2: //ASR
            if (imm == 0) imm = 32;

            if (type == 2)
                out.val = (int64_t)((int32_t)m) >> imm;
            else
                out.val = (uint64_t)m >> imm;

            out.cout = m & (1u << (imm - 1));
            break;

        case 3: //ROR
            if (imm) {
                out.val = ROR(m, imm);
                out.cout = m & (1u << (imm - 1));
            } else { //RRX
                out.val = ROR((m & ~1) | c, 1);
                out.cout = m & 1;
            }
            break;
    }

    return out;
}

static arm_data_t arm_data_regi_op() {
    uint8_t rm   = (arm_op >>  0) & 0xf;
    uint8_t type = (arm_op >>  5) & 0x3;
    uint8_t imm  = (arm_op >>  7) & 0x1f;
    uint8_t rd   = (arm_op >> 12) & 0xf;
    uint8_t rn   = (arm_op >> 16) & 0xf;

    arm_shifter_t shift = arm_data_regi(rm, type, imm);

    arm_data_t op = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn],
        .rhs  = shift.val,
        .cout = shift.cout,
        .s    = SBIT(arm_op)
    };

    return op;
}

static arm_shifter_t arm_data_regr(uint8_t rm, uint8_t type, uint8_t rs) {
    arm_shifter_t out;

    out.val = arm_registers.reg[rm];
    out.cout = arm_flag_tst(ARM_C);

    if (rm == 15) out.val += 4;

    uint8_t sh = arm_registers.reg[rs];

    uint32_t m = out.val; // PC includes the extra register-shift cycle.
    if (sh) {
        switch (type) {
            case 0: // LSL
                out.val = sh < 32 ? m << sh : 0;
                out.cout = sh <= 32 && ((m >> (32 - sh)) & 1);
                break;
            case 1: // LSR
                out.val = sh < 32 ? m >> sh : 0;
                out.cout = sh <= 32 && ((m >> (sh - 1)) & 1);
                break;
            case 2: // ASR
                out.val = (int64_t)(int32_t)m >> (sh < 32 ? sh : 32);
                out.cout = (m >> (sh < 32 ? sh - 1 : 31)) & 1;
                break;
            case 3: // ROR: a nonzero multiple of 32 preserves the value.
                out.val = ROR(m, sh);
                out.cout = out.val >> 31;
                break;
        }
    }

    arm_cycles++;

    arm_cycles_s_to_n();

    return out;
}

static arm_data_t arm_data_regr_op() {
    uint8_t rm   = (arm_op >>  0) & 0xf;
    uint8_t type = (arm_op >>  5) & 0x3;
    uint8_t rs   = (arm_op >>  8) & 0xf;
    uint8_t rd   = (arm_op >> 12) & 0xf;
    uint8_t rn   = (arm_op >> 16) & 0xf;

    arm_shifter_t shift = arm_data_regr(rm, type, rs);

    arm_data_t data = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn] + (rn == 15 ? 4 : 0),
        .rhs  = shift.val,
        .cout = shift.cout,
        .s    = SBIT(arm_op)
    };

    return data;
}

//=============Multiply================
static arm_mpy_t arm_mpy_op() {
    uint8_t rn = (arm_op >>  0) & 0xf;
    uint8_t rm = (arm_op >>  8) & 0xf;
    uint8_t ra = (arm_op >> 12) & 0xf;
    uint8_t rd = (arm_op >> 16) & 0xf;
    bool    s  = (arm_op >> 20) & 0x1;

    arm_mpy_t op = {
        .lhs = arm_registers.reg[rn],
        .rhs = arm_registers.reg[rm],
        .ra  = ra,
        .rd  = rd,
        .s   = s
    };

    return op;
}

//=======PSR=============
static void arm_psr_to_reg(arm_psr_t op) {
    if (op.r) {
        arm_spsr_get(&arm_registers.reg[op.rd]);
    } else {
        if ((arm_registers.cpsr & 0x1f) == ARM_USR)
            arm_registers.reg[op.rd] = arm_registers.cpsr & USR_MASK;
        else
            arm_registers.reg[op.rd] = arm_registers.cpsr & PRIV_MASK;
    }
}

static void arm_reg_to_psr(arm_psr_t op) {
    uint32_t spsr = 0;
    uint32_t mask = 0;

    if (op.mask & 1) mask  = 0x000000ff;
    if (op.mask & 2) mask |= 0x0000ff00;
    if (op.mask & 4) mask |= 0x00ff0000;
    if (op.mask & 8) mask |= 0xff000000;

    uint32_t sec_msk;

    if ((arm_registers.cpsr & 0x1f) == ARM_USR)
        sec_msk = USR_MASK;
    else
        sec_msk = PRIV_MASK;

    if (op.r) sec_msk |= STATE_MASK;

    mask &= sec_msk;

    op.psr &= mask;

    if (op.r) {
        arm_spsr_get(&spsr);
        arm_spsr_set((spsr & ~mask) | op.psr);
    } else {
        int8_t curr = arm_registers.cpsr & 0x1f;
        int8_t mode = op.psr     & 0x1f;

        arm_registers.cpsr &= ~mask;
        arm_registers.cpsr |= op.psr;

        arm_regs_to_bank(curr);
        arm_bank_to_regs(mode);

        arm_check_irq();
    }
}

static arm_psr_t arm_mrs_op() {
    arm_psr_t op = {
        .rd = (arm_op >> 12) & 0xf,
        .r  = (arm_op >> 22) & 0x1
    };

    return op;
}

static arm_psr_t arm_msr_imm_op() {
    arm_data_t data = arm_data_imm_op();

    arm_psr_t op = {
        .psr  = data.rhs,
        .mask = (arm_op >> 16) & 0xf,
        .r    = (arm_op >> 22) & 0x1
    };

    return op;
}

static arm_psr_t arm_msr_reg_op() {
    uint8_t rm   = (arm_op >>  0) & 0xf;
    uint8_t mask = (arm_op >> 16) & 0xf;
    bool    r    = (arm_op >> 22) & 0x1;

    arm_psr_t op = {
        .psr  = arm_registers.reg[rm],
        .mask = mask,
        .r    = r
    };

    return op;
}

//==========memory op decoding================
static arm_memio_t arm_memio_mult_op() {
    uint16_t regs = (arm_op >>  0) & 0xffff;
    uint8_t  rn   = (arm_op >> 16) & 0xf;
    bool     w    = (arm_op >> 21) & 0x1;
    bool     u    = (arm_op >> 23) & 0x1;
    bool     p    = (arm_op >> 24) & 0x1;

    uint8_t i, cnt = 0;

    for (i = 0; i < 16; i++) {
        if (regs & (1 << i)) cnt += 4;
    }

    arm_memio_t op = {
        .regs = regs,
        .rn   = rn,
        .addr = arm_registers.reg[rn] & ~3
    };

    if (!u)     op.addr -= cnt;
    if (u == p) op.addr += 4;

    if (w) {
        if (u)
            op.disp =  cnt;
        else
            op.disp = -cnt;
    } else {
        op.disp = 0;
    }

    return op;
}

static arm_memio_t arm_memio_imm_op() {
    uint16_t imm = (arm_op >>  0) & 0xfff;
    uint8_t  rt  = (arm_op >> 12) & 0xf;
    uint8_t  rn  = (arm_op >> 16) & 0xf;
    bool     w   = (arm_op >> 21) & 0x1;
    bool     u   = (arm_op >> 23) & 0x1;
    bool     p   = (arm_op >> 24) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .addr = arm_registers.reg[rn]
    };

    if (rn == 15) op.addr &= ~3;

    int32_t disp;

    if (u)
        disp =  imm;
    else
        disp = -imm;

    if (p)       op.addr     += disp;
    op.rn = rn;
    op.writeback = !p || w;
    op.writeback_value = arm_registers.reg[rn] + disp;

    return op;
}

static arm_memio_t arm_memio_reg_op() {
    uint8_t rm   = (arm_op >>  0) & 0xf;
    uint8_t type = (arm_op >>  5) & 0x3;
    uint8_t imm  = (arm_op >>  7) & 0x1f;
    uint8_t rt   = (arm_op >> 12) & 0xf;
    uint8_t rn   = (arm_op >> 16) & 0xf;
    bool    w    = (arm_op >> 21) & 0x1;
    bool    u    = (arm_op >> 23) & 0x1;
    bool    p    = (arm_op >> 24) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .addr = arm_registers.reg[rn]
    };

    if (rn == 15) op.addr &= ~3;

    arm_shifter_t shift = arm_data_regi(rm, type, imm);

    int32_t disp;

    if (u)
        disp =  shift.val;
    else
        disp = -shift.val;

    if (p)       op.addr     += disp;
    op.rn = rn;
    op.writeback = !p || w;
    op.writeback_value = arm_registers.reg[rn] + disp;

    return op;
}

static arm_memio_t arm_memio_immt_op() {
    uint32_t imm = (arm_op >>  0) & 0xfff;
    uint8_t  rt  = (arm_op >> 12) & 0xf;
    uint8_t  rn  = (arm_op >> 16) & 0xf;
    bool     u   = (arm_op >> 23) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .addr = arm_registers.reg[rn]
    };

    op.rn = rn;
    op.writeback = true;
    op.writeback_value = u ? arm_registers.reg[rn] + imm
                           : arm_registers.reg[rn] - imm;

    return op;
}

static arm_memio_t arm_memio_regt_op() {
    uint8_t rm   = (arm_op >>  0) & 0xf;
    uint8_t type = (arm_op >>  5) & 0x3;
    uint8_t imm  = (arm_op >>  7) & 0x1f;
    uint8_t rt   = (arm_op >> 12) & 0xf;
    uint8_t rn   = (arm_op >> 16) & 0xf;
    bool    u    = (arm_op >> 23) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .addr = arm_registers.reg[rn]
    };

    arm_shifter_t shift = arm_data_regi(rm, type, imm);

    op.rn = rn;
    op.writeback = true;
    op.writeback_value = u ? arm_registers.reg[rn] + shift.val
                           : arm_registers.reg[rn] - shift.val;

    return op;
}

static arm_memio_t arm_memio_immdh_op() {
    uint8_t  rt  = (arm_op >> 12) & 0xf;
    uint8_t  rn  = (arm_op >> 16) & 0xf;
    bool     w   = (arm_op >> 21) & 0x1;
    bool     u   = (arm_op >> 23) & 0x1;
    bool     p   = (arm_op >> 24) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .rt2  = rt | 1,
        .addr = arm_registers.reg[rn]
    };

    if (rn == 15) op.addr &= ~3;

    uint16_t imm;
    int32_t disp;

    imm  = (arm_op >> 0) & 0xf;
    imm |= (arm_op >> 4) & 0xf0;

    if (u)
        disp =  imm;
    else
        disp = -imm;

    if (p)       op.addr     += disp;
    op.rn = rn;
    op.writeback = !p || w;
    op.writeback_value = arm_registers.reg[rn] + disp;

    return op;
}

static arm_memio_t arm_memio_regdh_op() {
    uint8_t rm = (arm_op >>  0) & 0xf;
    uint8_t rt = (arm_op >> 12) & 0xf;
    uint8_t rn = (arm_op >> 16) & 0xf;
    bool    w  = (arm_op >> 21) & 0x1;
    bool    u  = (arm_op >> 23) & 0x1;
    bool    p  = (arm_op >> 24) & 0x1;

    arm_memio_t op = {
        .rt   = rt,
        .rt2  = rt | 1,
        .addr = arm_registers.reg[rn]
    };

    if (rn == 15) op.addr &= ~3;

    int32_t disp;

    if (u)
        disp =  arm_registers.reg[rm];
    else
        disp = -arm_registers.reg[rm];

    if (p)       op.addr     += disp;
    op.rn = rn;
    op.writeback = !p || w;
    op.writeback_value = arm_registers.reg[rn] + disp;

    return op;
}

//============parallel arithmetic==============
static void arm_parith_qadd(arm_parith_t op) {
    int64_t lhs = op.lhs.word;
    int64_t rhs = op.rhs.word;

    arm_registers.reg[op.rd] = arm_ssatq(lhs + rhs);
}

static void arm_parith_qsub(arm_parith_t op) {
    int64_t lhs = op.lhs.word;
    int64_t rhs = op.rhs.word;

    arm_registers.reg[op.rd] = arm_ssatq(lhs - rhs);
}

static void arm_parith_qdadd(arm_parith_t op) {
    int64_t lhs = op.lhs.word;
    int64_t rhs = op.rhs.word;

    int32_t doubled = arm_ssatq(rhs << 1);

    arm_registers.reg[op.rd] = arm_ssatq(lhs + doubled);
}

static void arm_parith_qdsub(arm_parith_t op) {
    int64_t lhs = op.lhs.word;
    int64_t rhs = op.rhs.word;

    int32_t doubled = arm_ssatq(rhs << 1);

    arm_registers.reg[op.rd] = arm_ssatq(lhs - doubled);
}

static arm_parith_t arm_parith_op() {
    uint8_t rm = (arm_op >>  0) & 0xf;
    uint8_t rd = (arm_op >> 12) & 0xf;
    uint8_t rn = (arm_op >> 16) & 0xf;

    arm_parith_t op = {
        .lhs.word = arm_registers.reg[rm],
        .rhs.word = arm_registers.reg[rn],
        .rd    = rd
    };

    return op;
}

//=======================some wrapper inst============
//Add with Carry
static void arm_adc_imm() {
    arm_arith_add(arm_data_imm_op(), ARM_ARITH_CARRY);
}

static void arm_adc_regi() {
    arm_arith_add(arm_data_regi_op(), ARM_ARITH_CARRY);
}

static void arm_adc_regr() {
    arm_arith_add(arm_data_regr_op(), ARM_ARITH_CARRY);
}

//Add
static void arm_add_imm() {
    arm_arith_add(arm_data_imm_op(), ARM_ARITH_NO_C);
}

static void arm_add_regi() {
    arm_arith_add(arm_data_regi_op(), ARM_ARITH_NO_C);
}

static void arm_add_regr() {
    arm_arith_add(arm_data_regr_op(), ARM_ARITH_NO_C);
}


//And
static void arm_and_imm() {
    arm_logic(arm_data_imm_op(), AND);
}

static void arm_and_regi() {
    arm_logic(arm_data_regi_op(), AND);
}

static void arm_and_regr() {
    arm_logic(arm_data_regr_op(), AND);
}


//Bit Shift (ASR, LSL, ...)
static void arm_shift_imm() {
    arm_logic(arm_data_regi_op(), SHIFT);
}

static void arm_shift_reg() {
    arm_logic(arm_data_regr_op(), SHIFT);
}

//Branch
static void arm_b() {
    int32_t imm = arm_op;

    imm <<= 8;
    imm >>= 6;

    arm_registers.reg[15] += imm;

    arm_load_pipe();
}

//Bit Clear
static void arm_bic_imm() {
    arm_logic(arm_data_imm_op(), BIC);
}

static void arm_bic_regi() {
    arm_logic(arm_data_regi_op(), BIC);
}

static void arm_bic_regr() {
    arm_logic(arm_data_regr_op(), BIC);
}

//Breakpoint
void arm_bkpt() {
    arm_int(ARM_VEC_PABT, ARM_ABT);
}

//Branch with Link
static void arm_bl() {
    int32_t imm = arm_op;

    imm <<= 8;
    imm >>= 6;

    arm_registers.reg[14] =  arm_registers.reg[15] - ARM_WORD_SZ;
    arm_registers.reg[15] = (arm_registers.reg[15] & ~3) + imm;

    arm_load_pipe();
}

//Branch with Link and Exchange
static void arm_blx_imm() {
    int32_t imm = arm_op;

    imm <<= 8;
    imm >>= 6;

    imm |= (arm_op >> 23) & 2;

    arm_flag_set(ARM_T, true);

    arm_registers.reg[14]  = arm_registers.reg[15] - ARM_WORD_SZ;
    arm_registers.reg[15] += imm;

    arm_load_pipe();
}

static void arm_blx_reg() {
    uint8_t rm = arm_op & 0xf;

    arm_registers.reg[14] = arm_registers.reg[15] - ARM_WORD_SZ;
    arm_registers.reg[15] = arm_registers.reg[rm];

    arm_interwork();
}

//Branch and Exchange
static void arm_bx() {
    uint8_t rm = arm_op & 0xf;

    arm_registers.reg[15] = arm_registers.reg[rm];

    arm_interwork();
}

//Coprocessor Data Processing
static void arm_cdp() {
    //No coprocessors used
}

static void arm_cdp2() {
    //No coprocessors used
}

//Count Leading Zeros
static void arm_clz() {
    arm_count_zeros((arm_op >> 12) & 0xf);
}

//Compare Negative
static void arm_cmn_imm() {
    arm_arith_cmn(arm_data_imm_op());
}

static void arm_cmn_regi() {
    arm_arith_cmn(arm_data_regi_op());
}

static void arm_cmn_regr() {
    arm_arith_cmn(arm_data_regr_op());
}

//Compare
static void arm_cmp_imm() {
    arm_arith_cmp(arm_data_imm_op());
}

static void arm_cmp_regi() {
    arm_arith_cmp(arm_data_regi_op());
}

static void arm_cmp_regr() {
    arm_arith_cmp(arm_data_regr_op());
}

//Exclusive Or
static void arm_xor_imm() {
    arm_logic(arm_data_imm_op(), EOR);
}

static void arm_xor_regi() {
    arm_logic(arm_data_regi_op(), EOR);
}

static void arm_xor_regr() {
    arm_logic(arm_data_regr_op(), EOR);
}

//Load Coprocessor
static void arm_ldc() {
    //No coprocessors used
}

static void arm_ldc2() {
    //No coprocessors used
}

//Load Multiple
static void arm_ldm() {
    arm_memio_ldm(arm_memio_mult_op());
}

static void arm_ldm_usr() {
    arm_memio_ldm_usr(arm_memio_mult_op());
}

//Load Register
static void arm_ldr_imm() {
    arm_memio_ldr(arm_memio_imm_op());
}

static void arm_ldr_reg() {
    arm_memio_ldr(arm_memio_reg_op());
}

//Load Register Byte
static void arm_ldrb_imm() {
    arm_memio_ldrb(arm_memio_imm_op());
}

static void arm_ldrb_reg() {
    arm_memio_ldrb(arm_memio_reg_op());
}

//Load Register Byte Unprivileged
static void arm_ldrbt_imm() {
    arm_memio_ldrbt(arm_memio_immt_op());
}

static void arm_ldrbt_reg() {
    arm_memio_ldrbt(arm_memio_regt_op());
}

//Load Register Dual
static void arm_ldrd_imm() {
    arm_memio_ldrd(arm_memio_immdh_op());
}

static void arm_ldrd_reg() {
    arm_memio_ldrd(arm_memio_regdh_op());
}

//Load Register Halfword
static void arm_ldrh_imm() {
    arm_memio_ldrh(arm_memio_immdh_op());
}

static void arm_ldrh_reg() {
    arm_memio_ldrh(arm_memio_regdh_op());
}

//Load Register Signed Byte
static void arm_ldrsb_imm() {
    arm_memio_ldrsb(arm_memio_immdh_op());
}

static void arm_ldrsb_reg() {
    arm_memio_ldrsb(arm_memio_regdh_op());
}

//Load Register Signed Halfword
static void arm_ldrsh_imm() {
    arm_memio_ldrsh(arm_memio_immdh_op());
}

static void arm_ldrsh_reg() {
    arm_memio_ldrsh(arm_memio_regdh_op());
}

//Move to Coprocessor from Register
static void arm_mcr() {
    //No coprocessors used
}

static void arm_mcr2() {
    //No coprocessors used
}

//Move to Coprocessor from Two Registers
static void arm_mcrr() {
    //No coprocessors used
}

static void arm_mcrr2() {
    //No coprocessors used
}

//Multiply Add
static void arm_mla() {
    arm_mpy_add(arm_mpy_op());
}

//Move
static void arm_mov_imm12() {
    arm_data_t op = arm_data_imm_op();

    arm_registers.reg[op.rd] = op.rhs;

    arm_logic_set(op, op.rhs);
}

//Move to Register from Coprocessor
static void arm_mrc() {
    //No coprocessors used
}

static void arm_mrc2() {
    //No coprocessors used
}

//Move to Two Registers from Coprocessor
static void arm_mrrc() {
    //No coprocessors used
}

static void arm_mrrc2() {
    //No coprocessors used
}

//Move to Register from Status
static void arm_mrs() {
    arm_psr_to_reg(arm_mrs_op());
}

//Move to Status from Register (also NOP/SEV)
static void arm_msr_imm() {
    arm_reg_to_psr(arm_msr_imm_op());
}

static void arm_msr_reg() {
    arm_reg_to_psr(arm_msr_reg_op());
}

//Multiply
static void arm_mul() {
    arm_mpy(arm_mpy_op());
}

//Move Not
static void arm_mvn_imm() {
    arm_logic(arm_data_imm_op(), MVN);
}

static void arm_mvn_regi() {
    arm_logic(arm_data_regi_op(), MVN);
}

static void arm_mvn_regr() {
    arm_logic(arm_data_regr_op(), MVN);
}

//Or
static void arm_orr_imm() {
    arm_logic(arm_data_imm_op(), ORR);
}

static void arm_orr_regi() {
    arm_logic(arm_data_regi_op(), ORR);
}

static void arm_orr_regr() {
    arm_logic(arm_data_regr_op(), ORR);
}

//Preload Data
static void arm_pld_imm() {
    //Performance oriented instruction, just ignore
}

static void arm_pld_reg() {
    //Performance oriented instruction, just ignore
}

//Saturating Add
static void arm_qadd() {
    arm_parith_qadd(arm_parith_op());
}

//Saturating Double and Add
static void arm_qdadd() {
    arm_parith_qdadd(arm_parith_op());
}

//Saturating Double and Subtract
static void arm_qdsub() {
    arm_parith_qdsub(arm_parith_op());
}

//Saturating Subtract
static void arm_qsub() {
    arm_parith_qsub(arm_parith_op());
}

//Reverse Subtract
static void arm_rsb_imm() {
    arm_arith_rsb(arm_data_imm_op());
}

static void arm_rsb_regi() {
    arm_arith_rsb(arm_data_regi_op());
}

static void arm_rsb_regr() {
    arm_arith_rsb(arm_data_regr_op());
}

//Reverse Subtract with Carry
static void arm_rsc_imm() {
    arm_arith_rsc(arm_data_imm_op());
}

static void arm_rsc_regi() {
    arm_arith_rsc(arm_data_regi_op());
}

static void arm_rsc_regr() {
    arm_arith_rsc(arm_data_regr_op());
}

//Subtract with Carry
static void arm_sbc_imm() {
    arm_arith_sbc(arm_data_imm_op());
}

static void arm_sbc_regi() {
    arm_arith_sbc(arm_data_regi_op());
}

static void arm_sbc_regr() {
    arm_arith_sbc(arm_data_regr_op());
}

//Signed Multiply Accumulate
static void arm_smla__() {
    bool m = (arm_op >> 5) & 1;
    bool n = (arm_op >> 6) & 1;

    arm_mpy_smla__(arm_mpy_op(), m, n);
}

//Signed Multiply Accumulate Long
static void arm_smlal() {
    arm_mpy_smlal(arm_mpy_op());
}

//Signed Multiply Accumulate Long (Halfwords)
static void arm_smlal__() {
    bool m = (arm_op >> 5) & 1;
    bool n = (arm_op >> 6) & 1;

    arm_mpy_smlal__(arm_mpy_op(), m, n);
}

//Signed Multiply Accumulate Word by Halfword
static void arm_smlaw_() {
    arm_mpy_smlaw_(arm_mpy_op(), (arm_op >> 6) & 1);
}

//Signed Multiply
static void arm_smul() {
    bool m = (arm_op >> 5) & 1;
    bool n = (arm_op >> 6) & 1;

    arm_mpy_smul(arm_mpy_op(), m, n);
}

//Signed Multiply Long
static void arm_smull() {
    arm_mpy_smull(arm_mpy_op());
}

//Signed Multiply Word by Halfword
static void arm_smulw_() {
    arm_mpy_smulw_(arm_mpy_op(), (arm_op >> 6) & 1);
}

//Store Coprocessor
static void arm_stc() {
    //No coprocessors used
}

static void arm_stc2() {
    //No coprocessors used
}

//Store Multiple
static void arm_stm() {
    arm_memio_stm(arm_memio_mult_op());
}

static void arm_stm_usr() {
    arm_memio_stm_usr(arm_memio_mult_op());
}

//Store Register
static void arm_str_imm() {
    arm_memio_str(arm_memio_imm_op());
}
static void arm_str_reg() {
    arm_memio_str(arm_memio_reg_op());
}
//Store Register Byte
static void arm_strb_imm() {
    arm_memio_strb(arm_memio_imm_op());
}
static void arm_strb_reg() {
    arm_memio_strb(arm_memio_reg_op());
}
//Store Register Byte Unprivileged
static void arm_strbt_imm() {
    arm_memio_strbt(arm_memio_immt_op());
}
static void arm_strbt_reg() {
    arm_memio_strbt(arm_memio_regt_op());
}
//Store Register Dual
static void arm_strd_imm() {
    arm_memio_strd(arm_memio_immdh_op());
}
static void arm_strd_reg() {
    arm_memio_strd(arm_memio_regdh_op());
}
//Store Register Halfword
static void arm_strh_imm() {
    arm_memio_strh(arm_memio_immdh_op());
}
static void arm_strh_reg() {
    arm_memio_strh(arm_memio_regdh_op());
}

//Subtract
static void arm_sub_imm() {
    arm_arith_sub(arm_data_imm_op());
}

static void arm_sub_regi() {
    arm_arith_sub(arm_data_regi_op());
}

static void arm_sub_regr() {
    arm_arith_sub(arm_data_regr_op());
}

//Supervisor Call
static void arm_svc() {
    arm_int(ARM_VEC_SVC, ARM_SVC);
}
//Swap
static void arm_swp() {
    uint8_t rt2 = (arm_op >>  0) & 0xf;
    uint8_t rt  = (arm_op >> 12) & 0xf;
    uint8_t rn  = (arm_op >> 16) & 0xf;
    bool    b   = (arm_op >> 22) & 0x1;

    uint32_t val;

    if (b)
        val = arm_readByte_nsq(arm_registers.reg[rn]);
    else
        val = arm_readWord_nsq(arm_registers.reg[rn]);

    if (b)
        arm_writeByte_nsq(arm_registers.reg[rn], arm_registers.reg[rt2]);
    else
        arm_writeWord_nsq(arm_registers.reg[rn], arm_registers.reg[rt2]);

    arm_registers.reg[rt] = val;

    arm_cycles++;
}

//Test Equivalence
static void arm_teq_imm() {
    arm_logic_teq(arm_data_imm_op());
}

static void arm_teq_regi() {
    arm_logic_teq(arm_data_regi_op());
}

static void arm_teq_regr() {
    arm_logic_teq(arm_data_regr_op());
}

//Test
static void arm_tst_imm() {
    arm_logic_tst(arm_data_imm_op());
}

static void arm_tst_regi() {
    arm_logic_tst(arm_data_regi_op());
}

static void arm_tst_regr() {
    arm_logic_tst(arm_data_regr_op());
}

//Unsigned Multiply Accumulate Long
static void arm_umlal() {
    arm_mpy_umlal(arm_mpy_op());
}

//Unsigned Multiply Long
static void arm_umull() {
    arm_mpy_umull(arm_mpy_op());
}

//======================decode==========================
void arm_proc_fill(void (**arr)(void), void (*proc)(void), int32_t size) {
    int32_t i;

    for (i = 0; i < size; i++) {
        arr[i] = proc;
    }
}

void arm_proc_set(void (**arr)(), void (*proc)(), uint32_t op, uint32_t mask, int32_t bits) {
    //Bits you need on op needs to be set 1 on mask
    int32_t i, j;
    int32_t zbits = 0;
    int32_t zpos[bits];

    for (i = 0; i < bits; i++) {
        if ((mask & (1 << i)) == 0) zpos[zbits++] = i;
    }

    for (i = 0; i < (1 << zbits); i++) {
        op &= mask;

        for (j = 0; j < zbits; j++) {
            op |= ((i >> j) & 1) << zpos[j];
        }

        arr[op] = proc;
    }
}

void arm_proc_init() {
    //Format 27:20,7:4
    arm_proc_fill(arm_proc[0], arm_und, 4096);
    arm_proc_fill(arm_proc[1], arm_und, 4096);

    //Conditional
    arm_proc_set(arm_proc[0], arm_adc_imm,    0b001010100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_adc_regi,   0b000010100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_adc_regr,   0b000010100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_add_imm,    0b001010000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_add_regi,   0b000010000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_add_regr,   0b000010000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_and_imm,    0b001000000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_and_regi,   0b000000000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_and_regr,   0b000000000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_shift_imm,  0b000110100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_shift_reg,  0b000110100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_b,          0b101000000000, 0b111100000000, 12);
    arm_proc_set(arm_proc[0], arm_bic_imm,    0b001111000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_bic_regi,   0b000111000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_bic_regr,   0b000111000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_bkpt,       0b000100100111, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_bl,         0b101100000000, 0b111100000000, 12);
    arm_proc_set(arm_proc[0], arm_blx_reg,    0b000100100011, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_bx,         0b000100100001, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_cdp,        0b111000000000, 0b111100000001, 12);
    arm_proc_set(arm_proc[0], arm_clz,        0b000101100001, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_cmn_imm,    0b001101110000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_cmn_regi,   0b000101110000, 0b111111110001, 12);
    arm_proc_set(arm_proc[0], arm_cmn_regr,   0b000101110001, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_cmp_imm,    0b001101010000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_cmp_regi,   0b000101010000, 0b111111110001, 12);
    arm_proc_set(arm_proc[0], arm_cmp_regr,   0b000101010001, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_xor_imm,    0b001000100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_xor_regi,   0b000000100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_xor_regr,   0b000000100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_ldc,        0b110000010000, 0b111000010000, 12);
    arm_proc_set(arm_proc[0], arm_ldm,        0b100000010000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_ldm_usr,    0b100001010000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_ldr_imm,    0b010000010000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_ldr_reg,    0b011000010000, 0b111001010001, 12);
    arm_proc_set(arm_proc[0], arm_ldrb_imm,   0b010001010000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_ldrb_reg,   0b011001010000, 0b111001010001, 12);
    arm_proc_set(arm_proc[0], arm_ldrbt_imm,  0b010001110000, 0b111101110000, 12);
    arm_proc_set(arm_proc[0], arm_ldrbt_reg,  0b011001110000, 0b111101110001, 12);
    arm_proc_set(arm_proc[0], arm_ldrd_imm,   0b000001001101, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrd_reg,   0b000000001101, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrh_imm,   0b000001011011, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrh_reg,   0b000000011011, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrsb_imm,  0b000001011101, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrsb_reg,  0b000000011101, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrsh_imm,  0b000001011111, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_ldrsh_reg,  0b000000011111, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_mcr,        0b111000000001, 0b111100010001, 12);
    arm_proc_set(arm_proc[0], arm_mcrr,       0b110001000000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_mla,        0b000000101001, 0b111111101111, 12);
    arm_proc_set(arm_proc[0], arm_mov_imm12,  0b001110100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_mrc,        0b111000010001, 0b111100010001, 12);
    arm_proc_set(arm_proc[0], arm_mrrc,       0b110001010000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_mrs,        0b000100000000, 0b111110111111, 12);
    arm_proc_set(arm_proc[0], arm_msr_imm,    0b001100100000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_msr_reg,    0b000100100000, 0b111110111111, 12);
    arm_proc_set(arm_proc[0], arm_mul,        0b000000001001, 0b111111101111, 12);
    arm_proc_set(arm_proc[0], arm_mvn_imm,    0b001111100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_mvn_regi,   0b000111100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_mvn_regr,   0b000111100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_orr_imm,    0b001110000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_orr_regi,   0b000110000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_orr_regr,   0b000110000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_qadd,       0b000100000101, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_qdadd,      0b000101000101, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_qdsub,      0b000101100101, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_qsub,       0b000100100101, 0b111111111111, 12);
    arm_proc_set(arm_proc[0], arm_rsb_imm,    0b001001100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_rsb_regi,   0b000001100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_rsb_regr,   0b000001100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_rsc_imm,    0b001011100000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_rsc_regi,   0b000011100000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_rsc_regr,   0b000011100001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_sbc_imm,    0b001011000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_sbc_regi,   0b000011000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_sbc_regr,   0b000011000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_smla__,     0b000100001000, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_smlal,      0b000011101001, 0b111111101111, 12);
    arm_proc_set(arm_proc[0], arm_smlal__,    0b000101001000, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_smlaw_,     0b000100101000, 0b111111111011, 12);
    arm_proc_set(arm_proc[0], arm_smul,       0b000101101000, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_smull,      0b000011001001, 0b111111101111, 12);
    arm_proc_set(arm_proc[0], arm_smulw_,     0b000100101010, 0b111111111011, 12);
    arm_proc_set(arm_proc[0], arm_stc,        0b110000000000, 0b111000010000, 12);
    arm_proc_set(arm_proc[0], arm_stm,        0b100000000000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_stm_usr,    0b100001000000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_str_imm,    0b010000000000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_str_reg,    0b011000000000, 0b111001010001, 12);
    arm_proc_set(arm_proc[0], arm_strb_imm,   0b010001000000, 0b111001010000, 12);
    arm_proc_set(arm_proc[0], arm_strb_reg,   0b011001000000, 0b111001010001, 12);
    arm_proc_set(arm_proc[0], arm_strbt_imm,  0b010001100000, 0b111101110000, 12);
    arm_proc_set(arm_proc[0], arm_strbt_reg,  0b011001100000, 0b111101110001, 12);
    arm_proc_set(arm_proc[0], arm_strd_imm,   0b000001001111, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_strd_reg,   0b000000001111, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_strh_imm,   0b000001001011, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_strh_reg,   0b000000001011, 0b111001011111, 12);
    arm_proc_set(arm_proc[0], arm_sub_imm,    0b001001000000, 0b111111100000, 12);
    arm_proc_set(arm_proc[0], arm_sub_regi,   0b000001000000, 0b111111100001, 12);
    arm_proc_set(arm_proc[0], arm_sub_regr,   0b000001000001, 0b111111101001, 12);
    arm_proc_set(arm_proc[0], arm_svc,        0b111100000000, 0b111100000000, 12);
    arm_proc_set(arm_proc[0], arm_swp,        0b000100001001, 0b111110111111, 12);
    arm_proc_set(arm_proc[0], arm_teq_imm,    0b001100110000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_teq_regi,   0b000100110000, 0b111111110001, 12);
    arm_proc_set(arm_proc[0], arm_teq_regr,   0b000100110001, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_tst_imm,    0b001100010000, 0b111111110000, 12);
    arm_proc_set(arm_proc[0], arm_tst_regi,   0b000100010000, 0b111111110001, 12);
    arm_proc_set(arm_proc[0], arm_tst_regr,   0b000100010001, 0b111111111001, 12);
    arm_proc_set(arm_proc[0], arm_umlal,      0b000010101001, 0b111111101111, 12);
    arm_proc_set(arm_proc[0], arm_umull,      0b000010001001, 0b111111101111, 12);

    //Unconditional
    arm_proc_set(arm_proc[1], arm_blx_imm,    0b101000000000, 0b111000000000, 12);
    arm_proc_set(arm_proc[1], arm_cdp2,       0b111000000000, 0b111100000001, 12);
    arm_proc_set(arm_proc[1], arm_ldc2,       0b110000010000, 0b111000010000, 12);
    arm_proc_set(arm_proc[1], arm_mcr2,       0b111000000001, 0b111100010001, 12);
    arm_proc_set(arm_proc[1], arm_mcrr2,      0b110001000000, 0b111111110000, 12);
    arm_proc_set(arm_proc[1], arm_mrc2,       0b111000010001, 0b111100010001, 12);
    arm_proc_set(arm_proc[1], arm_mrrc2,      0b110001010000, 0b111111110000, 12);
    arm_proc_set(arm_proc[1], arm_pld_imm,    0b010101010000, 0b111101110000, 12);
    arm_proc_set(arm_proc[1], arm_pld_reg,    0b011101010000, 0b111101110000, 12);
    arm_proc_set(arm_proc[1], arm_stc2,       0b110000000000, 0b111000010000, 12);
}