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

typedef struct {
    uint16_t sweep_register;
    uint16_t control_register;
    uint16_t frequency_register;
    
    // Internal state
    bool enabled;
    uint16_t timer;
    uint8_t duty_step;
    uint8_t envelope_volume;
    uint8_t envelope_timer;
    uint16_t sweep_timer;
    uint16_t current_frequency;
} SquareChannel;

void square_channel_reset(SquareChannel *channel);
void square_channel_clock_length(SquareChannel *channel);
void square_channel_clock_envelope(SquareChannel *channel);
void square_channel_clock_sweep(SquareChannel *channel);
int8_t square_channel_get_sample(SquareChannel *channel);

#endif
