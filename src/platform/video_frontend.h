#ifndef GBA_PLATFORM_VIDEO_FRONTEND_H
#define GBA_PLATFORM_VIDEO_FRONTEND_H

/*
 * SDL window/renderer/texture setup and per-frame presentation. The only
 * module that talks to SDL for video, so the core stays portable: the PPU
 * draws into a plain 240x160 BGRA8888 buffer and never sees an SDL type.
 */

#include <stdint.h>
#include <stdbool.h>

#define SCREEN_WIDTH   240
#define SCREEN_HEIGHT  160
#define SCREEN_PITCH   (SCREEN_WIDTH * 4) // bytes per framebuffer row

// Create the window, renderer and texture. `title` is shown in the title bar.
bool video_frontend_init(const char *title);

void video_frontend_uninit(void);

// The framebuffer the PPU renders the current frame into (SCREEN_PITCH bytes
// per row). Valid between video_frontend_init and video_frontend_uninit.
void *video_frontend_lock_framebuffer(void);

// Upload the finished framebuffer and show it.
void video_frontend_present(void);

#endif
