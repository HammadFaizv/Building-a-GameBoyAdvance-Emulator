#ifndef GBA_CORE_CPU_OPS_H
#define GBA_CORE_CPU_OPS_H

/*
 * Shared instruction: arithmetic, logic/shift, multiply,
 * and load/store execution on already-decoded arm_data_t / arm_mpy_t /
 * arm_memio_t operands.
 *
 * Both cpu_arm.c (32-bit ARM) and cpu_thumb.c (16-bit Thumb) decode their
 * own encoding-specific instruction fields, then call this file to
 * execute them. This is the layer they have in common.
 * The decoders themselves stay private to each file.
*/

#include <stdint.h>
#include <stdbool.h>

#include "cpu.h"

//==========Arithmetic============
void arm_arith_add(arm_data_t op, bool adc);
void arm_arith_rsb(arm_data_t op);
void arm_arith_rsc(arm_data_t op);
void arm_arith_sbc(arm_data_t op);
void arm_arith_sub(arm_data_t op);
void arm_arith_cmn(arm_data_t op);
void arm_arith_cmp(arm_data_t op);

//==========Logic/Shift============
void arm_logic_set(arm_data_t op, uint32_t res);
void arm_logic(arm_data_t op, arm_logic_e inst);
void arm_asr(arm_data_t op);
void arm_lsl(arm_data_t op);
void arm_lsr(arm_data_t op);
void arm_ror(arm_data_t op);
void arm_count_zeros(uint8_t rd);
void arm_logic_teq(arm_data_t op);
void arm_logic_tst(arm_data_t op);

//=============Multiply================
void arm_mpy_add(arm_mpy_t op);
void arm_mpy(arm_mpy_t op);
void arm_mpy_smla__(arm_mpy_t op, bool m, bool n);
void arm_mpy_smlal(arm_mpy_t op);
void arm_mpy_smlal__(arm_mpy_t op, bool m, bool n);
void arm_mpy_smlaw_(arm_mpy_t op, bool m);
void arm_mpy_smul(arm_mpy_t op, bool m, bool n);
void arm_mpy_smull(arm_mpy_t op);
void arm_mpy_smulw_(arm_mpy_t op, bool m);
void arm_mpy_umlal(arm_mpy_t op);
void arm_mpy_umull(arm_mpy_t op);

//==============Memory=============
uint32_t arm_memio_reg_get(uint8_t reg);
void arm_memio_ldm(arm_memio_t op);
void arm_memio_ldm_usr(arm_memio_t op);
void arm_memio_stm(arm_memio_t op);
void arm_memio_stm_usr(arm_memio_t op);
void arm_memio_ldr(arm_memio_t op);
void arm_memio_ldrb(arm_memio_t op);
void arm_memio_ldrh(arm_memio_t op);
void arm_memio_ldrsb(arm_memio_t op);
void arm_memio_ldrsh(arm_memio_t op);
void arm_memio_ldrd(arm_memio_t op);
void arm_memio_str(arm_memio_t op);
void arm_memio_strb(arm_memio_t op);
void arm_memio_strh(arm_memio_t op);
void arm_memio_strd(arm_memio_t op);
void arm_memio_ldrbt(arm_memio_t op);
void arm_memio_strbt(arm_memio_t op);

#endif
