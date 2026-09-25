#include <stdio.h>

#include <SDL2/SDL.h>

#include "audio_frontend.h"
#include "../apu/apu.h"

static SDL_AudioDeviceID device;

bool audio_frontend_init(void) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        printf("Warning: SDL audio init failed, running without sound: %s\n", SDL_GetError());
        return false;
    }

    SDL_AudioSpec spec = {
        .freq     = APU_SAMPLE_RATE,    // 32768 Hz
        .format   = AUDIO_S16SYS,       // signed 16-bit, native endianness
        .channels = APU_CHANNELS,       // stereo
        .samples  = APU_DEVICE_SAMPLES, // ~16ms per callback
        .callback = apu_mix,
        .userdata = &apu
    };

    // No allowed changes: apu_mix produces exactly this format.
    device = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);

    if (!device) {
        printf("Warning: could not open an audio device, running without sound: %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }

    SDL_PauseAudioDevice(device, 0);

    return true;
}

void audio_frontend_uninit(void) {
    if (device) SDL_CloseAudioDevice(device);

    device = 0;

    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
