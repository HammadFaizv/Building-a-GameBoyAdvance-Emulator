#ifndef GBA_PLATFORM_VIDEO_FRONTEND_H
#define GBA_PLATFORM_VIDEO_FRONTEND_H

/*
 * SDL window/renderer/texture setup and per-frame presentation. The only module that talks to SDL for video, so the core stays portable.
 *
 * sdl.c, sdl.h (window/renderer/texture parts)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Create the SDL window, renderer and streaming texture.
void video_frontend_init(void);

//Destroy SDL video resources.
void video_frontend_uninit(void);

//Lock the texture and return a writable framebuffer pointer for the PPU.
void* video_frontend_lock_framebuffer(void);

//Unlock the texture and present the finished frame.
void video_frontend_present(void);

#endif
