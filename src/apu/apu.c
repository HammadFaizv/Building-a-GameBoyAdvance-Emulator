#include "apu.h"

// Master audio unit: per-cycle clocking of all sound channels, mixing into the output ring buffer, and master volume/enable (SOUNDCNT) registers.
//
// sound.c (sound_clock, sound_mix, sound_buffer_wrap)

void apu_init(void) {
    //TODO: implement
}

void apu_uninit(void) {
    //TODO: implement
}

void apu_clock(uint32_t cycles) {
    //TODO: implement
}

void apu_mix(void *userdata, uint8_t *stream, int32_t len) {
    //TODO: implement
}

void apu_buffer_wrap(void) {
    //TODO: implement
}
