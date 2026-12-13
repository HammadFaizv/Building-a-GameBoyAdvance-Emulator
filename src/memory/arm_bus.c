#include "arm_bus.h"
#include "../io/io_regs.h"
#include "../debug/debugger.h"
// Unified memory bus: dispatches CPU reads/writes to BIOS, EWRAM, IWRAM, I/O, palette, VRAM, OAM, ROM or backup memory by address, and models wait-state cycle costs.

#define EEPROM_WRITE 2
#define EEPROM_READ 3

uint8_t *bios;
uint8_t *wram;
uint8_t *iwram;
uint8_t *pram;
uint8_t *vram;
uint8_t *oam;
uint8_t *rom;
uint8_t *eeprom;
uint8_t *sram;
uint8_t *flash;

uint32_t palette[0x200];
uint32_t bios_op;
int64_t cart_rom_size;
uint32_t cart_rom_mask;
uint16_t eeprom_idx;

uint32_t flash_bank = 0;

typedef enum {
    IDLE,
    ERASE,
    WRITE,
    BANK_SWITCH
} flash_mode_e;

flash_mode_e flash_mode = IDLE;

bool flash_id_mode = false;

bool flash_used = false;

bool eeprom_used = false;
bool eeprom_read = false;

uint32_t eeprom_addr = 0;
uint32_t eeprom_addr_read = 0;

uint8_t eeprom_buff[0x100];
// BUS LOOKUP TABLE
// Region   Address     BusWidth  Memory
// --------|-----------|---------|------------------------
// 0x0	    0x00000000	4 bytes	  BIOS
// 0x1	    0x01000000	4 bytes	  Unused
// 0x2	    0x02000000	2 bytes	  EWRAM (External, 16-bit)
// 0x3	    0x03000000	4 bytes	  IWRAM (Internal, 32-bit)
// 0x4	    0x04000000	4 bytes	  I/O Registers
// 0x5	    0x05000000	2 bytes	  Palette RAM
// 0x6	    0x06000000	2 bytes	  VRAM
// 0x7	    0x07000000	4 bytes	  OAM
// 0x8–0xD	0x08000000+	2 bytes	  ROM (16-bit cartridge bus)
// 0xE, 0xF	0x0E000000+	1 byte	  SRAM
static const uint8_t bus_size_lookup[16]  = { 4, 4, 2, 4, 4, 2, 2, 4, 2, 2, 2, 2, 2, 2, 1, 1 };

// timing for seq and nseq
static void arm_access(uint32_t address, access_type_e at) {
    uint8_t cycles = 1;
    // check cartridge region
    if (address & 0x08000000) {
        if (at == NON_SEQ)
            cycles += waitState_nsq[(address >> 25) & 3];
        else
            cycles += waitState_sq[(address >> 25) & 3];
    } else if ((address >> 24) == 2) {
        cycles += 2;
    }

    arm_cycles += cycles;
}
// check bus width & access bus
static void arm_access_bus(uint32_t address, uint8_t size, access_type_e at) {
    uint8_t lut_idx = (address >> 24) & 0xf;
    uint8_t bus_size = bus_size_lookup[lut_idx];

    if (bus_size < size) {
        arm_access(address + 0, at);
        arm_access(address + 2, SEQUENTIAL);
    } else {
        arm_access(address, at);
    }
}

//Memory read
static uint8_t mem_read_bios(uint32_t address) {
    if ((address | arm_registers.reg[15]) < 0x4000)
        return bios[address & 0x3fff];
    else
        return bios_op;
}

static uint8_t mem_read_wram(uint32_t address) {
    return wram[address & 0x3ffff];
}

static uint8_t mem_read_iwram(uint32_t address) {
    return iwram[address & 0x7fff];
}

static uint8_t mem_read_pram(uint32_t address) {
    return pram[address & 0x3ff];
}

static uint8_t mem_read_vram(uint32_t address) {
    return vram[address & (address & 0x10000 ? 0x17fff : 0x1ffff)];
}

static uint8_t mem_read_oam(uint32_t address) {
    return oam[address & 0x3ff];
}

