#include "io_regs.h"
#include "../core/cpu.h"
#include "../memory/dma.h"
#include "../apu/apu.h"
#include "timer.h"
#include "keypad.h"

// Memory-mapped I/O register file (0x04000000-0x040003FE): DISPCNT, DISPSTAT, BGxCNT, interrupt registers, etc. and their write side effects.

io_reg disp_cnt;
io_reg green_inv;
io_reg disp_stat;
io_reg v_count;

bg_t bg[4];

io_reg bg_pa[4];
io_reg bg_pb[4];
io_reg bg_pc[4];
io_reg bg_pd[4];

io_reg bg_refxe[4];
io_reg bg_refye[4];

io_reg bg_refxi[4];
io_reg bg_refyi[4];

io_reg win_h[2], win_v[2];

io_reg win_in;
io_reg win_out;

io_reg mosaic;

io_reg bld_cnt;
io_reg bld_alpha;
io_reg bld_bright;

dma_ch_t dma_ch[4];

io_reg r_cnt;
io_reg sio_cnt;
io_reg sio_data8;
io_reg sio_data32;

io_reg int_enb;
io_reg int_ack;
io_reg wait_cnt;
io_reg int_enb_m;

uint8_t waitState_nsq[4];
uint8_t waitState_sq[4];

uint8_t waitState_nsq_arm[4];
uint8_t waitState_sq_arm[4];

uint8_t waitState_nsq_t16[4];
uint8_t waitState_sq_t16[4];

uint8_t post_boot;

bool io_open_bus;

uint8_t io_read(uint32_t address) {
    io_open_bus = false;

    if (address >= 0x04000100 && address <= 0x0400010f) return timer_read(address);
    if (address >= 0x04000130 && address <= 0x04000133) return keypad_read(address);
    if (address >= 0x04000060 && address <= 0x040000a7) return apu_read_byte(&apu, address);

    switch (address) {
        case 0x04000000: return disp_cnt.b.b0        & 0xff;
        case 0x04000001: return disp_cnt.b.b1        & 0xff;
        case 0x04000002: return green_inv.b.b0       & 0x01;
        case 0x04000003: return green_inv.b.b1       & 0x00;
        case 0x04000004: return disp_stat.b.b0       & 0xff;
        case 0x04000005: return disp_stat.b.b1       & 0xff;
        case 0x04000006: return v_count.b.b0         & 0xff;
        case 0x04000007: return v_count.b.b1         & 0x00;

        case 0x04000008: return bg[0].ctrl.b.b0      & 0xff;
        case 0x04000009: return bg[0].ctrl.b.b1      & 0xdf;
        case 0x0400000a: return bg[1].ctrl.b.b0      & 0xff;
        case 0x0400000b: return bg[1].ctrl.b.b1      & 0xdf;
        case 0x0400000c: return bg[2].ctrl.b.b0      & 0xff;
        case 0x0400000d: return bg[2].ctrl.b.b1      & 0xff;
        case 0x0400000e: return bg[3].ctrl.b.b0      & 0xff;
        case 0x0400000f: return bg[3].ctrl.b.b1      & 0xff;

        case 0x04000040: return win_h[0].b.b0        & 0xff;
        case 0x04000041: return win_h[0].b.b1        & 0xdf;
        case 0x04000042: return win_h[1].b.b0        & 0xff; break;
        case 0x04000043: return win_h[1].b.b1        & 0xdf; break;

        case 0x04000044: return win_v[0].b.b0        & 0xff; break;
        case 0x04000045: return win_v[0].b.b1        & 0xdf; break;
        case 0x04000046: return win_v[1].b.b0        & 0xff; break;
        case 0x04000047: return win_v[1].b.b1        & 0xdf; break;

        case 0x04000048: return win_in.b.b0          & 0x3f;
        case 0x04000049: return win_in.b.b1          & 0x3f;
        case 0x0400004a: return win_out.b.b0         & 0x3f;
        case 0x0400004b: return win_out.b.b1         & 0x3f;
        
        case 0x0400004c: return mosaic.b.b0          & 0xff;
        case 0x0400004d: return mosaic.b.b1          & 0xff;

        case 0x04000050: return bld_cnt.b.b0         & 0xff;
        case 0x04000051: return bld_cnt.b.b1         & 0x3f;
        case 0x04000052: return bld_alpha.b.b0       & 0x1f;
        case 0x04000053: return bld_alpha.b.b1       & 0x1f;

        case 0x040000b8: return dma_ch[0].count.b.b0 & 0x00;
        case 0x040000b9: return dma_ch[0].count.b.b1 & 0x00;
        case 0x040000ba: return dma_ch[0].ctrl.b.b0  & 0xe0;
        case 0x040000bb: return dma_ch[0].ctrl.b.b1  & 0xf7;

        case 0x040000c4: return dma_ch[1].count.b.b0 & 0x00;
        case 0x040000c5: return dma_ch[1].count.b.b1 & 0x00;
        case 0x040000c6: return dma_ch[1].ctrl.b.b0  & 0xe0;
        case 0x040000c7: return dma_ch[1].ctrl.b.b1  & 0xf7;

        case 0x040000d0: return dma_ch[2].count.b.b0 & 0x00;
        case 0x040000d1: return dma_ch[2].count.b.b1 & 0x00;
        case 0x040000d2: return dma_ch[2].ctrl.b.b0  & 0xe0;
        case 0x040000d3: return dma_ch[2].ctrl.b.b1  & 0xf7;

        case 0x040000dc: return dma_ch[3].count.b.b0 & 0x00;
        case 0x040000dd: return dma_ch[3].count.b.b1 & 0x00;
        case 0x040000de: return dma_ch[3].ctrl.b.b0  & 0xe0;
        case 0x040000df: return dma_ch[3].ctrl.b.b1  & 0xff;

        case 0x04000120: return sio_data32.b.b0      & 0xff;
        case 0x04000121: return sio_data32.b.b1      & 0xff;
        case 0x04000122: return sio_data32.b.b2      & 0xff;
        case 0x04000123: return sio_data32.b.b3      & 0xff;
        case 0x04000128: return sio_cnt.b.b0         & 0xff;
        case 0x04000129: return sio_cnt.b.b1         & 0xff;
        case 0x0400012a: return sio_data8.b.b0       & 0xff;
        case 0x04000134: return r_cnt.b.b0           & 0xff;
        case 0x04000135: return r_cnt.b.b1           & 0xff;

        case 0x04000200: return int_enb.b.b0         & 0xff;
        case 0x04000201: return int_enb.b.b1         & 0x3f;
        case 0x04000202: return int_ack.b.b0         & 0xff;
        case 0x04000203: return int_ack.b.b1         & 0x3f;
        case 0x04000204: return wait_cnt.b.b0        & 0xff;
        case 0x04000205: return wait_cnt.b.b1        & 0xdf;
        case 0x04000206: return wait_cnt.b.b2        & 0x00;
        case 0x04000207: return wait_cnt.b.b3        & 0x00;
        case 0x04000208: return int_enb_m.b.b0       & 0x01;
        case 0x04000209: return int_enb_m.b.b1       & 0x00;
        case 0x0400020a: return int_enb_m.b.b2       & 0x00;
        case 0x0400020b: return int_enb_m.b.b3       & 0x00;

        case 0x04000300: return post_boot            & 0x01;
        case 0x04000301: return int_halt             & 0x00;
    }

    io_open_bus = true;

    return 0;
}

