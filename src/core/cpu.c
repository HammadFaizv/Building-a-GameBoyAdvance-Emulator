#include "cpu.h"
#include "../debug/debugger.h"
#include "../io/keypad.h"
#include "../io/timer.h"
#include "../apu/apu.h"
#include "cpu_arm.h"
#include "cpu_thumb.h"

#include "../io/io_regs.h"
// CPU core state: registers, CPSR/SPSR, mode banking, pipeline, and the top-level fetch/decode/execute dispatch loop.

arm_regs_t arm_registers;
uint32_t arm_op;
uint32_t arm_pipe[2];
uint32_t arm_cycles;
bool int_halt;
bool pipe_reload;

// ================CPU STATES UTIL=======================

// set current state register
void arm_flag_set(uint32_t flag, bool cond) {
    if (cond)
        arm_registers.cpsr |= flag;
    else
        arm_registers.cpsr &= ~flag;
}

// test for a single flag bit to be true
bool arm_flag_tst(uint32_t flag) {
    return arm_registers.cpsr & flag;
}

// load banked registers
void arm_bank_to_regs(int8_t mode) {
    // FIQ has banked reg to avoid register saving
    if (mode != ARM_FIQ) {
        arm_registers.reg[8]  = arm_registers.reg8_usr;
        arm_registers.reg[9]  = arm_registers.reg9_usr;
        arm_registers.reg[10] = arm_registers.reg10_usr;
        arm_registers.reg[11] = arm_registers.reg11_usr;
        arm_registers.reg[12] = arm_registers.reg12_usr;
    }

    // register saving
    switch (mode) {
        case ARM_USR:
        case ARM_SYS:
            arm_registers.reg[13] = arm_registers.reg13_usr;
            arm_registers.reg[14] = arm_registers.reg14_usr;
        break;

        case ARM_FIQ:
            arm_registers.reg[8]  = arm_registers.reg8_fiq;
            arm_registers.reg[9]  = arm_registers.reg9_fiq;
            arm_registers.reg[10] = arm_registers.reg10_fiq;
            arm_registers.reg[11] = arm_registers.reg11_fiq;
            arm_registers.reg[12] = arm_registers.reg12_fiq;
            arm_registers.reg[13] = arm_registers.reg13_fiq;
            arm_registers.reg[14] = arm_registers.reg14_fiq;
        break;

        case ARM_IRQ:
            arm_registers.reg[13] = arm_registers.reg13_irq;
            arm_registers.reg[14] = arm_registers.reg14_irq;
        break;

        case ARM_SVC:
            arm_registers.reg[13] = arm_registers.reg13_svc;
            arm_registers.reg[14] = arm_registers.reg14_svc;
        break;

        case ARM_MON:
            arm_registers.reg[13] = arm_registers.reg13_mon;
            arm_registers.reg[14] = arm_registers.reg14_mon;
        break;

        case ARM_ABT:
            arm_registers.reg[13] = arm_registers.reg13_abt;
            arm_registers.reg[14] = arm_registers.reg14_abt;
        break;

        case ARM_UND:
            arm_registers.reg[13] = arm_registers.reg13_und;
            arm_registers.reg[14] = arm_registers.reg14_und;
        break;
    }
}
// save registers to banked during mode change
void arm_regs_to_bank(int8_t mode) {
    if (mode != ARM_FIQ) {
        arm_registers.reg8_usr  = arm_registers.reg[8];
        arm_registers.reg9_usr  = arm_registers.reg[9];
        arm_registers.reg10_usr = arm_registers.reg[10];
        arm_registers.reg11_usr = arm_registers.reg[11];
        arm_registers.reg12_usr = arm_registers.reg[12];
    }

    switch (mode) {
        case ARM_USR:
        case ARM_SYS:
            arm_registers.reg13_usr = arm_registers.reg[13];
            arm_registers.reg14_usr = arm_registers.reg[14];
        break;

        case ARM_FIQ:
            arm_registers.reg8_fiq  = arm_registers.reg[8];
            arm_registers.reg9_fiq  = arm_registers.reg[9];
            arm_registers.reg10_fiq = arm_registers.reg[10];
            arm_registers.reg11_fiq = arm_registers.reg[11];
            arm_registers.reg12_fiq = arm_registers.reg[12];
            arm_registers.reg13_fiq = arm_registers.reg[13];
            arm_registers.reg14_fiq = arm_registers.reg[14];
        break;

        case ARM_IRQ:
            arm_registers.reg13_irq = arm_registers.reg[13];
            arm_registers.reg14_irq = arm_registers.reg[14];
        break;

        case ARM_SVC:
            arm_registers.reg13_svc = arm_registers.reg[13];
            arm_registers.reg14_svc = arm_registers.reg[14];
        break;

        case ARM_MON:
            arm_registers.reg13_mon = arm_registers.reg[13];
            arm_registers.reg14_mon = arm_registers.reg[14];
        break;

        case ARM_ABT:
            arm_registers.reg13_abt = arm_registers.reg[13];
            arm_registers.reg14_abt = arm_registers.reg[14];
        break;

        case ARM_UND:
            arm_registers.reg13_und = arm_registers.reg[13];
            arm_registers.reg14_und = arm_registers.reg[14];
        break;
    }
}

