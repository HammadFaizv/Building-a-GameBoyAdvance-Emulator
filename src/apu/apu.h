#ifndef GBA_APU_APU_H
#define GBA_APU_APU_H

/*
 *
 * Master audio unit: per-cycle clocking of all sound channels, mixing into the output ring buffer, and master volume/enable (SOUNDCNT) registers.
 *
 */

#include <stdint.h>

#include "square_channel.h"
#include "wave_channel.h"
#include "noise_channel.h"
#include "fifo_channel.h"

#define APU_SAMPLE_RATE     32768
#define APU_SAMPLE_CYCLES   (16777216 / APU_SAMPLE_RATE) // CPU cycles per output sample
#define APU_CHANNELS        2                            // interleaved L/R
#define APU_DEVICE_SAMPLES  512                          // samples per SDL callback (~16ms)
#define APU_BUFFER_SIZE     (APU_DEVICE_SAMPLES * 16 * 2) // ring buffer entries, power of two
#define APU_BUFFER_MASK     (APU_BUFFER_SIZE - 1)

typedef struct {
    uint16_t sound_cnt_l; // PSG volume and panning
    uint16_t sound_cnt_h; // Direct Sound volume and timer selection
    uint16_t sound_cnt_x; // Master enable
    uint16_t sound_bias;  // SOUNDBIAS: output bias level and amplitude resolution
    
    SquareChannel square1;
    SquareChannel square2;
    WaveChannel wave3;
    NoiseChannel noise4;
    
    FifoChannel fifo_a;
    FifoChannel fifo_b;

    // FIFO bytes written so far; the 4 samples are pushed once the word is complete
    uint8_t fifo_latch[2][4];
    
    uint32_t sequencer_cycles;
    uint8_t  sequencer_step; // 0-7, ticks at 512 Hz
    uint32_t sample_cycles;

    // Most recent output sample
    int16_t left_out;
    int16_t right_out;

    // Ring buffer between the emulation thread (writes, apu_clock) and the
    // SDL audio thread (reads, apu_mix). Cursors only grow; apu_buffer_wrap
    // folds them back before they overflow.
    int16_t  buffer[APU_BUFFER_SIZE];
    uint32_t write_cursor;
    uint32_t play_cursor;
} APU;

extern APU apu;

void apu_init(APU *apu);
void apu_clock(APU *apu, uint32_t cpu_cycles);
void apu_write_register(APU *apu, uint32_t address, uint16_t data);

// Byte access for the I/O bus (0x04000060-0x040000A7). Writes are merged into
// the 16-bit register and forwarded to apu_write_register; reads return what
// the game sees (write-only bits read as 0).
void    apu_write_byte(APU *apu, uint32_t address, uint8_t value);
uint8_t apu_read_byte(APU *apu, uint32_t address);

// SDL audio callback: pass &apu as the userdata.
void apu_mix(void *userdata, uint8_t *stream, int len);

// Call once per frame.
void apu_buffer_wrap(APU *apu);

#endif
