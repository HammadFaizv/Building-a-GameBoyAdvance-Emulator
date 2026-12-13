#include <stdbool.h>
#include <string.h>

#include "apu.h"

#define CPU_CLOCK_HZ 16777216
#define FRAME_SEQUENCER_RATE 512 // 512 Hz

// Mixed output range before the final scale in apu_mix (x64 fills int16).
#define SAMPLE_MAX   0x1ff
#define SAMPLE_MIN  -0x200

// How far the reader aims to trail the writer: two SDL callbacks (~31ms), so a
// callback never reads samples the emulation has not produced yet.
#define TARGET_LAG   (APU_DEVICE_SAMPLES * APU_CHANNELS * 2)

APU apu;

void apu_init(APU *apu) {
    apu->sound_cnt_l = 0;
    apu->sound_cnt_h = 0;
    apu->sound_cnt_x = 0;
    apu->sound_bias  = 0;

    memset(apu->fifo_latch, 0, sizeof(apu->fifo_latch));
    
    square_channel_reset(&apu->square1);
    square_channel_reset(&apu->square2);
    wave_channel_reset(&apu->wave3);
    noise_channel_reset(&apu->noise4);
    
    fifo_channel_reset(&apu->fifo_a);
    fifo_channel_reset(&apu->fifo_b);
    
    apu->sequencer_cycles = 0;
    apu->sequencer_step   = 0;
    apu->sample_cycles    = 0;

    apu->left_out  = 0;
    apu->right_out = 0;

    memset(apu->buffer, 0, sizeof(apu->buffer));
    atomic_init(&apu->write_cursor, TARGET_LAG);
    atomic_init(&apu->play_cursor, 0);
}

static int16_t clip(int32_t value) {
    if (value > SAMPLE_MAX) return SAMPLE_MAX;
    if (value < SAMPLE_MIN) return SAMPLE_MIN;

    return value;
}

// 512 Hz frame sequencer, 8 steps: length on even steps (256 Hz), sweep on
// steps 2 and 6 (128 Hz), envelope on step 7 (64 Hz).
static void clock_frame_sequencer(APU *apu) {
    uint8_t step = apu->sequencer_step;

    if ((step & 1) == 0) {
        square_channel_clock_length(&apu->square1);
        square_channel_clock_length(&apu->square2);
        wave_channel_clock_length(&apu->wave3);
        noise_channel_clock_length(&apu->noise4);
    }

    if (step == 2 || step == 6) square_channel_clock_sweep(&apu->square1);

    if (step == 7) {
        square_channel_clock_envelope(&apu->square1);
        square_channel_clock_envelope(&apu->square2);
        noise_channel_clock_envelope(&apu->noise4);
    }

    apu->sequencer_step = (step + 1) & 7;
}

// SOUNDCNT_L master PSG volume 0-7, as a multiplier out of 0x100
static const int32_t psg_volume[8] = { 0x000, 0x024, 0x049, 0x06d, 0x092, 0x0b6, 0x0db, 0x100 };

// SOUNDCNT_H bits 0-1: PSG share of the mix, 25%/50%/100% (3 is prohibited;
// treated as 200% like the original)
static const int32_t psg_ratio_shift[4] = { 10, 9, 8, 7 };

static void mix_sample(APU *apu, int32_t *left, int32_t *right) {
    int32_t sq1 = square_channel_get_sample(&apu->square1);
    int32_t sq2 = square_channel_get_sample(&apu->square2);
    int32_t wav = wave_channel_get_sample(&apu->wave3);
    int32_t noi = noise_channel_get_sample(&apu->noise4);

    uint16_t cnt_l = apu->sound_cnt_l;
    uint16_t cnt_h = apu->sound_cnt_h;

    // PSG panning: SOUNDCNT_L bits 8-11 right, 12-15 left
    int32_t psg_left = 0, psg_right = 0;

    if (cnt_l & (1 << 12)) psg_left = clip(psg_left + sq1);
    if (cnt_l & (1 << 13)) psg_left = clip(psg_left + sq2);
    if (cnt_l & (1 << 14)) psg_left = clip(psg_left + wav);
    if (cnt_l & (1 << 15)) psg_left = clip(psg_left + noi);

    if (cnt_l & (1 <<  8)) psg_right = clip(psg_right + sq1);
    if (cnt_l & (1 <<  9)) psg_right = clip(psg_right + sq2);
    if (cnt_l & (1 << 10)) psg_right = clip(psg_right + wav);
    if (cnt_l & (1 << 11)) psg_right = clip(psg_right + noi);

    psg_left  = (psg_left  * psg_volume[(cnt_l >> 4) & 7]) >> psg_ratio_shift[cnt_h & 3];
    psg_right = (psg_right * psg_volume[(cnt_l >> 0) & 7]) >> psg_ratio_shift[cnt_h & 3];

    // Direct Sound: SOUNDCNT_H bit 2/3 selects 100% (else 50%) for FIFO A/B,
    // bits 8-9 route A right/left, bits 12-13 route B right/left
    int32_t dma_a = ((int32_t)fifo_channel_get_sample(&apu->fifo_a) * 2) >> !(cnt_h & (1 << 2));
    int32_t dma_b = ((int32_t)fifo_channel_get_sample(&apu->fifo_b) * 2) >> !(cnt_h & (1 << 3));

    int32_t direct_left = 0, direct_right = 0;

    if (cnt_h & (1 <<  9)) direct_left  = clip(direct_left  + dma_a);
    if (cnt_h & (1 << 13)) direct_left  = clip(direct_left  + dma_b);
    if (cnt_h & (1 <<  8)) direct_right = clip(direct_right + dma_a);
    if (cnt_h & (1 << 12)) direct_right = clip(direct_right + dma_b);

    *left  = psg_left  + direct_left;
    *right = psg_right + direct_right;
}