static uint8_t mem_read_cart_rom(uint32_t address) {
    return rom[address & cart_rom_mask];
}
// check if reading eeprom or cart rom
static uint8_t mem_read_rom_eep(uint32_t address, uint8_t offset) {
    if (eeprom_used &&
        ((cart_rom_size >  0x1000000 && (address >>  8) == 0x0dffff) ||
         (cart_rom_size <= 0x1000000 && (address >> 24) == 0x00000d))) {
         if (!offset) {
             uint8_t mode = eeprom_buff[0] >> 6;

             switch (mode) {
                 case EEPROM_WRITE: return 1;
                 case EEPROM_READ: {
                    uint8_t value = 0;

                    if (eeprom_idx >= 4) {
                        uint8_t idx = ((eeprom_idx - 4) >> 3) & 7;
                        uint8_t bit = ((eeprom_idx - 4) >> 0) & 7;

                        value = (eeprom[eeprom_addr_read | idx] >> (bit ^ 7)) & 1;
                    }

                    eeprom_idx++;

                    return value;
                 }
             }
         }
    } else {
        return mem_read_cart_rom(address);
    }

    return 0;
}

static uint8_t mem_read_flash(uint32_t address) {
    if (flash_id_mode) {
        //This is the Flash ROM ID, we return Sanyo ID code
        switch (address) {
            case 0x0e000000: return 0x62;
            case 0x0e000001: return 0x13;
        }
    } else if (flash_used) {
        return flash[flash_bank | (address & 0xffff)];
    } else {
        return sram[address & 0xffff];
    }

    return 0;
}
// decode which addr to read at
static uint8_t arm_decode_read(uint32_t address, uint8_t offset) {
    switch (address >> 24) {
        case 0x0: return mem_read_bios(address);
        case 0x2: return mem_read_wram(address);
        case 0x3: return mem_read_iwram(address);
        case 0x4: return io_read(address);
        case 0x5: return mem_read_pram(address);
        case 0x6: return mem_read_vram(address);
        case 0x7: return mem_read_oam(address);

        case 0x8:
        case 0x9:
            return mem_read_cart_rom(address);

        case 0xa:
        case 0xb:
            return mem_read_cart_rom(address);

        case 0xc:
        case 0xd:
            return mem_read_rom_eep(address, offset);

        case 0xe:
        case 0xf:
            return mem_read_flash(address);
    }

    return 0;
}

#define IS_OPEN_BUS(a)  (((a) >> 28) || ((a) >= 0x00004000 && (a) < 0x02000000))

uint8_t arm_readByte(uint32_t address) {
    uint8_t value = arm_decode_read(address, 0);

    if (!(address & 0x08000000)) {
        io_open_bus &= ((address >> 24) == 4);

        if (IS_OPEN_BUS(address) || io_open_bus)
            value = arm_pipe[1];
    }

    if (dbg_watch_active) dbg_on_mem_read(address, 1, value);

    return value;
}

uint32_t arm_readHalfWord(uint32_t address) {
    uint32_t a = address & ~1;
    uint8_t  s = address &  1;

    uint32_t value =
        arm_decode_read(a | 0, 0) << 0 |
        arm_decode_read(a | 1, 1) << 8;

    if (!(a & 0x08000000)) {
        io_open_bus &= ((a >> 24) == 4);

        if (a < 0x4000 && arm_registers.reg[15] >= 0x4000)
            value = bios_op     & 0xffff;
        else if (IS_OPEN_BUS(a) || io_open_bus)
            value = arm_pipe[1] & 0xffff;
    }

    value = ROR(value, s << 3);

    if (dbg_watch_active) dbg_on_mem_read(a, 2, value);

    return value;
}

uint32_t arm_readWord(uint32_t address) {
    uint32_t a = address & ~3;
    uint8_t  s = address &  3;

    uint32_t value =
        arm_decode_read(a | 0, 0) <<  0 |
        arm_decode_read(a | 1, 1) <<  8 |
        arm_decode_read(a | 2, 2) << 16 |
        (uint32_t)arm_decode_read(a | 3, 3) << 24;

    if (!(a & 0x08000000)) {
        io_open_bus &= ((a >> 24) == 4);

        if (a < 0x4000 && arm_registers.reg[15] >= 0x4000)
            value = bios_op;
        else if (IS_OPEN_BUS(a) || io_open_bus)
            value = arm_pipe[1];
    }

    value = ROR(value, s << 3);

    if (dbg_watch_active) dbg_on_mem_read(a, 4, value);

    return value;
}

uint8_t arm_readByte_nsq(uint32_t address) {
    arm_access_bus(address, ARM_BYTE_SZ, NON_SEQ);

    return arm_readByte(address);
}

