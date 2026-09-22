#ifndef GBA_APU_SQUARE_CHANNEL_H
#define GBA_APU_SQUARE_CHANNEL_H

/*
 * PSG square-wave channels 1 (with frequency sweep) and 2.
 *
 * sound.c (sqr_ch[] handling, sweep logic)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Advance square channel 0 or 1 by `cycles` cycles (envelope, sweep, length).
void square_channel_clock(uint8_t channel, uint32_t cycles);

//Restart a square channel (handles the SOUNDxCNT_H trigger bit).
void square_channel_trigger(uint8_t channel);

//Return the channel's current output sample.
int16_t square_channel_sample(uint8_t channel);

#endif