// change arm modes
void arm_mode_set(int8_t mode) {
    int8_t curr = arm_registers.cpsr & 0x1f;

    arm_registers.cpsr &= ~0x1f;
    arm_registers.cpsr |= mode;

    arm_regs_to_bank(curr);
    arm_bank_to_regs(mode);
}

// specific process status register
void arm_spsr_get(uint32_t *psr) {
    switch (arm_registers.cpsr & 0x1f) {
        case ARM_FIQ: *psr = arm_registers.spsr_fiq; break;
        case ARM_IRQ: *psr = arm_registers.spsr_irq; break;
        case ARM_SVC: *psr = arm_registers.spsr_svc; break;
        case ARM_MON: *psr = arm_registers.spsr_mon; break;
        case ARM_ABT: *psr = arm_registers.spsr_abt; break;
        case ARM_UND: *psr = arm_registers.spsr_und; break;
    }
}

void arm_spsr_set(uint32_t spsr) {
    switch (arm_registers.cpsr & 0x1f) {
        case ARM_FIQ: arm_registers.spsr_fiq = spsr; break;
        case ARM_IRQ: arm_registers.spsr_irq = spsr; break;
        case ARM_SVC: arm_registers.spsr_svc = spsr; break;
        case ARM_MON: arm_registers.spsr_mon = spsr; break;
        case ARM_ABT: arm_registers.spsr_abt = spsr; break;
        case ARM_UND: arm_registers.spsr_und = spsr; break;
    }
}

// specific process status register to current process status register
void arm_spsr_to_cpsr() {
    int8_t curr = arm_registers.cpsr & 0x1f;

    arm_spsr_get(&arm_registers.cpsr);

    int8_t mode = arm_registers.cpsr & 0x1f;

    arm_regs_to_bank(curr);
    arm_bank_to_regs(mode);
}


// set flags for 32 and 64 bits
bool arm_cond(int8_t cond) {
    bool res;

    bool n = arm_flag_tst(ARM_N);
    bool z = arm_flag_tst(ARM_Z);
    bool c = arm_flag_tst(ARM_C);
    bool v = arm_flag_tst(ARM_V);

    switch (cond >> 1) {
        case 0: res = z; break; // eq / not eq
        case 1: res = c; break; // carry
        case 2: res = n; break; // negetive
        case 3: res = v; break; // overflow
        case 4: res = c && !z; break; // unsigned greater than/ less than/ eq
        case 5: res = n == v; break; // signed greater than/ less than
        case 6: res = !z && n == v; break; // signed gt/lt/eq
        default: res = true; break;
    }

    if (cond & 1) res = !res;

    return res;
}
// check and set negetive 32
void arm_setn(uint32_t res) {
    arm_flag_set(ARM_N, res & (1u << 31));
}
// check and set negetive 64
void arm_setn64(uint64_t res) {
    arm_flag_set(ARM_N, res & (1ULL << 63));
}
// check set zero 32
void arm_setz(uint32_t res) {
    arm_flag_set(ARM_Z, res == 0);
}
//check set zero 64
void arm_setz64(uint64_t res) {
    arm_flag_set(ARM_Z, res == 0);
}
// set c on add
void arm_addc(uint64_t res) {
    arm_flag_set(ARM_C, res > 0xffffffff);
}
// set c on sub
void arm_subc(uint64_t res) {
    arm_flag_set(ARM_C, res < 0x100000000ULL);
}
// set overflow on add
void arm_addv(uint32_t lhs, uint32_t rhs, uint32_t res) {
    arm_flag_set(ARM_V, ~(lhs ^ rhs) & (lhs ^ res) & 0x80000000);
}
// set overflow on sub
void arm_subv(uint32_t lhs, uint32_t rhs, uint32_t res) {
    arm_flag_set(ARM_V, (lhs ^ rhs) & (lhs ^ res) & 0x80000000);
}
// wrapper for saturation
static uint32_t arm_saturate(int64_t val, int32_t min, int32_t max, bool q) {
    uint32_t res = (uint32_t)val;
    
    if(val > max) res = (uint32_t)max;
    else if(val < min) res = (uint32_t)min;

    if(q) arm_flag_set(ARM_Q, true);

    return res;
}