// Drop a new sample when full; overwriting an unread slot would race with
// the callback. Unsigned cursor subtraction also works across uint32 wrap.
static void queue_sample(APU *apu, int16_t left, int16_t right) {
    uint32_t write = atomic_load_explicit(&apu->write_cursor, memory_order_relaxed);
    uint32_t read = atomic_load_explicit(&apu->play_cursor, memory_order_acquire);
    if (write - read > APU_BUFFER_SIZE - 2) return;
    apu->buffer[write & APU_BUFFER_MASK] = left;
    apu->buffer[(write + 1) & APU_BUFFER_MASK] = right;
    atomic_store_explicit(&apu->write_cursor, write + 2, memory_order_release);
}

// One stereo sample is produced every APU_SAMPLE_CYCLES; while the master
// enable is off the stream carries silence so the audio thread never replays
// stale data.
// Everything advances in steps of one output sample (512 CPU cycles): the
// frame sequencer, then each channel's waveform, then the mix is sampled.
// While the master enable is off the stream carries silence so the audio
// thread never replays stale data.
void apu_clock(APU *apu, uint32_t cpu_cycles) {
    const uint32_t sequencer_period = CPU_CLOCK_HZ / FRAME_SEQUENCER_RATE;

    apu->sample_cycles += cpu_cycles;

    while (apu->sample_cycles >= APU_SAMPLE_CYCLES) {
        int32_t left = 0, right = 0;

        apu->sample_cycles -= APU_SAMPLE_CYCLES;

        if (apu->sound_cnt_x & 0x80) {
            apu->sequencer_cycles += APU_SAMPLE_CYCLES;

            while (apu->sequencer_cycles >= sequencer_period) {
                apu->sequencer_cycles -= sequencer_period;
                clock_frame_sequencer(apu);
            }

            square_channel_clock(&apu->square1, APU_SAMPLE_CYCLES);
            square_channel_clock(&apu->square2, APU_SAMPLE_CYCLES);
            wave_channel_clock(&apu->wave3, APU_SAMPLE_CYCLES);
            noise_channel_clock(&apu->noise4, APU_SAMPLE_CYCLES);

            mix_sample(apu, &left, &right);
        }

        apu->left_out  = clip(left);
        apu->right_out = clip(right);

        queue_sample(apu, apu->left_out, apu->right_out);
    }
}

#define SOUND_TRIGGER   (1 << 15) // restart bit in each channel's frequency/control register
#define FIFO_A_RESET    (1 << 11) // SOUNDCNT_H
#define FIFO_B_RESET    (1 << 15)
#define MASTER_ENABLE   (1 << 7)  // SOUNDCNT_X

