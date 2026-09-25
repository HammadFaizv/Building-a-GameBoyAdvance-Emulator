#include "wave_channel.h"

// PSG wave channel 3: plays a 32- or 64-sample user-defined waveform from wave RAM.
// wave_ch_handler

void wave_channel_reset(WaveChannel *channel) {
    channel->enabled = false;
    channel->timer = 0;
    channel->sample_index = 0;
}

void wave_channel_clock_length(WaveChannel *channel) {
    if (channel->frequency_register & (1 << 14)) { // Length enable
        uint16_t length = channel->length_volume_register & 0xFF;
        if (length > 0) {
            length--;
            if (length == 0) channel->enabled = false;
        }
    }
}

int8_t wave_channel_get_sample(WaveChannel *channel) {
    if (!channel->enabled) return 0;
    
    uint8_t volume_shift = (channel->length_volume_register >> 13) & 0x07;
    if (volume_shift == 0) return 0; // Muted
    
    uint8_t byte_index = channel->sample_index / 2;
    uint8_t raw_sample = channel->wave_ram[byte_index];
    
    if (channel->sample_index % 2 == 0) {
        raw_sample >>= 4; // High nibble first
    } else {
        raw_sample &= 0x0F; // Low nibble second
    }
    
    // Convert 4-bit unsigned to centered signed audio and apply hardware volume shift
    int8_t output = (int8_t)raw_sample - 8;
    switch (volume_shift) {
        case 1: return output;       // 100%
        case 2: return output >> 1;  // 50%
        case 3: return output >> 2;  // 25%
        case 4: return (output * 3) >> 2; // 75%
        default: return 0;
    }
}
