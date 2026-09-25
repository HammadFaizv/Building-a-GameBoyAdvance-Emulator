#ifndef GBA_APU_NOISE_CHANNEL_H
#define GBA_APU_NOISE_CHANNEL_H

/*
 * PSG noise channel 4: LFSR-based pseudo-random noise generator.
 *
 * sound.c (noise_ch handling)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t length_envelope_register;
    uint16_t frequency_register;
    
    // Internal state
    bool enabled;
    uint16_t timer;
    uint16_t lfsr; // Linear Feedback Shift Register
    uint8_t envelope_volume;
    uint8_t envelope_timer;
} NoiseChannel;

void noise_channel_reset(NoiseChannel *channel);
void noise_channel_clock_length(NoiseChannel *channel);
void noise_channel_clock_envelope(NoiseChannel *channel);
int8_t noise_channel_get_sample(NoiseChannel *channel);

#endif
