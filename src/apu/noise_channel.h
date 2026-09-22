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

//Advance the noise channel by `cycles` cycles (LFSR shift, envelope, length).
void noise_channel_clock(uint32_t cycles);

//Restart the noise channel and reseed the LFSR.
void noise_channel_trigger(void);

//Return the channel's current output sample.
int16_t noise_channel_sample(void);

#endif
