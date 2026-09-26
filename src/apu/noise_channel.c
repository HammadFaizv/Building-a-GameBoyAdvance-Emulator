#include "noise_channel.h"

// PSG noise channel 4: LFSR-based pseudo-random noise generator.

#define NOISE_7BIT        (1 << 3)
#define LENGTH_ENABLE     (1 << 14)
#define ENVELOPE_INCREASE (1 << 11)

void noise_channel_reset(NoiseChannel *channel) {
    channel->enabled = false;
    channel->lfsr = 0x7fff;
    channel->timer = 0;
    channel->length_counter = 0;
    channel->envelope_volume = 0;
    channel->envelope_timer = 0;
}

void noise_channel_trigger(NoiseChannel *channel) {
    channel->enabled = true;
    channel->timer = 0;
    channel->lfsr = (channel->frequency_register & NOISE_7BIT) ? 0x007f : 0x7fff;

    channel->length_counter = 64 - (channel->length_envelope_register & 0x3f);

    channel->envelope_volume = channel->length_envelope_register >> 12;
    channel->envelope_timer = 0;
}

static void step_lfsr(NoiseChannel *channel) {
    uint16_t bit = (channel->lfsr ^ (channel->lfsr >> 1)) & 1;

    channel->lfsr = (channel->lfsr >> 1) | (bit << 14);

    if (channel->frequency_register & NOISE_7BIT)
        channel->lfsr = (channel->lfsr & ~(1 << 6)) | (bit << 6);
}

// The LFSR steps at 524288 / r / 2^(s+1) Hz, with r = 0 counting as 0.5:
// that is (r ? 32r : 16) << (s + 1) CPU cycles per step.
void noise_channel_clock(NoiseChannel *channel, uint32_t cycles) {
    if (!channel->enabled) return;

    uint8_t  r      = channel->frequency_register & 0x7;
    uint8_t  s      = (channel->frequency_register >> 4) & 0xf;
    uint32_t period = (r ? r * 32 : 16) << (s + 1);

    channel->timer += cycles;

    while (channel->timer >= period) {
        channel->timer -= period;
        step_lfsr(channel);
    }
}

void noise_channel_clock_length(NoiseChannel *channel) {
    if (!(channel->frequency_register & LENGTH_ENABLE) || !channel->length_counter) return;

    if (--channel->length_counter == 0) channel->enabled = false;
}

void noise_channel_clock_envelope(NoiseChannel *channel) {
    if (!channel->enabled) return;

    uint8_t env_step = (channel->length_envelope_register >> 8) & 0x07;
    if (env_step == 0) return;

    if (++channel->envelope_timer >= env_step) {
        channel->envelope_timer = 0;

        bool increase = channel->length_envelope_register & ENVELOPE_INCREASE;

        if (increase && channel->envelope_volume < 15) {
            channel->envelope_volume++;
        } else if (!increase && channel->envelope_volume > 0) {
            channel->envelope_volume--;
        }
    }
}

int8_t noise_channel_get_sample(NoiseChannel *channel) {
    if (!channel->enabled) return 0;

    int32_t vol = channel->envelope_volume;

    return (channel->lfsr & 1) ? vol * -128 / 15 : vol * 127 / 15;
}
