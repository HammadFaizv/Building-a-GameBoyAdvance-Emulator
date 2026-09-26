#ifndef GBA_APU_SQUARE_CHANNEL_H
#define GBA_APU_SQUARE_CHANNEL_H

/*
 * PSG square-wave channels 1 (with frequency sweep) and 2.
 *
 * Registers (channel 2 has no sweep register):
 *   sweep_register      SOUND1CNT_L  bits 0-2 shift, 3 decrease, 4-6 period
 *   control_register    SOUNDxCNT_H  bits 0-5 length, 6-7 duty, 8-10 envelope
 *                                    step, 11 envelope increase, 12-15 volume
 *   frequency_register  SOUNDxCNT_X  bits 0-10 frequency, 14 length enable,
 *                                    15 trigger
 */

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t sweep_register;
    uint16_t control_register;
    uint16_t frequency_register;

    // Internal state
    bool     enabled;
    uint16_t timer;          // CPU cycles into the current duty step
    uint8_t  duty_step;      // 0-7 position in the duty pattern
    uint8_t  length_counter; // steps of 1/256s left while length is enabled
    uint8_t  envelope_volume;
    uint8_t  envelope_timer;
    uint16_t sweep_timer;
    uint16_t current_frequency; // sweep's working copy of the frequency
} SquareChannel;

void square_channel_reset(SquareChannel *channel);

// Start the channel (write with bit 15 of the frequency register set).
void square_channel_trigger(SquareChannel *channel);

// Advance the waveform by `cycles` CPU cycles.
void square_channel_clock(SquareChannel *channel, uint32_t cycles);

void square_channel_clock_length(SquareChannel *channel);   // 256 Hz
void square_channel_clock_envelope(SquareChannel *channel); //  64 Hz
void square_channel_clock_sweep(SquareChannel *channel);    // 128 Hz, channel 1 only

// Current output, -128..127.
int8_t square_channel_get_sample(SquareChannel *channel);

#endif
