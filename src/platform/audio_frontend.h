#ifndef GBA_PLATFORM_AUDIO_FRONTEND_H
#define GBA_PLATFORM_AUDIO_FRONTEND_H

/*
 * SDL audio device setup, wiring apu_mix() as the pull-callback that drains
 * the APU's sample ring buffer.
 */

#include <stdbool.h>

// Open the audio device and start playback. Returns false if no device could
// be opened; emulation still works, just silently.
bool audio_frontend_init(void);

void audio_frontend_uninit(void);

#endif
