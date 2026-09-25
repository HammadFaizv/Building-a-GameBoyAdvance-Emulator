#include "square_channel.h"

// PSG square-wave channels 1 (with frequency sweep) and 2.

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
    channel->envelope_volume = 0;
}

void square_channel_clock_length(SquareChannel *channel) {
    if (channel->control_register & (1 << 14)) { // Length enable flag
        uint8_t length_load = channel->control_register & 0x3F;
        if (length_load > 0) {
            length_load--;
            if (length_load == 0) channel->enabled = false;
        }
    }
}

void square_channel_clock_envelope(SquareChannel *channel) {
    if (!channel->enabled) return;
    
    uint8_t env_step = (channel->control_register >> 8) & 0x07;
    if (env_step == 0) return;
    
    if (++channel->envelope_timer >= env_step) {
        channel->envelope_timer = 0;
        bool increase = channel->control_register & (1 << 11);
        if (increase && channel->envelope_volume < 15) {
            channel->envelope_volume++;
        } else if (!increase && channel->envelope_volume > 0) {
            channel->envelope_volume--;
        }
    }
}

void square_channel_clock_sweep(SquareChannel *channel) {
    // Only used by Channel 1
    uint8_t sweep_shift = channel->sweep_register & 0x07;
    if (sweep_shift == 0) return;
    
    uint8_t sweep_time = (channel->sweep_register >> 4) & 0x07;
    if (++channel->sweep_timer >= sweep_time) {
        channel->sweep_timer = 0;
        uint16_t offset = channel->current_frequency >> sweep_shift;
        if (channel->sweep_register & (1 << 3)) { // Decrease
            channel->current_frequency -= offset;
        } else { // Increase
            channel->current_frequency += offset;
            if (channel->current_frequency > 2047) channel->enabled = false;
        }
    }
}

int8_t square_channel_get_sample(SquareChannel *channel) {
    if (!channel->enabled) return 0;
    
    uint8_t duty = (channel->control_register >> 6) & 0x03;
    uint8_t wave_out = duty_table[duty][channel->duty_step];
    
    return wave_out ? channel->envelope_volume : -channel->envelope_volume;
}