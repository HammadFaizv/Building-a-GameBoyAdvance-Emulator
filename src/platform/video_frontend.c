#include <stdio.h>

#include <SDL2/SDL.h>

#include "video_frontend.h"

#define WINDOW_SCALE  2

static SDL_Window   *window;
static SDL_Renderer *renderer;
static SDL_Texture  *texture;

// Rendering into our own buffer (instead of SDL_LockTexture) keeps the row
// pitch fixed at SCREEN_PITCH, which the PPU's address math assumes; the
// texture's own pitch is allowed to differ.
static uint32_t framebuffer[SCREEN_WIDTH * SCREEN_HEIGHT];

bool video_frontend_init(const char *title) {
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0) {
        printf("Error: SDL video init failed: %s\n", SDL_GetError());
        return false;
    }

    window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        SCREEN_WIDTH * WINDOW_SCALE, SCREEN_HEIGHT * WINDOW_SCALE, SDL_WINDOW_RESIZABLE);

    // Flags 0: SDL prefers a GPU renderer and falls back to software. No
    // vsync: speed is paced by timing.c against the GBA's real 16.78MHz clock;
    // vsync would throttle to the monitor's refresh rate and fight that timer.
    if (window) renderer = SDL_CreateRenderer(window, -1, 0);
    
    SDL_RenderSetLogicalSize(renderer, SCREEN_WIDTH, SCREEN_HEIGHT);

    if (renderer) texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA8888,
        SDL_TEXTUREACCESS_STREAMING, SCREEN_WIDTH, SCREEN_HEIGHT);

    if (!texture) {
        printf("Error: could not create the window: %s\n", SDL_GetError());
        video_frontend_uninit();
        return false;
    }

    return true;
}

void video_frontend_uninit(void) {
    if (texture)  SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window)   SDL_DestroyWindow(window);

    texture  = NULL;
    renderer = NULL;
    window   = NULL;

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void *video_frontend_lock_framebuffer(void) {
    return framebuffer;
}

void video_frontend_present(void) {
    SDL_UpdateTexture(texture, NULL, framebuffer, SCREEN_PITCH);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
}