static void dma_load(uint8_t ch, uint8_t value) {
    uint8_t old = dma_ch[ch].ctrl.b.b1;

    dma_ch[ch].ctrl.b.b1 = value;

    if ((old ^ value) & value & 0x80) {
        dma_dst_addr[ch] = dma_ch[ch].dst.w;
        dma_src_addr[ch] = dma_ch[ch].src.w;

        if (dma_ch[ch].ctrl.w & DMA_32) {
            dma_dst_addr[ch] &= ~3;
            dma_src_addr[ch] &= ~3;
        } else {
            dma_dst_addr[ch] &= ~1;
            dma_src_addr[ch] &= ~1;
        }

        dma_count[ch] = dma_ch[ch].count.w;

        dma_transfer(IMMEDIATELY);
    }
}

void io_write(uint32_t address, uint8_t value) {
    if (address >= 0x04000100 && address <= 0x0400010f) {
        timer_write(address, value);
        return;
    }
    // keypad input diffent
    if (address >= 0x04000130 && address <= 0x04000133) {
        keypad_write(address, value);
        return;
    }
    // sound input differently handled
    if (address >= 0x04000060 && address <= 0x040000a7) {
        apu_write_byte(&apu, address, value);
        return;
    }

    switch (address) {
        case 0x04000000:
            if (arm_registers.reg[15] >= 0x4000) {
                //The CGB mode enable bit 3 can only be set by the bios
                value &= 0xf7;
            }

            disp_cnt.b.b0 = value;
        break;
        case 0x04000001: disp_cnt.b.b1        =  value; break;
        case 0x04000002: green_inv.b.b0       =  value; break;
        case 0x04000003: green_inv.b.b1       =  value; break;
        case 0x04000004:
            disp_stat.b.b0 &=          0x47;
            disp_stat.b.b0 |= value & ~0x47;
        break;
        case 0x04000005: disp_stat.b.b1       =  value; break;

        case 0x04000008: bg[0].ctrl.b.b0      =  value; break;
        case 0x04000009: bg[0].ctrl.b.b1      =  value; break;
        case 0x0400000a: bg[1].ctrl.b.b0      =  value; break;
        case 0x0400000b: bg[1].ctrl.b.b1      =  value; break;
        case 0x0400000c: bg[2].ctrl.b.b0      =  value; break;
        case 0x0400000d: bg[2].ctrl.b.b1      =  value; break;
        case 0x0400000e: bg[3].ctrl.b.b0      =  value; break;
        case 0x0400000f: bg[3].ctrl.b.b1      =  value; break;

        case 0x04000010: bg[0].hofs.b.b0      =  value; break;
        case 0x04000011: bg[0].hofs.b.b1      =  value; break;
        case 0x04000012: bg[0].vofs.b.b0      =  value; break;
        case 0x04000013: bg[0].vofs.b.b1      =  value; break;
        case 0x04000014: bg[1].hofs.b.b0      =  value; break;
        case 0x04000015: bg[1].hofs.b.b1      =  value; break;
        case 0x04000016: bg[1].vofs.b.b0      =  value; break;
        case 0x04000017: bg[1].vofs.b.b1      =  value; break;
        case 0x04000018: bg[2].hofs.b.b0      =  value; break;
        case 0x04000019: bg[2].hofs.b.b1      =  value; break;
        case 0x0400001a: bg[2].vofs.b.b0      =  value; break;
        case 0x0400001b: bg[2].vofs.b.b1      =  value; break;
        case 0x0400001c: bg[3].hofs.b.b0      =  value; break;
        case 0x0400001d: bg[3].hofs.b.b1      =  value; break;
        case 0x0400001e: bg[3].vofs.b.b0      =  value; break;
        case 0x0400001f: bg[3].vofs.b.b1      =  value; break;

        case 0x04000020: bg_pa[2].b.b0        =  value; break;
        case 0x04000021: bg_pa[2].b.b1        =  value; break;
        case 0x04000022: bg_pb[2].b.b0        =  value; break;
        case 0x04000023: bg_pb[2].b.b1        =  value; break;
        case 0x04000024: bg_pc[2].b.b0        =  value; break;
        case 0x04000025: bg_pc[2].b.b1        =  value; break;
        case 0x04000026: bg_pd[2].b.b0        =  value; break;
        case 0x04000027: bg_pd[2].b.b1        =  value; break;

        case 0x04000028:
            bg_refxe[2].b.b0 =
            bg_refxi[2].b.b0 = value;
        break;
        case 0x04000029:
            bg_refxe[2].b.b1 =
            bg_refxi[2].b.b1 = value;
        break;
        case 0x0400002a:
            bg_refxe[2].b.b2 =
            bg_refxi[2].b.b2 = value;
        break;
        case 0x0400002b:
            bg_refxe[2].b.b3 =
            bg_refxi[2].b.b3 = value;
        break;
        case 0x0400002c:
            bg_refye[2].b.b0 =
            bg_refyi[2].b.b0 = value;
        break;
        case 0x0400002d:
            bg_refye[2].b.b1 =
            bg_refyi[2].b.b1 = value;
        break;
        case 0x0400002e:
            bg_refye[2].b.b2 =
            bg_refyi[2].b.b2 = value;
        break;
        case 0x0400002f:
            bg_refye[2].b.b3 =
            bg_refyi[2].b.b3 = value;
        break;

        case 0x04000030: bg_pa[3].b.b0        =  value; break;
        case 0x04000031: bg_pa[3].b.b1        =  value; break;
        case 0x04000032: bg_pb[3].b.b0        =  value; break;
        case 0x04000033: bg_pb[3].b.b1        =  value; break;
        case 0x04000034: bg_pc[3].b.b0        =  value; break;
        case 0x04000035: bg_pc[3].b.b1        =  value; break;
        case 0x04000036: bg_pd[3].b.b0        =  value; break;
        case 0x04000037: bg_pd[3].b.b1        =  value; break;

        case 0x04000038:
            bg_refxe[3].b.b0 =
            bg_refxi[3].b.b0 = value;
        break;
        case 0x04000039:
            bg_refxe[3].b.b1 =
            bg_refxi[3].b.b1 = value;
        break;
        case 0x0400003a:
            bg_refxe[3].b.b2 =
            bg_refxi[3].b.b2 = value;
        break;
        case 0x0400003b:
            bg_refxe[3].b.b3 =
            bg_refxi[3].b.b3 = value;
        break;
        case 0x0400003c:
            bg_refye[3].b.b0 =
            bg_refyi[3].b.b0 = value;
        break;
        case 0x0400003d:
            bg_refye[3].b.b1 =
            bg_refyi[3].b.b1 = value;
        break;
        case 0x0400003e:
            bg_refye[3].b.b2 =
            bg_refyi[3].b.b2 = value;
        break;
        case 0x0400003f:
            bg_refye[3].b.b3 =
            bg_refyi[3].b.b3 = value;
        break;
        case 0x04000040: win_h[0].b.b0 = value; break;
        case 0x04000041: win_h[0].b.b1 = value; break;
        case 0x04000042: win_h[1].b.b0 = value; break;
        case 0x04000043: win_h[1].b.b1 = value; break;

        case 0x04000044: win_v[0].b.b0 = value; break;
        case 0x04000045: win_v[0].b.b1 = value; break;
        case 0x04000046: win_v[1].b.b0 = value; break;
        case 0x04000047: win_v[1].b.b1 = value; break;

        case 0x04000048: win_in.b.b0          =  value; break;
        case 0x04000049: win_in.b.b1          =  value; break;
        case 0x0400004a: win_out.b.b0         =  value; break;
        case 0x0400004b: win_out.b.b1         =  value; break;

        case 0x0400004c: mosaic.b.b0          = value; break;
        case 0x0400004d: mosaic.b.b1          = value; break;

        case 0x04000050: bld_cnt.b.b0         =  value; break;
        case 0x04000051: bld_cnt.b.b1         =  value; break;
        case 0x04000052: bld_alpha.b.b0       =  value; break;
        case 0x04000053: bld_alpha.b.b1       =  value; break;
        case 0x04000054: bld_bright.b.b0      =  value; break;
        case 0x04000055: bld_bright.b.b1      =  value; break;
        case 0x04000056: bld_bright.b.b2      =  value; break;
        case 0x04000057: bld_bright.b.b3      =  value; break;

        case 0x040000b0: dma_ch[0].src.b.b0   =  value; break;
        case 0x040000b1: dma_ch[0].src.b.b1   =  value; break;
        case 0x040000b2: dma_ch[0].src.b.b2   =  value; break;
        case 0x040000b3: dma_ch[0].src.b.b3   =  value; break;
        case 0x040000b4: dma_ch[0].dst.b.b0   =  value; break;
        case 0x040000b5: dma_ch[0].dst.b.b1   =  value; break;
        case 0x040000b6: dma_ch[0].dst.b.b2   =  value; break;
        case 0x040000b7: dma_ch[0].dst.b.b3   =  value; break;
        case 0x040000b8: dma_ch[0].count.b.b0 =  value; break;
        case 0x040000b9: dma_ch[0].count.b.b1 =  value; break;
        case 0x040000ba: dma_ch[0].ctrl.b.b0  =  value; break;
        case 0x040000bb: dma_load(0, value);            break;

        case 0x040000bc: dma_ch[1].src.b.b0   =  value; break;
        case 0x040000bd: dma_ch[1].src.b.b1   =  value; break;
        case 0x040000be: dma_ch[1].src.b.b2   =  value; break;
        case 0x040000bf: dma_ch[1].src.b.b3   =  value; break;
        case 0x040000c0: dma_ch[1].dst.b.b0   =  value; break;
        case 0x040000c1: dma_ch[1].dst.b.b1   =  value; break;
        case 0x040000c2: dma_ch[1].dst.b.b2   =  value; break;
        case 0x040000c3: dma_ch[1].dst.b.b3   =  value; break;
        case 0x040000c4: dma_ch[1].count.b.b0 =  value; break;
        case 0x040000c5: dma_ch[1].count.b.b1 =  value; break;
        case 0x040000c6: dma_ch[1].ctrl.b.b0  =  value; break;
        case 0x040000c7: dma_load(1, value);            break;

        case 0x040000c8: dma_ch[2].src.b.b0   =  value; break;
        case 0x040000c9: dma_ch[2].src.b.b1   =  value; break;
        case 0x040000ca: dma_ch[2].src.b.b2   =  value; break;
        case 0x040000cb: dma_ch[2].src.b.b3   =  value; break;
        case 0x040000cc: dma_ch[2].dst.b.b0   =  value; break;
        case 0x040000cd: dma_ch[2].dst.b.b1   =  value; break;
        case 0x040000ce: dma_ch[2].dst.b.b2   =  value; break;
        case 0x040000cf: dma_ch[2].dst.b.b3   =  value; break;
        case 0x040000d0: dma_ch[2].count.b.b0 =  value; break;
        case 0x040000d1: dma_ch[2].count.b.b1 =  value; break;
        case 0x040000d2: dma_ch[2].ctrl.b.b0  =  value; break;
        case 0x040000d3: dma_load(2, value);            break;

        case 0x040000d4: dma_ch[3].src.b.b0   =  value; break;
        case 0x040000d5: dma_ch[3].src.b.b1   =  value; break;
        case 0x040000d6: dma_ch[3].src.b.b2   =  value; break;
        case 0x040000d7: dma_ch[3].src.b.b3   =  value; break;
        case 0x040000d8: dma_ch[3].dst.b.b0   =  value; break;
        case 0x040000d9: dma_ch[3].dst.b.b1   =  value; break;
        case 0x040000da: dma_ch[3].dst.b.b2   =  value; break;
        case 0x040000db: dma_ch[3].dst.b.b3   =  value; break;
        case 0x040000dc: dma_ch[3].count.b.b0 =  value; break;
        case 0x040000dd: dma_ch[3].count.b.b1 =  value; break;
        case 0x040000de: dma_ch[3].ctrl.b.b0  =  value; break;
        case 0x040000df: dma_load(3, value);            break;

        case 0x04000120: sio_data32.b.b0      =  value; break;
        case 0x04000121: sio_data32.b.b1      =  value; break;
        case 0x04000122: sio_data32.b.b2      =  value; break;
        case 0x04000123: sio_data32.b.b3      =  value; break;
        case 0x04000128: sio_cnt.b.b0         =  value; break;
        case 0x04000129: sio_cnt.b.b1         =  value; break;
        case 0x0400012a: sio_data8.b.b0       =  value; break;
        case 0x04000134: r_cnt.b.b0           =  value; break;
        case 0x04000135: r_cnt.b.b1           =  value; break;

        case 0x04000200:
            int_enb.b.b0 = value;
            arm_check_irq();
        break;
        case 0x04000201:
            int_enb.b.b1 = value;
            arm_check_irq();
        break;
        case 0x04000202: int_ack.b.b0        &= ~value; break;
        case 0x04000203: int_ack.b.b1        &= ~value; break;
        case 0x04000204:
            wait_cnt.b.b0 = value;
            update_waitState();
        break;
        case 0x04000205:
            wait_cnt.b.b1 = value;
            update_waitState();
        break;
        case 0x04000206:
            wait_cnt.b.b2 = value;
            update_waitState();
        break;
        case 0x04000207:
            wait_cnt.b.b3 = value;
            update_waitState();
        break;
        case 0x04000208:
            int_enb_m.b.b0 = value;
            arm_check_irq();
        break;
        case 0x04000209:
            int_enb_m.b.b1 = value;
            arm_check_irq();
        break;
        case 0x0400020a:
            int_enb_m.b.b2 = value;
            arm_check_irq();
        break;
        case 0x0400020b:
            int_enb_m.b.b3 = value;
            arm_check_irq();
        break;

        case 0x04000300: post_boot            =  value; break;
        case 0x04000301: int_halt             =  true;  break;
    }
}

