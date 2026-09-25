#include <stdint.h>

#include <SDL2/SDL.h>

#include "timing.h"

static uint64_t perf_freq;
static uint64_t frame_ticks;
static uint64_t next_frame;

void timing_init(void) {
    perf_freq   = SDL_GetPerformanceFrequency();
    frame_ticks = (uint64_t)((CYCLES_PER_FRAME / GBA_CPU_HZ) * perf_freq);
    next_frame  = SDL_GetPerformanceCounter() + frame_ticks;
}

void timing_sync_frame(void) {
    uint64_t now = SDL_GetPerformanceCounter();

    if (now >= next_frame) {
        // Behind (window dragged, debugger paused...): resync rather than
        // spiral further behind.
        next_frame = now + frame_ticks;
        return;
    }

    uint32_t ms = (uint32_t)((next_frame - now) * 1000 / perf_freq);

    if (ms > 0) SDL_Delay(ms);

    // SDL_Delay only guarantees "at least" with ~1ms granularity, so spin for
    // the remainder to keep the frame length exact.
    while (SDL_GetPerformanceCounter() < next_frame);

    next_frame += frame_ticks;
}
