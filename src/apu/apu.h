#ifndef GBA_APU_APU_H
#define GBA_APU_APU_H

/*
 * Master audio unit: per-cycle clocking of all sound channels, mixing into the output ring buffer, and master volume/enable (SOUNDCNT) registers.
 *
 * sound.c (sound_clock, sound_mix, sound_buffer_wrap)
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Allocate the mixing ring buffer and reset channel state.
void apu_init(void);

//Release audio resources.
void apu_uninit(void);

//Advance all sound channels by `cycles` CPU clock cycles.
void apu_clock(uint32_t cycles);

//SDL audio callback: fill `stream` with `len` bytes mixed from the ring buffer.
void apu_mix(void *userdata, uint8_t *stream, int32_t len);

//Prevent the mix ring-buffer read/write cursors from overflowing; call once per frame.
void apu_buffer_wrap(void);

#endif
