#ifndef GBA_PLATFORM_TIMING_H
#define GBA_PLATFORM_TIMING_H

/*
 * Real-time frame pacing so emulation runs at the GBA's native rate (2^24 Hz CPU clock, ~59.7275 fps) regardless of host speed or monitor refresh rate.
 *
 * main.c (frame limiter added on top of the original run loop)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Compute the target frame period from the host's performance counter frequency.
void timing_init(void);

//Block until the next frame's deadline, without accumulating drift.
void timing_sync_frame(void);

#endif