void apu_write_register(APU *apu, uint32_t address, uint16_t data) {
    // With the master enable off only the PSG registers (0x60-0x81) are locked;
    // Direct Sound, SOUNDBIAS, wave RAM and the FIFOs stay writable.
    if (!(apu->sound_cnt_x & MASTER_ENABLE) && address < 0x04000082) {
        return;
    }

    switch (address) {
        /* --- Channel 1: Square with Sweep --- */
        case 0x04000060: 
            apu->square1.sweep_register = data; 
            break;
        case 0x04000062: 
            apu->square1.control_register = data; 
            break;
        case 0x04000064: 
            apu->square1.frequency_register = data;
            // Bit 15 is the initialization/trigger flag
            if (data & SOUND_TRIGGER) {
                square_channel_trigger(&apu->square1);
            }
            break;

        /* --- Channel 2: Square (No Sweep) --- */
        case 0x04000068: 
            apu->square2.control_register = data; 
            break;
        case 0x0400006C: 
            apu->square2.frequency_register = data;
            if (data & SOUND_TRIGGER) {
                square_channel_trigger(&apu->square2);
            }
            break;

        /* --- Channel 3: Custom Waveform --- */
        case 0x04000070: 
            apu->wave3.control_register = data; 
            break;
        case 0x04000072: 
            apu->wave3.length_volume_register = data; 
            break;
        case 0x04000074: 
            apu->wave3.frequency_register = data;
            if (data & SOUND_TRIGGER) {
                wave_channel_trigger(&apu->wave3);
            }
            break;

        /* --- Channel 4: Noise --- */
        case 0x04000078: 
            apu->noise4.length_envelope_register = data; 
            break;
        case 0x0400007C: 
            apu->noise4.frequency_register = data;
            if (data & SOUND_TRIGGER) {
                noise_channel_trigger(&apu->noise4);
            }
            break;

        /* --- Master Audio Controls --- */
        case 0x04000080: 
            // SOUNDCNT_L: PSG Volume and Left/Right Panning
            apu->sound_cnt_l = data; 
            break;
        case 0x04000082: 
            // SOUNDCNT_H: Direct Sound (DMA) Volume and Timer selection.
            // The FIFO reset bits act on write and are not stored.
            if (data & FIFO_A_RESET) fifo_channel_reset(&apu->fifo_a);
            if (data & FIFO_B_RESET) fifo_channel_reset(&apu->fifo_b);

            apu->sound_cnt_h = data & ~(FIFO_A_RESET | FIFO_B_RESET);
            break;
        case 0x04000084: 
            // SOUNDCNT_X: only the master enable (bit 7) is writable; bits 0-3
            // are channel status, computed on read.
            apu->sound_cnt_x = data & MASTER_ENABLE;

            // Powering off resets the PSG registers (0x60-0x81) and silences
            // the PSG channels. Direct Sound (SOUNDCNT_H) is not affected.
            if (!(data & MASTER_ENABLE)) {
                apu->square1.sweep_register = apu->square1.control_register = apu->square1.frequency_register = 0;
                apu->square2.control_register = apu->square2.frequency_register = 0;
                apu->wave3.control_register = apu->wave3.length_volume_register = apu->wave3.frequency_register = 0;
                apu->noise4.length_envelope_register = apu->noise4.frequency_register = 0;
                apu->sound_cnt_l = 0;

                apu->square1.enabled = apu->square2.enabled = false;
                apu->wave3.enabled = apu->noise4.enabled = false;
            }
            break;

        case 0x04000088:
            apu->sound_bias = data;
            break;

        /* --- Direct Sound FIFOs (Typically written via DMA) --- */
        case 0x040000A0: // FIFO A (Lower 16 bits of 32-bit push)
        case 0x040000A2: // FIFO A (Upper 16 bits of 32-bit push)
            fifo_channel_push(&apu->fifo_a, (int8_t)(data & 0xFF));
            fifo_channel_push(&apu->fifo_a, (int8_t)((data >> 8) & 0xFF));
            break;
            
        case 0x040000A4: // FIFO B (Lower 16 bits of 32-bit push)
        case 0x040000A6: // FIFO B (Upper 16 bits of 32-bit push)
            fifo_channel_push(&apu->fifo_b, (int8_t)(data & 0xFF));
            fifo_channel_push(&apu->fifo_b, (int8_t)((data >> 8) & 0xFF));
            break;
            
        default:
            /* Handle Wave RAM (0x04000090 - 0x0400009F) which holds the 
               32 4-bit samples for Channel 3 */
            if (address >= 0x04000090 && address <= 0x0400009F) {
                uint8_t index = address - 0x04000090;
                uint8_t *bank = wave_channel_cpu_bank(&apu->wave3);

                bank[index]     = data & 0xFF;
                bank[index + 1] = (data >> 8) & 0xFF;
            }
            break;
    }
}

// Current contents of a 16-bit register, as the base a byte write is merged
// into. Trigger bits are write-only: carrying one over would restart the
// channel on every write to the other byte.
static uint16_t stored_register(APU *apu, uint32_t address) {
    switch (address) {
        case 0x04000060: return apu->square1.sweep_register;
        case 0x04000062: return apu->square1.control_register;
        case 0x04000064: return apu->square1.frequency_register & ~SOUND_TRIGGER;
        case 0x04000068: return apu->square2.control_register;
        case 0x0400006c: return apu->square2.frequency_register & ~SOUND_TRIGGER;
        case 0x04000070: return apu->wave3.control_register;
        case 0x04000072: return apu->wave3.length_volume_register;
        case 0x04000074: return apu->wave3.frequency_register & ~SOUND_TRIGGER;
        case 0x04000078: return apu->noise4.length_envelope_register;
        case 0x0400007c: return apu->noise4.frequency_register & ~SOUND_TRIGGER;
        case 0x04000080: return apu->sound_cnt_l;
        case 0x04000082: return apu->sound_cnt_h;
        case 0x04000084: return apu->sound_cnt_x;
        case 0x04000088: return apu->sound_bias;

        default:
            if (address >= 0x04000090 && address <= 0x0400009f) {
                uint8_t i = address - 0x04000090;
                uint8_t *bank = wave_channel_cpu_bank(&apu->wave3);

                return bank[i] | (bank[i + 1] << 8);
            }
            return 0;
    }
}

