/* Tests audio publication, stereo ordering, full/empty behavior, silence,
 * lag trimming and uint32 cursor wrap. A producer and callback thread also
 * exchange patterned stereo pairs to detect torn/unpublished samples. */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include "../../src/apu/apu.c"
static APU state;
static atomic_bool done;
static void *produce(void *unused) {
    (void)unused;
    for (unsigned i = 1; i < 200000; i++) {
        int16_t value = i % 400 + 1;
        queue_sample(&state, value, -value);
    }
    atomic_store(&done, true);
    return NULL;
}
int main(void) {
    apu_init(&state);
    atomic_store(&state.write_cursor, 0);
    int16_t out[64];
    queue_sample(&state, 7, -7); apu_mix(&state, (uint8_t *)out, sizeof(out));
    assert(out[0] == 448 && out[1] == -448 && out[2] == 0);
    assert(atomic_load(&state.play_cursor) == 2);
    apu_mix(&state, (uint8_t *)out, sizeof(out));
    for (unsigned i = 0; i < 64; i++) assert(out[i] == 0);
    atomic_store(&state.play_cursor, UINT32_MAX - 1);
    atomic_store(&state.write_cursor, UINT32_MAX - 1);
    queue_sample(&state, 9, -9); apu_mix(&state, (uint8_t *)out, 4);
    assert(out[0] == 576 && out[1] == -576);
    assert(atomic_load(&state.play_cursor) == 0);
    for (unsigned i = 0; i < APU_BUFFER_SIZE / 2; i++) queue_sample(&state, 1, -1);
    uint32_t full = atomic_load(&state.write_cursor);
    queue_sample(&state, 2, -2); assert(atomic_load(&state.write_cursor) == full);
    apu_mix(&state, (uint8_t *)out, 4);
    assert(out[0] == 64 && out[1] == -64);
    assert(full - atomic_load(&state.play_cursor) == TARGET_LAG - 2);
    atomic_store(&state.play_cursor, 0); atomic_store(&state.write_cursor, 0);
    pthread_t producer; assert(!pthread_create(&producer, NULL, produce, NULL));
    do {
        apu_mix(&state, (uint8_t *)out, sizeof(out));
        for (unsigned i = 0; i < 64; i += 2) assert(out[i] == -out[i + 1]);
    } while (!atomic_load(&done));
    assert(!pthread_join(producer, NULL));
    puts("Audio queue tests passed");
}
