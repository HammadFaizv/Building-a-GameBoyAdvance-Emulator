#ifndef GBA_APU_WAVE_CHANNEL_H
#define GBA_APU_WAVE_CHANNEL_H

/*
 * PSG wave channel 3: plays a 32- or 64-sample user-defined waveform from wave RAM.
 *
 * Registers:
 *   control_register        SOUND3CNT_L  bit 5 two banks (64 samples),
 *                                        6 bank played, 7 playback on
 *   length_volume_register  SOUND3CNT_H  bits 0-7 length, 13-14 volume
 *                                        (0/100/50/25%), 15 force 75%
 *   frequency_register      SOUND3CNT_X  bits 0-10 frequency, 14 length
 *                                        enable, 15 trigger
 *
 * Wave RAM has two 16-byte banks; the CPU sees the bank that is not playing.
 */

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t control_register;
    uint16_t length_volume_register;
    uint16_t frequency_register;
    uint8_t  wave_ram[32]; // 2 banks x 32 4-bit samples, high nibble first

    // Internal state
    bool     enabled;
    uint16_t timer;          // CPU cycles into the current sample
    uint8_t  sample_index;   // 0-31, or 0-63 in two-bank mode
    uint16_t length_counter; // steps of 1/256s left while length is enabled
} WaveChannel;

void wave_channel_reset(WaveChannel *channel);

// Start the channel (write with bit 15 of the frequency register set).
void wave_channel_trigger(WaveChannel *channel);

// Advance playback by `cycles` CPU cycles.
void wave_channel_clock(WaveChannel *channel, uint32_t cycles);

void wave_channel_clock_length(WaveChannel *channel); // 256 Hz

// Current output, -128..127.
int8_t wave_channel_get_sample(WaveChannel *channel);

// The 16-byte bank the CPU reads and writes at 0x04000090-0x0400009F.
uint8_t *wave_channel_cpu_bank(WaveChannel *channel);

#endif