void apu_write_byte(APU *apu, uint32_t address, uint8_t value) {
    // FIFOs: each byte is a sample. A 32-bit word goes in whole once its last
    // byte arrives, or not at all if it doesn't fit (as the original fifo_copy).
    if (address >= 0x040000a0 && address <= 0x040000a7) {
        uint8_t      id    = (address >> 2) & 1;
        uint8_t     *latch = apu->fifo_latch[id];
        FifoChannel *fifo  = id ? &apu->fifo_b : &apu->fifo_a;

        latch[address & 3] = value;

        if ((address & 3) == 3 && fifo->size + 4 <= FIFO_CAPACITY) {
            uint32_t base = address & ~3u;

            apu_write_register(apu, base,     latch[0] | (latch[1] << 8));
            apu_write_register(apu, base + 2, latch[2] | (latch[3] << 8));
        }
        return;
    }

    uint32_t aligned = address & ~1u;
    uint16_t current = stored_register(apu, aligned);
    uint16_t merged  = (address & 1) ? (current & 0x00ff) | (value << 8)
                                     : (current & 0xff00) | value;

    apu_write_register(apu, aligned, merged);
}

uint8_t apu_read_byte(APU *apu, uint32_t address) {
    uint16_t value, readable;

    switch (address & ~1u) {
        case 0x04000060: value = apu->square1.sweep_register;           readable = 0x007f; break;
        case 0x04000062: value = apu->square1.control_register;         readable = 0xffc0; break;
        case 0x04000064: value = apu->square1.frequency_register;       readable = 0x4000; break;
        case 0x04000068: value = apu->square2.control_register;         readable = 0xffc0; break;
        case 0x0400006c: value = apu->square2.frequency_register;       readable = 0x4000; break;
        case 0x04000070: value = apu->wave3.control_register;           readable = 0x00e0; break;
        case 0x04000072: value = apu->wave3.length_volume_register;     readable = 0xe000; break;
        case 0x04000074: value = apu->wave3.frequency_register;         readable = 0x4000; break;
        case 0x04000078: value = apu->noise4.length_envelope_register;  readable = 0xff00; break;
        case 0x0400007c: value = apu->noise4.frequency_register;        readable = 0x40ff; break;
        case 0x04000080: value = apu->sound_cnt_l;                      readable = 0xff77; break;
        case 0x04000082: value = apu->sound_cnt_h;                      readable = 0x770f; break;
        case 0x04000088: value = apu->sound_bias;                       readable = 0xc3ff; break;

        case 0x04000084:
            value = (apu->sound_cnt_x & MASTER_ENABLE) |
                    (apu->square1.enabled << 0) | (apu->square2.enabled << 1) |
                    (apu->wave3.enabled   << 2) | (apu->noise4.enabled  << 3);
            readable = 0x008f;
            break;

        default:
            if (address >= 0x04000090 && address <= 0x0400009f)
                return wave_channel_cpu_bank(&apu->wave3)[address - 0x04000090];
            return 0; // unused addresses and the write-only FIFOs
    }

    value &= readable;

    return (address & 1) ? value >> 8 : value & 0xff;
}

void apu_mix(void *userdata, uint8_t *stream, int len) {
    APU *apu = userdata;
    memset(stream, 0, len);
    int16_t *out = (int16_t *)stream;
    uint32_t read = atomic_load_explicit(&apu->play_cursor, memory_order_relaxed);
    uint32_t write = atomic_load_explicit(&apu->write_cursor, memory_order_acquire);
    uint32_t available = write - read;

    // Only the consumer skips old samples. Never advance beyond published data.
    if (available > TARGET_LAG + APU_DEVICE_SAMPLES * APU_CHANNELS) {
        read = write - TARGET_LAG;
        available = TARGET_LAG;
    }
    unsigned samples = len / sizeof(int16_t);
    for (unsigned i = 0; i + 1 < samples && available >= 2; i += 2) {
        out[i] = apu->buffer[read & APU_BUFFER_MASK] * 64;
        out[i + 1] = apu->buffer[(read + 1) & APU_BUFFER_MASK] * 64;
        read += 2;
        available -= 2;
    }
    atomic_store_explicit(&apu->play_cursor, read, memory_order_release);
}
