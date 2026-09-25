#ifndef GBA_PLATFORM_TIMING_H
#define GBA_PLATFORM_TIMING_H

/*
 * Real-time frame pacing so emulation runs at the GBA's native rate (2^24 Hz
 * CPU clock, 280896 cycles per frame, ~59.7275 fps) regardless of host speed
 * or monitor refresh rate.
 */

#define GBA_CPU_HZ        16777216.0
#define CYCLES_PER_FRAME  280896.0 // 228 scanlines * 1232 cycles

// Start pacing from now.
void timing_init(void);

// Block until the next frame's deadline. Deadlines are absolute, so jitter
// does not accumulate into drift; if we fall behind we resync instead of
// running frames back-to-back to catch up.
void timing_sync_frame(void);

#endif
