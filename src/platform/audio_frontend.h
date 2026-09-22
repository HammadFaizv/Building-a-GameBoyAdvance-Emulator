#ifndef GBA_PLATFORM_AUDIO_FRONTEND_H
#define GBA_PLATFORM_AUDIO_FRONTEND_H

/*
 * SDL audio device setup, wiring apu_mix() as the pull-callback.
 *
 * sdl.c, sdl.h (audio device parts)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Open the SDL audio device and start playback.
void audio_frontend_init(void);

//Close the SDL audio device.
void audio_frontend_uninit(void);

#endif
