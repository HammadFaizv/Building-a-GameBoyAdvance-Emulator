#ifndef GBA_APU_WAVE_CHANNEL_H
#define GBA_APU_WAVE_CHANNEL_H

/*
 * PSG wave channel 3: plays a 32- or 64-sample user-defined waveform from wave RAM.
 *
 * sound.c (wave_ch handling, wave_reset)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Advance the wave channel by `cycles` cycles.
void wave_channel_clock(uint32_t cycles);

//Restart wave channel playback.
void wave_channel_trigger(void);

//Reset the read position/sample count for the configured bank size.
void wave_channel_reset_position(void);

//Return the channel's current output sample.
int16_t wave_channel_sample(void);

#endif
