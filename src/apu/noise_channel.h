#ifndef GBA_APU_NOISE_CHANNEL_H
#define GBA_APU_NOISE_CHANNEL_H

/*
 * PSG noise channel 4: LFSR-based pseudo-random noise generator.
 *
 * Registers:
 *   length_envelope_register  SOUND4CNT_L  bits 0-5 length, 8-10 envelope
 *                                          step, 11 envelope increase, 12-15 volume
 *   frequency_register        SOUND4CNT_H  bits 0-2 divider r, 3 7-bit LFSR,
 *                                          4-7 shift s, 14 length enable, 15 trigger
 */

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t length_envelope_register;
    uint16_t frequency_register;

    // Internal state
    bool     enabled;
    uint32_t timer;          // CPU cycles into the current LFSR step
    uint16_t lfsr;           // Linear Feedback Shift Register
    uint8_t  length_counter; // steps of 1/256s left while length is enabled
    uint8_t  envelope_volume;
    uint8_t  envelope_timer;
} NoiseChannel;

void noise_channel_reset(NoiseChannel *channel);

// Start the channel (write with bit 15 of the frequency register set).
void noise_channel_trigger(NoiseChannel *channel);

// Advance the LFSR by `cycles` CPU cycles.
void noise_channel_clock(NoiseChannel *channel, uint32_t cycles);

void noise_channel_clock_length(NoiseChannel *channel);   // 256 Hz
void noise_channel_clock_envelope(NoiseChannel *channel); //  64 Hz

// Current output, -128..127.
int8_t noise_channel_get_sample(NoiseChannel *channel);

#endif
