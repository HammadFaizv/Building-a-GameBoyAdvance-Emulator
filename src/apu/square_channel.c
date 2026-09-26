#include "square_channel.h"

// PSG square-wave channels 1 (with frequency sweep) and 2.

#define LENGTH_ENABLE    (1 << 14)
#define ENVELOPE_INCREASE (1 << 11)
#define SWEEP_DECREASE   (1 << 3)

static const uint8_t duty_table[4][8] = {
    {0,0,0,0,0,0,0,1}, // 12.5%
    {1,0,0,0,0,0,0,1}, // 25.0%
    {1,0,0,0,0,1,1,1}, // 50.0%
    {0,1,1,1,1,1,1,0}  // 75.0%
};

void square_channel_reset(SquareChannel *channel) {
    channel->enabled = false;
    channel->timer = 0;
    channel->duty_step = 0;
    channel->length_counter = 0;
    channel->envelope_volume = 0;
    channel->envelope_timer = 0;
    channel->sweep_timer = 0;
    channel->current_frequency = 0;
}

void square_channel_trigger(SquareChannel *channel) {
    channel->enabled = true;
    channel->timer = 0;
    channel->duty_step = 0;

    channel->length_counter = 64 - (channel->control_register & 0x3f);

    channel->envelope_volume = channel->control_register >> 12;
    channel->envelope_timer = 0;

    channel->current_frequency = channel->frequency_register & 0x7ff;
    channel->sweep_timer = 0;
}

// One duty step lasts 16 * (2048 - frequency) cycles: 8 steps make one period
// of 131072 / (2048 - frequency) Hz.
void square_channel_clock(SquareChannel *channel, uint32_t cycles) {
    if (!channel->enabled) return;

    uint32_t period = 16 * (2048 - (channel->frequency_register & 0x7ff));
    uint32_t timer  = channel->timer + cycles;

    channel->duty_step = (channel->duty_step + timer / period) & 7;
    channel->timer     = timer % period;
}

void square_channel_clock_length(SquareChannel *channel) {
    if (!(channel->frequency_register & LENGTH_ENABLE) || !channel->length_counter) return;

    if (--channel->length_counter == 0) channel->enabled = false;
}

void square_channel_clock_envelope(SquareChannel *channel) {
    if (!channel->enabled) return;

    uint8_t env_step = (channel->control_register >> 8) & 0x07;
    if (env_step == 0) return;

    if (++channel->envelope_timer >= env_step) {
        channel->envelope_timer = 0;

        bool increase = channel->control_register & ENVELOPE_INCREASE;

        if (increase && channel->envelope_volume < 15) {
            channel->envelope_volume++;
        } else if (!increase && channel->envelope_volume > 0) {
            channel->envelope_volume--;
        }
    }
}

// Every `sweep_time` ticks the frequency moves by frequency >> shift; going
// past 2047 silences the channel. A sweep time of 0 turns the sweep off.
void square_channel_clock_sweep(SquareChannel *channel) {
    if (!channel->enabled) return;

    uint8_t sweep_time  = (channel->sweep_register >> 4) & 0x07;
    uint8_t sweep_shift = channel->sweep_register & 0x07;

    if (sweep_time == 0) return;
    if (++channel->sweep_timer < sweep_time) return;

    channel->sweep_timer = 0;

    if (sweep_shift == 0) return;

    uint16_t offset = channel->current_frequency >> sweep_shift;
    uint16_t freq   = (channel->sweep_register & SWEEP_DECREASE)
                    ? channel->current_frequency - offset
                    : channel->current_frequency + offset;

    if (freq > 2047) {
        channel->enabled = false;
        return;
    }

    channel->current_frequency  = freq;
    channel->frequency_register = (channel->frequency_register & ~0x7ff) | freq;
}

int8_t square_channel_get_sample(SquareChannel *channel) {
    if (!channel->enabled) return 0;

    uint8_t duty = (channel->control_register >> 6) & 0x03;
    int32_t vol  = channel->envelope_volume;

    return duty_table[duty][channel->duty_step] ? vol * 127 / 15 : vol * -128 / 15;
}
