/* Tests RAM/VRAM mirrors, unaligned bus rotations and access cycles; DMA
 * word copies, source/destination movement, repeat and reload; Flash program,
 * bank and erase commands; EEPROM serial write/read; SRAM/Flash/EEPROM save
 * round trips. Uses the real core and synthetic RAM, with a temporary file
 * removed at exit; no commercial ROM, BIOS image or window is required. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "core/cpu.h"
#include "memory/arm_bus.h"
#include "memory/dma.h"
#include "memory/backup.h"
#include "io/io_regs.h"

static void command(uint8_t value) {
    arm_writeByte(0x0e005555, 0xaa);
    arm_writeByte(0x0e002aaa, 0x55);
    arm_writeByte(0x0e005555, value);
}
static void serial(unsigned mode, unsigned address, uint64_t data) {
    dma_ch[3].count.w = mode == 2 ? 73 : 9;
    eeprom_idx = 0;
    arm_writeHalfWord(0x0d000000, 1);
    arm_writeHalfWord(0x0d000000, mode & 1);
    for (int bit = 5; bit >= 0; bit--) arm_writeHalfWord(0x0d000000, (address >> bit) & 1);
    if (mode == 2) for (int bit = 63; bit >= 0; bit--)
        arm_writeHalfWord(0x0d000000, (data >> bit) & 1);
    arm_writeHalfWord(0x0d000000, 0);
}
int main(void) {
    arm_init();
    memset(wram, 0, 0x40000); memset(iwram, 0, 0x8000);
    memset(sram, 0, 0x10000); memset(flash, 0xff, 0x20000);
    memset(rom, 0, 256); cart_rom_size = 256; cart_rom_mask = 255;
    arm_registers.reg[15] = 0x03000008;
    arm_writeWord(0x02000000, 0x87654321);
    assert(arm_readWord(0x02040000) == 0x87654321);
    assert(arm_readWord(0x02000001) == 0x21876543);
    arm_writeHalfWord(0x06010000, 0x1234);
    assert(arm_readHalfWord(0x06018000) == 0x1234);
    arm_cycles = 0; arm_readWord_nsq(0x02000000); assert(arm_cycles == 6);
    arm_cycles = 0; arm_readWord_nsq(0x03000000); assert(arm_cycles == 1);

    dma_ch[0].ctrl.w = DMA_ENB | DMA_32;
    dma_count[0] = 2; dma_src_addr[0] = 0x02000000; dma_dst_addr[0] = 0x03000000;
    arm_writeWord(0x02000004, 0xaabbccdd); dma_transfer(IMMEDIATELY);
    assert(arm_readWord(0x03000000) == 0x87654321);
    assert(arm_readWord(0x03000004) == 0xaabbccdd);
    assert(!(dma_ch[0].ctrl.w & DMA_ENB));
    dma_ch[0].ctrl.w = DMA_ENB | DMA_32 | DMA_REP | (3 << 5) | (VBLANK << 12);
    dma_ch[0].count.w = dma_count[0] = 1;
    dma_ch[0].dst.w = dma_dst_addr[0] = 0x03000100;
    dma_src_addr[0] = 0x02000000;
    dma_transfer(VBLANK); dma_transfer(VBLANK);
    assert(arm_readWord(0x03000100) == 0xaabbccdd);
    assert(dma_dst_addr[0] == 0x03000100 && dma_count[0] == 1);
    dma_ch[0].ctrl.w = 0;

    command(0xa0); arm_writeByte(0x0e000123, 0x42);
    assert(flash_used && arm_readByte(0x0e000123) == 0x42);
    command(0xb0); arm_writeByte(0x0e000000, 1);
    command(0xa0); arm_writeByte(0x0e000123, 0x24);
    assert(arm_readByte(0x0e000123) == 0x24 && flash[0x123] == 0x42);
    command(0x80); arm_writeByte(0x0e005555, 0xaa);
    arm_writeByte(0x0e002aaa, 0x55); arm_writeByte(0x0e000123, 0x30);
    assert(flash[0x10123] == 0xff && flash[0x123] == 0x42);

    serial(2, 3, UINT64_C(0x123456789abcdef0)); serial(3, 3, 0);
    for (unsigned i = 0; i < 4; i++) assert(arm_readHalfWord(0x0d000000) == 0);
    uint64_t received = 0;
    for (unsigned i = 0; i < 64; i++) received = (received << 1) | arm_readHalfWord(0x0d000000);
    assert(received == UINT64_C(0x123456789abcdef0));

    char path[] = "/tmp/gba-save-test-XXXXXX";
    int fd = mkstemp(path); assert(fd >= 0); close(fd);
    uint8_t *memories[] = {sram, flash, eeprom};
    for (unsigned i = 0; i < 3; i++) {
        flash_used = i == 1; eeprom_used = i == 2;
        memories[i][17] = 0x80 + i; backup_save_mem(path);
        memories[i][17] = 0; backup_load_mem(path);
        assert(memories[i][17] == 0x80 + i);
    }
    assert(!unlink(path)); arm_uninit();
    puts("Bus, DMA and backup tests passed");
}
