#include "noise_channel.h"

// PSG noise channel 4: LFSR-based pseudo-random noise generator.
// noise_ch handling

void noise_channel_reset(NoiseChannel *channel) {
    channel->enabled = false;
    channel->lfsr = 0x7FFF;
    channel->timer = 0;
    channel->envelope_volume = 0;
}

void noise_channel_clock_length(NoiseChannel *channel) {
    if (channel->frequency_register & (1 << 14)) { // Length flag
        uint8_t length = channel->length_envelope_register & 0x3F;
        if (length > 0) {
            length--;
            if (length == 0) channel->enabled = false;
        }
    }
}

void noise_channel_clock_envelope(NoiseChannel *channel) {
    if (!channel->enabled) return;
    
    uint8_t env_step = (channel->length_envelope_register >> 8) & 0x07;
    if (env_step == 0) return;
    
    if (++channel->envelope_timer >= env_step) {
        channel->envelope_timer = 0;
        bool increase = channel->length_envelope_register & (1 << 11);
        if (increase && channel->envelope_volume < 15) {
            channel->envelope_volume++;
        } else if (!increase && channel->envelope_volume > 0) {
            channel->envelope_volume--;
        }
    }
}

int8_t noise_channel_get_sample(NoiseChannel *channel) {
    if (!channel->enabled) return 0;
    
    bool wide_step = !(channel->frequency_register & (1 << 3));
    
    // Step LFSR
    uint8_t bit = (channel->lfsr & 1) ^ ((channel->lfsr >> 1) & 1);
    channel->lfsr >>= 1;
    channel->lfsr |= (bit << 14);
    if (!wide_step) {
        channel->lfsr &= ~(1 << 6);
        channel->lfsr |= (bit << 6);
    }
    
    uint8_t output_bit = (~channel->lfsr) & 1;
    return output_bit ? channel->envelope_volume : -channel->envelope_volume;
}