// allows a full signed-32-bit saturation
uint32_t arm_ssatq(int64_t val) {
    return arm_saturate(val, 0x80000000, 0x7fffffff, true);
}
// check for thumb state
bool arm_in_thumb() {
    return arm_flag_tst(ARM_T);
}
// ================CPU STATES END=======================

// ================CPU fetch/ pipeline==================
// 16-bit instruction fetch (halfword)
static uint16_t arm_fetch_halfword(access_type_e at) {
    switch (arm_registers.reg[15] >> 24) {
        case 0x0: arm_cycles += 1; return (bios_op = *(uint16_t *)(bios + (arm_registers.reg[15] & 0x3fff)));
        case 0x2: arm_cycles += 3; return *(uint16_t *)(wram  + (arm_registers.reg[15] & 0x3ffff));
        case 0x3: arm_cycles += 1; return *(uint16_t *)(iwram + (arm_registers.reg[15] & 0x7fff));
        case 0x5: arm_cycles += 1; return *(uint16_t *)(pram  + (arm_registers.reg[15] & 0x3ff));
        case 0x7: arm_cycles += 1; return *(uint16_t *)(oam   + (arm_registers.reg[15] & 0x3ff));

        case 0x8:
        case 0x9:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_t16[0];
            else
                arm_cycles += waitState_sq_t16[0];

            return *(uint16_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        case 0xa:
        case 0xb:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_t16[1];
            else
                arm_cycles += waitState_sq_t16[1];

            return *(uint16_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        case 0xc:
        case 0xd:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_t16[2];
            else
                arm_cycles += waitState_sq_t16[2];

            return *(uint16_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        default:
            if (at == NON_SEQ)
                return arm_readHalfWord_nsq(arm_registers.reg[15]);
            else
                return arm_readHalfWord_sq(arm_registers.reg[15]);
    }
}

// 32-bit instruction fetch
static uint32_t arm_fetch_word(access_type_e at) {
    switch (arm_registers.reg[15] >> 24) {
        case 0x0: arm_cycles += 1; return (bios_op = *(uint32_t *)(bios + (arm_registers.reg[15] & 0x3fff)));
        case 0x2: arm_cycles += 6; return *(uint32_t *)(wram  + (arm_registers.reg[15] & 0x3ffff));
        case 0x3: arm_cycles += 1; return *(uint32_t *)(iwram + (arm_registers.reg[15] & 0x7fff));
        case 0x5: arm_cycles += 1; return *(uint32_t *)(pram  + (arm_registers.reg[15] & 0x3ff));
        case 0x7: arm_cycles += 1; return *(uint32_t *)(oam   + (arm_registers.reg[15] & 0x3ff));

        case 0x8:
        case 0x9:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_arm[0];
            else
                arm_cycles += waitState_sq_arm[0];

            return *(uint32_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        case 0xa:
        case 0xb:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_arm[1];
            else
                arm_cycles += waitState_sq_arm[1];

            return *(uint32_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        case 0xc:
        case 0xd:
            if (at == NON_SEQ)
                arm_cycles += waitState_nsq_arm[2];
            else
                arm_cycles += waitState_sq_arm[2];

            return *(uint32_t *)(rom + (arm_registers.reg[15] & 0x1ffffff));

        default:
            if (at == NON_SEQ)
                return arm_readWord_nsq(arm_registers.reg[15]);
            else
                return arm_readWord_sq(arm_registers.reg[15]);
    }
}

// non sequential fetch
static uint32_t arm_fetch_n() {
    uint32_t op;

    if (arm_in_thumb()) {
        op = arm_fetch_halfword(NON_SEQ);

        arm_registers.reg[15] += 2;
    } else {
        op = arm_fetch_word(NON_SEQ);

        arm_registers.reg[15] += 4;
    }

    return op;
}

// sequential fetch
static uint32_t arm_fetch_s() {
    uint32_t op;

    if (arm_in_thumb()) {
        op = arm_fetch_halfword(SEQUENTIAL);

        arm_registers.reg[15] += 2;
    } else {
        op = arm_fetch_word(SEQUENTIAL);

        arm_registers.reg[15] += 4;
    }

    return op;
}

void arm_load_pipe() {
    arm_pipe[0] = arm_fetch_n();
    arm_pipe[1] = arm_fetch_s();

    pipe_reload = true;
}

// align Program counter
void arm_r15_align() {
    if (arm_in_thumb())
        arm_registers.reg[15] &= ~1; // arm state: ignore last bit for PC
    else
        arm_registers.reg[15] &= ~3; // thumb state: ignore last 2 bits for PC
}

// change arm state (arm/thumb)
void arm_interwork() {
    arm_flag_set(ARM_T, arm_registers.reg[15] & 1);

    arm_r15_align();
    arm_load_pipe();
}

// cycle seq to non-seq
void arm_cycles_s_to_n() {
    if (arm_registers.reg[15] & 0x08000000) {
        uint8_t idx = (arm_registers.reg[15] >> 25) & 3;

        if (arm_in_thumb()) {
            arm_cycles -= waitState_sq_t16[idx];
            arm_cycles += waitState_nsq_t16[idx];
        } else {
            arm_cycles -= waitState_sq_arm[idx];
            arm_cycles += waitState_nsq_arm[idx];
        }
    }
}

// initialize arm [memory, registers, ...]
void arm_init() {
    bios   = malloc(0x4000);
    wram   = malloc(0x40000);
    iwram  = malloc(0x8000);
    pram   = malloc(0x400);
    vram   = malloc(0x18000);
    oam    = malloc(0x400);
    rom    = malloc(0x2000000);
    eeprom = malloc(0x2000);
    sram   = malloc(0x10000);
    flash  = malloc(0x20000);

    arm_proc_init();
    thumb_proc_init();

    keypad_init();
    timer_init();
    apu_init(&apu);
    wait_cnt.w  = 0;
    arm_cycles  = 0;

    update_waitState();
}

void arm_uninit() {
    free(bios);
    free(wram);
    free(iwram);
    free(pram);
    free(vram);
    free(oam);
    free(rom);
    free(eeprom);
    free(sram);
    free(flash);
}

static void t16_inc_r15() {
    if (pipe_reload)
        pipe_reload = false;
    else
        arm_registers.reg[15] += 2;
}

static void t16_step() {
    arm_pipe[1] = arm_fetch_halfword(SEQUENTIAL);

    thumb_proc[arm_op >> 5]();

    t16_inc_r15();
}

static void arm_inc_r15() {
    if (pipe_reload)
        pipe_reload = false;
    else
        arm_registers.reg[15] += 4;
}

static void arm_step() {
    arm_pipe[1] = arm_fetch_word(SEQUENTIAL);

    uint32_t proc;

    proc  = (arm_op >> 16) & 0xff0;
    proc |= (arm_op >>  4) & 0x00f;

    int8_t cond = arm_op >> 28;

    if (cond == ARM_COND_UNCOND)
        arm_proc[1][proc]();
    else if (arm_cond(cond))
        arm_proc[0][proc]();

    arm_inc_r15();
}

void arm_exec(uint32_t target_cycles) {
    if (int_halt) {
        if (dbg_enabled) dbg_while_halted();

        timers_clock(target_cycles);

        return;
    }

    while (arm_cycles < target_cycles) {
        uint32_t cycles = arm_cycles;

        if (dbg_enabled) dbg_before_instruction();

        arm_op      = arm_pipe[0];
        arm_pipe[0] = arm_pipe[1];

        if (arm_in_thumb())
            t16_step();
        else
            arm_step();

        if (int_halt) arm_cycles = target_cycles;

        if (tmr_enb) timers_clock(arm_cycles - cycles);
    }

    arm_cycles -= target_cycles;
}

