#ifndef GBA_IO_IO_REGS_H
#define GBA_IO_IO_REGS_H

/*
 * Memory-mapped I/O register file (0x04000000-0x040003FE): DISPCNT, DISPSTAT, BGxCNT, interrupt registers, etc. and their write side effects.
 *
 */

#include <stdint.h>
#include <stdbool.h>

#include <stdbool.h>

// 32 bit but can be used to for smaller regs
typedef union {
    uint32_t w;

    struct {
        uint8_t b0;
        uint8_t b1;
        uint8_t b2;
        uint8_t b3;
    } b;
} io_reg;

#define VBLK_FLAG  (1 <<  0)
#define HBLK_FLAG  (1 <<  1)
#define VCNT_FLAG  (1 <<  2)
#define TMR0_FLAG  (1 <<  3)
#define TMR1_FLAG  (1 <<  4)
#define TMR2_FLAG  (1 <<  5)
#define TMR3_FLAG  (1 <<  6)
#define DMA0_FLAG  (1 <<  8)
#define DMA1_FLAG  (1 <<  9)
#define DMA2_FLAG  (1 << 10)
#define DMA3_FLAG  (1 << 11)
#define KEYPAD_FLAG (1 << 12)

#define MAP_1D_FLAG  (1 <<  6)
#define BG0_ENB      (1 <<  8)
#define BG1_ENB      (1 <<  9)
#define BG2_ENB      (1 << 10)
#define BG3_ENB      (1 << 11)
#define OBJ_ENB      (1 << 12)

#define VBLK_IRQ  (1 <<  3)
#define HBLK_IRQ  (1 <<  4)
#define VCNT_IRQ  (1 <<  5)

extern io_reg disp_cnt;
extern io_reg green_inv;
extern io_reg disp_stat;
extern io_reg v_count;

typedef struct {
    io_reg ctrl;
    io_reg hofs;
    io_reg vofs;
} bg_t;

extern bg_t bg[4];

extern io_reg bg_pa[4];
extern io_reg bg_pb[4];
extern io_reg bg_pc[4];
extern io_reg bg_pd[4];

extern io_reg bg_refxe[4];
extern io_reg bg_refye[4];

extern io_reg bg_refxi[4];
extern io_reg bg_refyi[4];

extern io_reg win_h[2], win_v[2];

extern io_reg win_in;
extern io_reg win_out;

extern io_reg mosaic;

extern io_reg bld_cnt;
extern io_reg bld_alpha;
extern io_reg bld_bright;

typedef struct {
    io_reg src;
    io_reg dst;
    io_reg count;
    io_reg ctrl;
} dma_ch_t;

extern dma_ch_t dma_ch[4];

extern io_reg r_cnt;
extern io_reg sio_cnt;
extern io_reg sio_data8;
extern io_reg sio_data32;

extern io_reg int_enb;
extern io_reg int_ack;
extern io_reg wait_cnt;
extern io_reg int_enb_m;

extern uint8_t waitState_nsq[4];
extern uint8_t waitState_sq[4];

extern uint8_t waitState_nsq_arm[4];
extern uint8_t waitState_sq_arm[4];

extern uint8_t waitState_nsq_t16[4];
extern uint8_t waitState_sq_t16[4];

extern uint8_t post_boot;

extern bool io_open_bus;

uint8_t io_read(uint32_t address);

void io_write(uint32_t address, uint8_t value);

void trigger_irq(uint16_t flag);

void update_waitState();

#endif