uint32_t arm_readHalfWord_nsq(uint32_t address) {
    arm_access_bus(address, ARM_HWORD_SZ, NON_SEQ);

    return arm_readHalfWord(address);
}

uint32_t arm_readWord_nsq(uint32_t address) {
    arm_access_bus(address, ARM_WORD_SZ, NON_SEQ);

    return arm_readWord(address);
}

uint8_t arm_readByte_sq(uint32_t address) {
    arm_access_bus(address, ARM_BYTE_SZ, SEQUENTIAL);

    return arm_readByte(address);
}

uint32_t arm_readHalfWord_sq(uint32_t address) {
    arm_access_bus(address, ARM_HWORD_SZ, SEQUENTIAL);

    return arm_readHalfWord(address);
}

uint32_t arm_readWord_sq(uint32_t address) {
    arm_access_bus(address, ARM_WORD_SZ, SEQUENTIAL);

    return arm_readWord(address);
}

//Memory write
static void mem_write_wram(uint32_t address, uint8_t value) {
    wram[address & 0x3ffff] = value;
}

static void mem_write_iwram(uint32_t address, uint8_t value) {
    iwram[address & 0x7fff] = value;
}

static void mem_write_pram(uint32_t address, uint8_t value) {
    pram[address & 0x3ff] = value;

    address &= 0x3fe;

    uint16_t pixel = pram[address] | (pram[address + 1] << 8);

    uint8_t r = ((pixel >>  0) & 0x1f) << 3;
    uint8_t g = ((pixel >>  5) & 0x1f) << 3;
    uint8_t b = ((pixel >> 10) & 0x1f) << 3;

    uint32_t rgba = 0xff;

    rgba |= (r | (r >> 5)) <<  8;
    rgba |= (g | (g >> 5)) << 16;
    rgba |= (b | (b >> 5)) << 24;

    palette[address >> 1] = rgba;
}

static void mem_write_vram(uint32_t address, uint8_t value) {
    vram[address & (address & 0x10000 ? 0x17fff : 0x1ffff)] = value;
}

static void mem_write_oam(uint32_t address, uint8_t value) {
    oam[address & 0x3ff] = value;
}

static void mem_write_eeprom(uint32_t address, uint8_t offset, uint8_t value) {
    if (!offset &&
    ((cart_rom_size >  0x1000000 && (address >>  8) == 0x0dffff) ||
     (cart_rom_size <= 0x1000000 && (address >> 24) == 0x00000d))) {
        if (eeprom_idx == 0) {
            //First write, erase buffer
            eeprom_read = false;

            uint16_t i;

            for (i = 0; i < 0x100; i++)
                eeprom_buff[i] = 0;
        }

        uint8_t idx = (eeprom_idx >> 3) & 0xff;
        uint8_t bit = (eeprom_idx >> 0) & 0x7;

        eeprom_buff[idx] |= (value & 1) << (bit ^ 7);

        if (++eeprom_idx == dma_ch[3].count.w) {
            //Last write, process buffer
            uint8_t mode = eeprom_buff[0] >> 6;

            //Value is only valid if bit 1 is set (2 or 3, READ = 2)
            if (mode & EEPROM_READ) {
                bool eep_512b = (eeprom_idx == 2 + 6 + (mode == EEPROM_WRITE ? 64 : 0) + 1);

                if (eep_512b)
                    eeprom_addr =   eeprom_buff[0] & 0x3f;
                else
                    eeprom_addr = ((eeprom_buff[0] & 0x3f) << 8) | eeprom_buff[1];

                eeprom_addr <<= 3;

                if (mode == EEPROM_WRITE) {
                    //Perform write to actual EEPROM buffer
                    uint8_t buff_addr = eep_512b ? 1 : 2;

                    for (unsigned i = 0; i < 8; i++)
                        eeprom[(eeprom_addr + i) & 0x1fff] = eeprom_buff[buff_addr + i];
                } else {
                    eeprom_addr_read = eeprom_addr;
                }

                eeprom_idx = 0;
            }
        }

        eeprom_used = true;
    }
}

