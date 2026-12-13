#include "cpu_thumb.h"
#include "cpu_ops.h"
#include "cpu_arm.h"
#include "../memory/arm_bus.h"

void (*thumb_proc[2048])();

//===============thumb decode op==================
static arm_data_t t16_data_imm3_op() {
    uint8_t rd  = (arm_op >> 0) & 0x7;
    uint8_t rn  = (arm_op >> 3) & 0x7;
    uint8_t imm = (arm_op >> 6) & 0x7;

    arm_data_t op  = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn],
        .rhs  = imm,
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_imm8_op() {
    uint8_t imm = (arm_op >> 0) & 0xff;
    uint8_t rdn = (arm_op >> 8) & 0x7;

    arm_data_t op = {
        .rd   = rdn,
        .lhs  = arm_registers.reg[rdn],
        .rhs  = imm,
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_rdn3_op() {
    uint8_t rdn = (arm_op >> 0) & 7;
    uint8_t rm  = (arm_op >> 3) & 7;

    arm_data_t op = {
        .rd   = rdn,
        .lhs  = arm_registers.reg[rdn],
        .rhs  = arm_registers.reg[rm],
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_neg_op() {
    uint8_t rd = (arm_op >> 0) & 7;
    uint8_t rm = (arm_op >> 3) & 7;

    arm_data_t op = {
        .rd   = rd,
        .lhs  = 0,
        .rhs  = arm_registers.reg[rm],
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_reg_op() {
    uint8_t rd = (arm_op >> 0) & 7;
    uint8_t rn = (arm_op >> 3) & 7;
    uint8_t rm = (arm_op >> 6) & 7;

    arm_data_t op = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn],
        .rhs  = arm_registers.reg[rm],
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_rdn4_op(bool s) {
    uint8_t rm = (arm_op >> 3) & 0xf;

    uint8_t rdn;

    rdn  = (arm_op >> 0) & 0x7;
    rdn |= (arm_op >> 4) & 0x8;

    arm_data_t op = {
        .rd   = rdn,
        .lhs  = arm_registers.reg[rdn],
        .rhs  = arm_registers.reg[rm],
        .cout = arm_flag_tst(ARM_C),
        .s    = s
    };

    return op;
}

static arm_data_t t16_data_imm7sp_op() {
    uint16_t imm = (arm_op & 0x7f) << 2;

    arm_data_t op = {
        .rd   = 13,
        .lhs  = arm_registers.reg[13],
        .rhs  = imm,
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}

static arm_data_t t16_data_imm8sp_op() {
    arm_data_t op = t16_data_imm8_op();

    op.lhs = arm_registers.reg[13];
    op.rhs <<= 2;
    op.s = false;

    return op;
}

static arm_data_t t16_data_imm8pc_op() {
    arm_data_t op = t16_data_imm8_op();

    op.lhs = arm_registers.reg[15] & ~3;
    op.rhs <<= 2;
    op.s = false;

    return op;
}

static arm_data_t t16_data_imm5_op(bool rsh) {
    uint8_t rd  = (arm_op >> 0) & 0x7;
    uint8_t rn  = (arm_op >> 3) & 0x7;
    uint8_t imm = (arm_op >> 6) & 0x1f;

    arm_data_t op = {
        .rd   = rd,
        .lhs  = arm_registers.reg[rn],
        .rhs  = (rsh && imm == 0 ? 32 : imm),
        .cout = arm_flag_tst(ARM_C),
        .s    = true
    };

    return op;
}


static arm_mpy_t t16_mpy_op() {
    uint8_t rdn = (arm_op >> 0) & 7;
    uint8_t rm  = (arm_op >> 3) & 7;

    arm_mpy_t op = {
        .rd   = rdn,
        .lhs  = arm_registers.reg[rdn],
        .rhs  = arm_registers.reg[rm],
        .s    = true
    };

    return op;
}


static arm_memio_t t16_memio_mult_op() {
    uint8_t regs = (arm_op >> 0) & 0xff;
    uint8_t rn   = (arm_op >> 8) & 0x7;

    uint8_t i, cnt = 0;

    for (i = 0; i < 8; i++) {
        if (regs & (1 << i)) cnt += 4;
    }

    arm_memio_t op = {
        .regs = regs,
        .rn   = rn,
        .addr = arm_registers.reg[rn] & ~3,
        .disp = cnt
    };

    return op;
}

static arm_memio_t t16_memio_imm5_op(int8_t step) {
    uint8_t rt  = (arm_op >> 0) & 0x7;
    uint8_t imm = (arm_op >> 6) & 0x1f;
    uint8_t rn  = (arm_op >> 3) & 0x7;

    uint32_t addr = arm_registers.reg[rn] + imm * step;

    arm_memio_t op = {
        .rt   = rt,
        .addr = addr
    };

    return op;
}

static arm_memio_t t16_memio_imm8sp_op() {
    uint16_t imm = (arm_op << 2) & 0x3fc;
    uint8_t  rt  = (arm_op >> 8) & 0x7;

    uint32_t addr = arm_registers.reg[13] + imm;

    arm_memio_t op = {
        .rt   = rt,
        .addr = addr
    };

    return op;
}

static arm_memio_t t16_memio_imm8pc_op() {
    uint16_t imm = (arm_op << 2) & 0x3fc;
    uint8_t  rt  = (arm_op >> 8) & 0x7;

    uint32_t addr = (arm_registers.reg[15] & ~3) + imm;

    arm_memio_t op = {
        .rt   = rt,
        .addr = addr
    };

    return op;
}
static arm_memio_t t16_memio_reg_op() {
    uint8_t rt = (arm_op >> 0) & 0x7;
    uint8_t rn = (arm_op >> 3) & 0x7;
    uint8_t rm = (arm_op >> 6) & 0x7;

    uint32_t addr = arm_registers.reg[rn] + arm_registers.reg[rm];

    arm_memio_t op = {
        .rt   = rt,
        .addr = addr
    };

    return op;
}

//============derivative op instr=============

//add with carry
static void t16_adc_rdn3() {
    arm_arith_add(t16_data_rdn3_op(), ARM_ARITH_CARRY);
}

//add
static void t16_add_imm3() {
    arm_arith_add(t16_data_imm3_op(), ARM_ARITH_NO_C);
}
static void t16_add_imm8() {
    arm_arith_add(t16_data_imm8_op(), ARM_ARITH_NO_C);
}
static void t16_add_reg() {
    arm_arith_add(t16_data_reg_op(), ARM_ARITH_NO_C);
}
static void t16_add_rdn4() {
    arm_arith_add(t16_data_rdn4_op(ARM_FLAG_KEEP), ARM_ARITH_NO_C);
}
static void t16_add_sp7() {
    arm_arith_add(t16_data_imm7sp_op(), ARM_ARITH_NO_C);
}
static void t16_add_sp8() {
    arm_arith_add(t16_data_imm8sp_op(), ARM_ARITH_NO_C);
}
static void t16_adr() {
    arm_arith_add(t16_data_imm8pc_op(), ARM_ARITH_NO_C);
}

//and
static void t16_and_rdn3() {
    arm_logic(t16_data_rdn3_op(), AND);
}

//bit shifts
//Arithmetic Shift Right
static void t16_asr_imm5() {
    arm_asr(t16_data_imm5_op(ARM_SHIFT_RIGHT));
}

static void t16_asr_rdn3() {
    arm_asr(t16_data_rdn3_op());
}


//Thumb Conditional Branches
static void t16_b_imm11() {
    int32_t imm = arm_op;

    imm <<= 21;
    imm >>= 20;

    arm_registers.reg[15] += imm;

    arm_load_pipe();
}
static void t16_b_imm8() {
    int32_t imm = arm_op;

    imm <<= 24;
    imm >>= 23;

    int8_t cond = (arm_op >> 8) & 0xf;

    if (arm_cond(cond)) {
        arm_registers.reg[15] += imm;

        arm_load_pipe();
    }
}

//bit clear
static void t16_bic_rdn3() {
    arm_logic(t16_data_rdn3_op(), BIC);
}

//breakpoint
void t16_bkpt() {
    arm_int(ARM_VEC_PABT, ARM_ABT);
}

//branch with link and exchange
static void t16_blx_lrimm();

static void t16_blx() {
    uint8_t rm = (arm_op >> 3) & 0xf;

    arm_registers.reg[14] = (arm_registers.reg[15] - ARM_HWORD_SZ) | 1;
    arm_registers.reg[15] =  arm_registers.reg[rm];

    arm_interwork();
}
static void t16_blx_h1() {
    t16_blx_lrimm();
    arm_interwork();
}
static void t16_blx_h2() {
    int32_t imm = arm_op;

    imm <<= 21;
    imm >>= 9;

    arm_registers.reg[14]  = arm_registers.reg[15];
    arm_registers.reg[14] += imm;
}
static void t16_blx_h3() {
    t16_blx_lrimm();
    arm_load_pipe();
}
static void t16_blx_lrimm() {
    uint32_t imm = arm_registers.reg[14];

    imm += (arm_op & 0x7ff) << 1;

    arm_registers.reg[14] = (arm_registers.reg[15] - ARM_HWORD_SZ) | 1;
    arm_registers.reg[15] = imm & ~1;
}
// branch ex
static void t16_bx() {
    uint8_t rm = (arm_op >> 3) & 0xf;

    arm_registers.reg[15] = arm_registers.reg[rm];

    arm_interwork();
}
//compare neg
static void t16_cmn_rdn3() {
    arm_arith_cmn(t16_data_rdn3_op());
}

// compare
static void t16_cmp_imm8() {
    arm_arith_cmp(t16_data_imm8_op());
}

static void t16_cmp_rdn3() {
    arm_arith_cmp(t16_data_rdn3_op());
}

static void t16_cmp_rdn4() {
    arm_arith_cmp(t16_data_rdn4_op(true));
}

// exor
static void t16_xor_rdn3() {
    arm_logic(t16_data_rdn3_op(), EOR);
}

// load multiple
static void t16_ldm() {
    arm_memio_ldm(t16_memio_mult_op());
}

// load register

static void t16_ldr_imm5() {
    arm_memio_ldr(t16_memio_imm5_op(ARM_WORD_SZ));
}

static void t16_ldr_sp8() {
    arm_memio_ldr(t16_memio_imm8sp_op());
}

static void t16_ldr_pc8() {
    arm_memio_ldr(t16_memio_imm8pc_op());
}

static void t16_ldr_reg() {
    arm_memio_ldr(t16_memio_reg_op());
}

//load register byte
static void t16_ldrb_imm5() {
    arm_memio_ldrb(t16_memio_imm5_op(ARM_BYTE_SZ));
}

static void t16_ldrb_reg() {
    arm_memio_ldrb(t16_memio_reg_op());
}
static void t16_ldrh_imm5() {
    arm_memio_ldrh(t16_memio_imm5_op(ARM_HWORD_SZ));
}
static void t16_ldrh_reg() {
    arm_memio_ldrh(t16_memio_reg_op());
}

static void t16_ldrsb_reg() {
    arm_memio_ldrsb(t16_memio_reg_op());
}
static void t16_ldrsh_reg() {
    arm_memio_ldrsh(t16_memio_reg_op());
}

//Logical Shift Left
static void t16_lsl_imm5() {
    arm_lsl(t16_data_imm5_op(ARM_SHIFT_LEFT));
}

static void t16_lsl_rdn3() {
    arm_lsl(t16_data_rdn3_op());
}

//Logical Shift Right
static void t16_lsr_imm5() {
    arm_lsr(t16_data_imm5_op(ARM_SHIFT_RIGHT));
}

static void t16_lsr_rdn3() {
    arm_lsr(t16_data_rdn3_op());
}

// move
static void t16_mov_imm() {
    uint8_t imm = (arm_op >> 0) & 0xff;
    uint8_t rd  = (arm_op >> 8) & 0x7;

    arm_registers.reg[rd] = imm;

    arm_setn(arm_registers.reg[rd]);
    arm_setz(arm_registers.reg[rd]);
}

static void t16_mov_rd4() {
    uint8_t rm = (arm_op >> 3) & 0xf;

    uint8_t rd;

    rd  = (arm_op >> 0) & 7;
    rd |= (arm_op >> 4) & 8;

    arm_registers.reg[rd] = arm_registers.reg[rm];

    if (rd == 15) {
        arm_registers.reg[rd] &= ~1;

        arm_load_pipe();
    }
}

static void t16_mov_rd3() {
    int8_t rd = (arm_op >> 0) & 7;
    int8_t rm = (arm_op >> 3) & 7;

    arm_registers.reg[rd] = arm_registers.reg[rm];

    arm_setn(arm_registers.reg[rd]);
    arm_setz(arm_registers.reg[rd]);
}

//multiply
static void t16_mul() {
    arm_mpy(t16_mpy_op());
}
//move not
static void t16_mvn_rdn3() {
    arm_logic(t16_data_rdn3_op(), MVN);
}

//or
static void t16_orr_rdn3() {
    arm_logic(t16_data_rdn3_op(), ORR);
}

//Pop
static void t16_pop() {
    uint16_t regs;

    regs  = (arm_op >> 0) & 0x00ff;
    regs |= (arm_op << 7) & 0x8000;

    uint8_t i;

    arm_registers.reg[13] &= ~3;

    for (i = 0; i < 16; i++) {
        if (regs & (1 << i)) {
            arm_registers.reg[i] = arm_readWord_sq(arm_registers.reg[13]);

            arm_registers.reg[13] += 4;
        }
    }

    if (regs & 0x8000) {
        arm_registers.reg[15] &= ~1;

        arm_load_pipe();
    }
}

//Push
static void t16_push() {
    uint16_t regs;

    regs  = (arm_op >> 0) & 0x00ff;
    regs |= (arm_op << 6) & 0x4000;

    uint32_t addr = arm_registers.reg[13] & ~3;

    uint8_t i;

    for (i = 0; i < 16; i++) {
        if (regs & (1 << i)) addr -= 4;
    }

    arm_registers.reg[13] = addr;

    for (i = 0; i < 16; i++) {
        if (regs & (1 << i)) {
            arm_writeWord_sq(addr, arm_memio_reg_get(i));

            addr += 4;
        }
    }
}

//Rotate Right
static void t16_ror() {
    arm_ror(t16_data_rdn3_op());
}

// reverse subtaction
static void t16_rsb_rdn3() {
    arm_arith_sub(t16_data_neg_op());
}
static void t16_sbc_rdn3() {
    arm_arith_sbc(t16_data_rdn3_op());
}

//store multiple
static void t16_stm() {
    arm_memio_stm(t16_memio_mult_op());
}

//Store register
static void t16_str_imm5() {
    arm_memio_str(t16_memio_imm5_op(ARM_WORD_SZ));
}

static void t16_str_sp8() {
    arm_memio_str(t16_memio_imm8sp_op());
}

static void t16_str_reg() {
    arm_memio_str(t16_memio_reg_op());
}

//store register byte
static void t16_strb_imm5() {
    arm_memio_strb(t16_memio_imm5_op(ARM_BYTE_SZ));
}

static void t16_strb_reg() {
    arm_memio_strb(t16_memio_reg_op());
}

//store register halfword
static void t16_strh_imm5() {
    arm_memio_strh(t16_memio_imm5_op(ARM_HWORD_SZ));
}

static void t16_strh_reg() {
    arm_memio_strh(t16_memio_reg_op());
}

//Subtract
static void t16_sub_imm3() {
    arm_arith_sub(t16_data_imm3_op());
}

static void t16_sub_imm8() {
    arm_arith_sub(t16_data_imm8_op());
}

static void t16_sub_reg() {
    arm_arith_sub(t16_data_reg_op());
}

static void t16_sub_sp7() {
    arm_arith_sub(t16_data_imm7sp_op());
}

//Supervisor Call
static void t16_svc() {
    arm_int(ARM_VEC_SVC, ARM_SVC);
}

//Test
static void t16_tst_rdn3() {
    arm_logic_tst(t16_data_rdn3_op());
}

void thumb_proc_init() {
    //Format 15:5
    arm_proc_fill(thumb_proc, arm_und, 2048);

    arm_proc_set(thumb_proc, t16_adc_rdn3,   0b01000001010, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_add_imm3,   0b00011100000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_add_imm8,   0b00110000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_add_reg,    0b00011000000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_add_rdn4,   0b01000100000, 0b11111111000, 11);
    arm_proc_set(thumb_proc, t16_add_sp7,    0b10110000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_add_sp8,    0b10101000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_adr,        0b10100000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_and_rdn3,   0b01000000000, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_asr_imm5,   0b00010000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_asr_rdn3,   0b01000001000, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_b_imm8,     0b11010000000, 0b11110000000, 11);
    arm_proc_set(thumb_proc, t16_b_imm11,    0b11100000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_bic_rdn3,   0b01000011100, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_bkpt,       0b10111110000, 0b11111111000, 11);
    arm_proc_set(thumb_proc, t16_blx,        0b01000111100, 0b11111111100, 11);
    arm_proc_set(thumb_proc, t16_blx_h1,     0b11101000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_blx_h2,     0b11110000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_blx_h3,     0b11111000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_bx,         0b01000111000, 0b11111111100, 11);
    arm_proc_set(thumb_proc, t16_cmn_rdn3,   0b01000010110, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_cmp_imm8,   0b00101000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_cmp_rdn3,   0b01000010100, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_cmp_rdn4,   0b01000101000, 0b11111111000, 11);
    arm_proc_set(thumb_proc, t16_xor_rdn3,   0b01000000010, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_ldm,        0b11001000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldr_imm5,   0b01101000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldr_sp8,    0b10011000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldr_pc8,    0b01001000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldr_reg,    0b01011000000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_ldrb_imm5,  0b01111000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldrb_reg,   0b01011100000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_ldrh_imm5,  0b10001000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_ldrh_reg,   0b01011010000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_ldrsb_reg,  0b01010110000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_ldrsh_reg,  0b01011110000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_lsl_imm5,   0b00000000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_lsl_rdn3,   0b01000000100, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_lsr_imm5,   0b00001000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_lsr_rdn3,   0b01000000110, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_mov_imm,    0b00100000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_mov_rd4,    0b01000110000, 0b11111111000, 11);
    arm_proc_set(thumb_proc, t16_mov_rd3,    0b00000000000, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_mul,        0b01000011010, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_mvn_rdn3,   0b01000011110, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_orr_rdn3,   0b01000011000, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_pop,        0b10111100000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_push,       0b10110100000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_ror,        0b01000001110, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_rsb_rdn3,   0b01000010010, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_sbc_rdn3,   0b01000001100, 0b11111111110, 11);
    arm_proc_set(thumb_proc, t16_stm,        0b11000000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_str_imm5,   0b01100000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_str_sp8,    0b10010000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_str_reg,    0b01010000000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_strb_imm5,  0b01110000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_strb_reg,   0b01010100000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_strh_imm5,  0b10000000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_strh_reg,   0b01010010000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_sub_imm3,   0b00011110000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_sub_imm8,   0b00111000000, 0b11111000000, 11);
    arm_proc_set(thumb_proc, t16_sub_reg,    0b00011010000, 0b11111110000, 11);
    arm_proc_set(thumb_proc, t16_sub_sp7,    0b10110000100, 0b11111111100, 11);
    arm_proc_set(thumb_proc, t16_svc,        0b11011111100, 0b11111111000, 11);
    arm_proc_set(thumb_proc, t16_tst_rdn3,   0b01000010000, 0b11111111110, 11);
}