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

typedef struct {
    uint16_t control_register;
    uint16_t length_volume_register;
    uint16_t frequency_register;
    uint8_t wave_ram[16]; // 32 4-bit samples packed into 16 bytes
    
    // Internal state
    bool enabled;
    uint16_t timer;
    uint8_t sample_index;
    bool bank_switch;
} WaveChannel;

void wave_channel_reset(WaveChannel *channel);
void wave_channel_clock_length(WaveChannel *channel);
int8_t wave_channel_get_sample(WaveChannel *channel);

#endif