static void mem_write_flash(uint32_t address, uint8_t value) {
    if (flash_mode == WRITE) {
        flash[flash_bank | (address & 0xffff)] = value;

        flash_mode = IDLE;
    } else if (flash_mode == BANK_SWITCH && address == 0x0e000000) {
        flash_bank = (value & 1) << 16;

        flash_mode = IDLE;
    } else if (sram[0x5555] == 0xaa && sram[0x2aaa] == 0x55) {
        if (address == 0x0e005555) {
            //Command to do something on Flash ROM
            switch (value) {
                //Erase all
                case 0x10:
                    if (flash_mode == ERASE) {
                        uint32_t idx;

                        for (idx = 0; idx < 0x20000; idx++) {
                            flash[idx] = 0xff;
                        }

                        flash_mode = IDLE;
                    }
                break;

                case 0x80: flash_mode    = ERASE;       break;
                case 0x90: flash_id_mode = true;        break;
                case 0xa0: flash_mode    = WRITE;       break;
                case 0xb0: flash_mode    = BANK_SWITCH; break;
                case 0xf0: flash_id_mode = false;       break;
            }

            //We try to guess that the game uses flash if it
            //writes the specific flash commands to the save memory region
            if (flash_mode || flash_id_mode) {
                flash_used = true;
            }
        } else if (flash_mode == ERASE && value == 0x30) {
            uint32_t bank_s = address & 0xf000;
            uint32_t bank_e = bank_s + 0x1000;
            uint32_t idx;

            for (idx = bank_s; idx < bank_e; idx++) {
                flash[flash_bank | idx] = 0xff;
            }

            flash_mode = IDLE;
        }
    }

    sram[address & 0xffff] = value;
}

static void arm_decode_write(uint32_t address, uint8_t offset, uint8_t value) {
    switch (address >> 24) {
        case 0x2: mem_write_wram(address, value); break;
        case 0x3: mem_write_iwram(address, value); break;
        case 0x4: io_write(address, value); break;
        case 0x5: mem_write_pram(address, value); break;
        case 0x6: mem_write_vram(address, value); break;
        case 0x7: mem_write_oam(address, value); break;

        case 0xc:
        case 0xd:
            mem_write_eeprom(address, offset, value); break;

        case 0xe:
        case 0xf:
            mem_write_flash(address, value); break;
    }
}

void arm_writeByte(uint32_t address, uint8_t value) {
    uint8_t ah = address >> 24;

    if (ah == 7) return; //OAM doesn't supposrt 8 bits writes

    if (dbg_watch_active) dbg_on_mem_write(address, 1, value);

    if (ah > 4 && ah < 8) {
        arm_decode_write(address + 0, 0, value);
        arm_decode_write(address + 1, 1, value);
    } else {
        arm_decode_write(address, 0, value);
    }
}

void arm_writeHalfWord(uint32_t address, uint16_t value) {
    uint32_t a = address & ~1;

    if (dbg_watch_active) dbg_on_mem_write(a, 2, value);

    arm_decode_write(a | 0, 0, (uint8_t)(value >> 0));
    arm_decode_write(a | 1, 1, (uint8_t)(value >> 8));
}

void arm_writeWord(uint32_t address, uint32_t value) {
    uint32_t a = address & ~3;

    if (dbg_watch_active) dbg_on_mem_write(a, 4, value);

    arm_decode_write(a | 0, 0, (uint8_t)(value >>  0));
    arm_decode_write(a | 1, 1, (uint8_t)(value >>  8));
    arm_decode_write(a | 2, 2, (uint8_t)(value >> 16));
    arm_decode_write(a | 3, 3, (uint8_t)(value >> 24));
}

void arm_writeByte_nsq(uint32_t address, uint8_t value) {
    arm_access_bus(address, ARM_BYTE_SZ, NON_SEQ);

    arm_writeByte(address, value);
}

void arm_writeHalfWord_nsq(uint32_t address, uint16_t value) {
    arm_access_bus(address, ARM_HWORD_SZ, NON_SEQ);

    arm_writeHalfWord(address, value);
}

void arm_writeWord_nsq(uint32_t address, uint32_t value) {
    arm_access_bus(address, ARM_WORD_SZ, NON_SEQ);

    arm_writeWord(address, value);
}

void arm_writeByte_sq(uint32_t address, uint8_t value) {
    arm_access_bus(address, ARM_BYTE_SZ, SEQUENTIAL);

    arm_writeByte(address, value);
}

void arm_writeHalfWord_sq(uint32_t address, uint16_t value) {
    arm_access_bus(address, ARM_HWORD_SZ, SEQUENTIAL);

    arm_writeHalfWord(address, value);
}

void arm_writeWord_sq(uint32_t address, uint32_t value) {
    arm_access_bus(address, ARM_WORD_SZ, SEQUENTIAL);

    arm_writeWord(address, value);
}
