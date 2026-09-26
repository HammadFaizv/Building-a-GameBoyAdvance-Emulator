#include "wave_channel.h"

// PSG wave channel 3: plays a 32- or 64-sample user-defined waveform from wave RAM.

#define WAVE_TWO_BANKS  (1 << 5)
#define WAVE_PLAYBACK   (1 << 7)
#define WAVE_FORCE_75   (1 << 15)
#define LENGTH_ENABLE   (1 << 14)

static uint8_t play_bank(WaveChannel *channel) {
    return (channel->control_register >> 6) & 1;
}

void wave_channel_reset(WaveChannel *channel) {
    channel->enabled = false;
    channel->timer = 0;
    channel->sample_index = 0;
    channel->length_counter = 0;
}

void wave_channel_trigger(WaveChannel *channel) {
    channel->enabled = true;
    channel->timer = 0;
    channel->sample_index = 0;
    channel->length_counter = 256 - (channel->length_volume_register & 0xff);
}

// One 4-bit sample lasts 8 * (2048 - frequency) cycles (2097152 / (2048 - f) Hz).
void wave_channel_clock(WaveChannel *channel, uint32_t cycles) {
    if (!channel->enabled) return;

    uint32_t period  = 8 * (2048 - (channel->frequency_register & 0x7ff));
    uint32_t timer   = channel->timer + cycles;
    uint8_t  samples = (channel->control_register & WAVE_TWO_BANKS) ? 64 : 32;

    channel->sample_index = (channel->sample_index + timer / period) % samples;
    channel->timer        = timer % period;
}

void wave_channel_clock_length(WaveChannel *channel) {
    if (!(channel->frequency_register & LENGTH_ENABLE) || !channel->length_counter) return;

    if (--channel->length_counter == 0) channel->enabled = false;
}

int8_t wave_channel_get_sample(WaveChannel *channel) {
    if (!channel->enabled || !(channel->control_register & WAVE_PLAYBACK)) return 0;

    // Playback starts in the selected bank; two-bank mode runs on into the other.
    uint8_t nibble = (play_bank(channel) * 32 + channel->sample_index) & 63;
    uint8_t byte   = channel->wave_ram[nibble >> 1];
    int32_t sample = ((nibble & 1) ? byte & 0x0f : byte >> 4) - 8;

    if (channel->length_volume_register & WAVE_FORCE_75) {
        sample = (sample >> 2) * 3;
    } else {
        switch ((channel->length_volume_register >> 13) & 3) {
            case 0: return 0;
            case 1:                break; // 100%
            case 2: sample >>= 1;  break; // 50%
            case 3: sample >>= 2;  break; // 25%
        }
    }

    return sample >= 0 ? sample * 127 / 7 : sample * 16;
}

uint8_t *wave_channel_cpu_bank(WaveChannel *channel) {
    return &channel->wave_ram[(play_bank(channel) ^ 1) * 16];
}