void trigger_irq(uint16_t flag) {
    int_ack.w |= flag;

    int_halt = false;

    arm_check_irq();
}

static const uint8_t ws0_s_lut[2] = { 2, 1 };
static const uint8_t ws1_s_lut[2] = { 4, 1 };
static const uint8_t ws2_s_lut[2] = { 8, 1 };
static const uint8_t ws_n_lut[4]  = { 4, 3, 2, 8 };

void update_waitState() {
    waitState_nsq[0] = ws_n_lut[(wait_cnt.w >> 2) & 3];
    waitState_nsq[1] = ws_n_lut[(wait_cnt.w >> 5) & 3];
    waitState_nsq[2] = ws_n_lut[(wait_cnt.w >> 8) & 3];

    waitState_sq[0] = ws0_s_lut[(wait_cnt.w >>  4) & 1];
    waitState_sq[1] = ws1_s_lut[(wait_cnt.w >>  7) & 1];
    waitState_sq[2] = ws2_s_lut[(wait_cnt.w >> 10) & 1];

    int8_t i;

    for (i = 0; i < 3; i++) {
        waitState_nsq_t16[i] = waitState_nsq[i] + 1;
        waitState_sq_t16[i] = waitState_sq[i] + 1;

        waitState_nsq_arm[i] = waitState_nsq_t16[i] + waitState_sq_t16[i];
        waitState_sq_arm[i] = waitState_sq_t16[i] << 1;
    }
}