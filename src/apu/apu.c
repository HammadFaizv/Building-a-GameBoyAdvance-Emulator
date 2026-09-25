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
    
    square_channel_reset(&apu->square1);
    square_channel_reset(&apu->square2);
    wave_channel_reset(&apu->wave3);
    noise_channel_reset(&apu->noise4);
    
    fifo_channel_reset(&apu->fifo_a);
    fifo_channel_reset(&apu->fifo_b);
    
    apu->sequencer_cycles = 0;
    apu->sample_cycles    = 0;

    apu->left_out  = 0;
    apu->right_out = 0;

    memset(apu->buffer, 0, sizeof(apu->buffer));
    apu->write_cursor = TARGET_LAG;
    apu->play_cursor  = 0;
}

static int16_t clip(int32_t value) {
    if (value > SAMPLE_MAX) return SAMPLE_MAX;
    if (value < SAMPLE_MIN) return SAMPLE_MIN;

    return value;
}

static void clock_frame_sequencer(APU *apu) {
    // Length clocks at 256 Hz
    square_channel_clock_length(&apu->square1);
    square_channel_clock_length(&apu->square2);
    wave_channel_clock_length(&apu->wave3);
    noise_channel_clock_length(&apu->noise4);
    
    // Sweep clocks at 128 Hz
    square_channel_clock_sweep(&apu->square1);
    
    // Envelopes clock at 64 Hz
    square_channel_clock_envelope(&apu->square1);
    square_channel_clock_envelope(&apu->square2);
    noise_channel_clock_envelope(&apu->noise4);
}

static void mix_sample(APU *apu, int32_t *left, int32_t *right) {
    // Fetch individual channel samples
    int16_t sq1 = square_channel_get_sample(&apu->square1);
    int16_t sq2 = square_channel_get_sample(&apu->square2);
    int16_t wav = wave_channel_get_sample(&apu->wave3);
    int16_t noi = noise_channel_get_sample(&apu->noise4);
    
    int16_t dma_a = fifo_channel_get_sample(&apu->fifo_a);
    int16_t dma_b = fifo_channel_get_sample(&apu->fifo_b);
    
    // PSG Panning (SOUNDCNT_L)
    int32_t psg_left = 0, psg_right = 0;
    if (apu->sound_cnt_l & (1 << 12)) psg_left += sq1;
    if (apu->sound_cnt_l & (1 << 13)) psg_left += sq2;
    if (apu->sound_cnt_l & (1 << 14)) psg_left += wav;
    if (apu->sound_cnt_l & (1 << 15)) psg_left += noi;
    
    if (apu->sound_cnt_l & (1 << 8)) psg_right += sq1;
    if (apu->sound_cnt_l & (1 << 9)) psg_right += sq2;
    if (apu->sound_cnt_l & (1 << 10)) psg_right += wav;
    if (apu->sound_cnt_l & (1 << 11)) psg_right += noi;
    
    // DMA Direct Sound Panning (SOUNDCNT_H)
    int32_t direct_left = 0, direct_right = 0;
    if (apu->sound_cnt_h & (1 << 9))  direct_left += dma_a;
    if (apu->sound_cnt_h & (1 << 13)) direct_left += dma_b;
    
    if (apu->sound_cnt_h & (1 << 8))  direct_right += dma_a;
    if (apu->sound_cnt_h & (1 << 12)) direct_right += dma_b;
    
    *left  = psg_left + direct_left;
    *right = psg_right + direct_right;
}

// One stereo sample is produced every APU_SAMPLE_CYCLES; while the master
// enable is off the stream carries silence so the audio thread never replays
// stale data.
void apu_clock(APU *apu, uint32_t cpu_cycles) {
    bool enabled = apu->sound_cnt_x & 0x80;

    if (enabled) {
        apu->sequencer_cycles += cpu_cycles;
        uint32_t sequencer_threshold = CPU_CLOCK_HZ / FRAME_SEQUENCER_RATE;

        while (apu->sequencer_cycles >= sequencer_threshold) {
            apu->sequencer_cycles -= sequencer_threshold;
            clock_frame_sequencer(apu);
        }
    }

    apu->sample_cycles += cpu_cycles;

    while (apu->sample_cycles >= APU_SAMPLE_CYCLES) {
        int32_t left = 0, right = 0;

        apu->sample_cycles -= APU_SAMPLE_CYCLES;

        if (enabled) mix_sample(apu, &left, &right);

        apu->left_out  = clip(left);
        apu->right_out = clip(right);

        apu->buffer[apu->write_cursor++ & APU_BUFFER_MASK] = apu->left_out;
        apu->buffer[apu->write_cursor++ & APU_BUFFER_MASK] = apu->right_out;
    }
}

void apu_write_register(APU *apu, uint32_t address, uint16_t data) {
    // MMIO mapping switch statement here
}

void apu_mix(void *userdata, uint8_t *stream, int len) {
    APU *apu = userdata;
    int16_t *out = (int16_t *)stream;
    int i;

    // Writer lapped the reader (audio device stalled): skip to fresh samples.
    if (apu->write_cursor - apu->play_cursor > APU_BUFFER_SIZE - TARGET_LAG)
        apu->play_cursor = apu->write_cursor - TARGET_LAG;

    for (i = 0; i < len / 2; i += 2) {
        // Underrun (emulation stalled, e.g. paused in the debugger): play silence
        // rather than samples that have not been written yet.
        if ((int32_t)(apu->write_cursor - apu->play_cursor) < 2) {
            out[i] = out[i + 1] = 0;
            continue;
        }

        out[i]     = apu->buffer[apu->play_cursor++ & APU_BUFFER_MASK] * 64;
        out[i + 1] = apu->buffer[apu->play_cursor++ & APU_BUFFER_MASK] * 64;
    }

    // Correct 1/32nd of the lag error each callback, so small speed differences
    // between the emulation and the audio clock never drift into a glitch.
    int32_t error = (int32_t)(apu->write_cursor - apu->play_cursor) - TARGET_LAG;

    apu->play_cursor += (error / 32) & ~1;
}

// Folds both cursors back into the buffer range once they are on the same lap,
// before either can overflow 32 bits. Safe to call as often as you like.
void apu_buffer_wrap(APU *apu) {
    if ((apu->play_cursor / APU_BUFFER_SIZE) == (apu->write_cursor / APU_BUFFER_SIZE)) {
        apu->play_cursor  &= APU_BUFFER_MASK;
        apu->write_cursor &= APU_BUFFER_MASK;
    }
}
