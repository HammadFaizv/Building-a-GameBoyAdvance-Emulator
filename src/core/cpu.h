#ifndef GBA_CORE_CPU_H
#define GBA_CORE_CPU_H

/*
 * CPU core state: registers, CPSR/SPSR, mode banking, pipeline, and the top-level fetch/decode/execute dispatch loop.
 *
 */

#include <stdint.h>
#include <stdbool.h>

#include "../memory/arm_bus.h"
#include "interrupts.h"

static inline uint32_t arm_rotate_right(uint32_t value, unsigned shift) {
    shift &= 31;
    return shift ? (value >> shift) | (value << (32 - shift)) : value;
}
#define ROR(val, s) arm_rotate_right((uint32_t)(val), (unsigned)(s))
#define SBIT(op)     ((op & (1 << 20)) ? 1 : 0)

#define ARM_BYTE_SZ   1
#define ARM_HWORD_SZ  2
#define ARM_WORD_SZ   4
#define ARM_DWORD_SZ  8

//PSR flags
#define ARM_N  (1u << 31) //Negative
#define ARM_Z  (1 << 30) //Zero
#define ARM_C  (1 << 29) //Carry
#define ARM_V  (1 << 28) //Overflow
#define ARM_Q  (1 << 27) //Saturation
#define ARM_A  (1 <<  8) //Abort off
#define ARM_I  (1 <<  7) //IRQ off
#define ARM_F  (1 <<  6) //FIQ off
#define ARM_T  (1 <<  5) //Thumb

//Modes
#define ARM_USR  0b10000 //User
#define ARM_FIQ  0b10001 //Fast IRQ
#define ARM_IRQ  0b10010 //IRQ
#define ARM_SVC  0b10011 //Supervisor Call
#define ARM_MON  0b10110 //Monitor
#define ARM_ABT  0b10111 //Abort
#define ARM_UND  0b11011 //Undefined
#define ARM_SYS  0b11111 //System

typedef union {
    int32_t word;

    struct {
        int16_t lo_hw;
        int16_t hi_hw;
    } halfWord;

    struct {
        int8_t wordByte0;
        int8_t wordByte1;
        int8_t wordByte2;
        int8_t wordByte3;
    } wordbyte;
} arm_word;

typedef struct {
    uint32_t reg[16]; // 16 active register for whichever current mode

    // register save for user mode during mode change
    uint32_t reg8_usr;
    uint32_t reg9_usr;
    uint32_t reg10_usr;
    uint32_t reg11_usr;
    uint32_t reg12_usr;
    uint32_t reg13_usr;
    uint32_t reg14_usr;

    // register save for fiq
    uint32_t reg8_fiq;
    uint32_t reg9_fiq;
    uint32_t reg10_fiq;
    uint32_t reg11_fiq;
    uint32_t reg12_fiq;
    uint32_t reg13_fiq;
    uint32_t reg14_fiq;

    uint32_t reg13_irq;
    uint32_t reg14_irq;

    uint32_t reg13_svc;
    uint32_t reg14_svc;

    uint32_t reg13_mon;
    uint32_t reg14_mon;

    uint32_t reg13_abt;
    uint32_t reg14_abt;

    uint32_t reg13_und;
    uint32_t reg14_und;

    // current process status register [32bit]
    uint32_t cpsr;

    uint32_t spsr_fiq;
    uint32_t spsr_irq;
    uint32_t spsr_svc;
    uint32_t spsr_abt;
    uint32_t spsr_und;
    uint32_t spsr_mon;
} arm_regs_t;

// data arithmetics
typedef struct {
    uint64_t lhs;
    uint64_t rhs;
    uint8_t  rd;
    bool     cout;
    bool     s;
} arm_data_t;

//Flags for arithmetics
#define ARM_ARITH_SUB  0
#define ARM_ARITH_ADD  1

#define ARM_ARITH_NO_C   0
#define ARM_ARITH_CARRY  1

#define ARM_ARITH_NO_REV   0
#define ARM_ARITH_REVERSE  1

// data logic
typedef enum {
    AND,
    BIC,
    EOR,
    MVN,
    ORN,
    ORR,
    SHIFT
} arm_logic_e;

// data opearand decode
typedef struct {
    uint32_t val;
    bool     cout;
} arm_shifter_t;

#define ARM_FLAG_KEEP  0
#define ARM_FLAG_SET   1

#define ARM_SHIFT_LEFT   0
#define ARM_SHIFT_RIGHT  1

#define ARM_MPY_SIGNED  0
#define ARM_MPY_UNSIGN  1

//Processor State
#define PRIV_MASK   0xf8ff03df
#define USR_MASK    0xf8ff0000
#define STATE_MASK  0x01000020

#define ARM_COND_UNCOND  0b1111

//Multiplication
typedef struct {
    uint64_t lhs;
    uint64_t rhs;
    uint8_t  ra;
    uint8_t  rd;
    bool     s;
} arm_mpy_t;


//Load/Store
typedef struct {
    uint16_t regs;
    uint8_t  rn;
    uint8_t  rt2;
    uint8_t  rt;
    uint32_t addr;
    int32_t  disp;
    bool writeback;
    uint32_t writeback_value;
} arm_memio_t;

typedef enum {
    BYTE  = 1,
    HWORD = 2,
    WORD  = 4,
    DWORD = 8
} arm_size_e;

//Parallel arithmetic
typedef struct {
    arm_word lhs;
    arm_word rhs;
    uint8_t  rd;
} arm_parith_t;

//PSR transfer (MRS/MSR)
typedef struct {
    uint32_t psr;
    uint8_t  mask;
    uint8_t  rd;
    bool     r; //SPSR vs CPSR
} arm_psr_t;

extern arm_regs_t arm_registers; // arm7 registers all
extern uint32_t arm_op;
extern uint32_t arm_pipe[2];
extern uint32_t arm_cycles;
extern bool int_halt;
extern bool pipe_reload;

void arm_init();
void arm_uninit();

void arm_exec(uint32_t target_cycles);

void arm_int(uint32_t address, int8_t mode);

void arm_check_irq();

void arm_reset();

// Shared low-level primitives (flags, mode/register banking, pipeline) used
// by cpu.c's own dispatch loop and other components

void arm_flag_set(uint32_t flag, bool cond);
bool arm_flag_tst(uint32_t flag);
void arm_bank_to_regs(int8_t mode);
void arm_regs_to_bank(int8_t mode);
void arm_mode_set(int8_t mode);
void arm_spsr_get(uint32_t *psr);
void arm_spsr_set(uint32_t spsr);
void arm_spsr_to_cpsr();
bool arm_cond(int8_t cond);
void arm_setn(uint32_t res);
void arm_setn64(uint64_t res);
void arm_setz(uint32_t res);
void arm_setz64(uint64_t res);
void arm_addc(uint64_t res);
void arm_subc(uint64_t res);
void arm_addv(uint32_t lhs, uint32_t rhs, uint32_t res);
void arm_subv(uint32_t lhs, uint32_t rhs, uint32_t res);
uint32_t arm_ssatq(int64_t val);
bool arm_in_thumb();
void arm_load_pipe();
void arm_r15_align();
void arm_interwork();
void arm_cycles_s_to_n();

#endif
