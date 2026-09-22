/*
 * Entry point: argument parsing, BIOS/ROM/save loading, subsystem init,
 * top-level run loop (frame pacing + input polling), and shutdown.
 *
 * Maps to: GBA_EMU/main.c
 *
 * TEMPLATE ONLY: no logic ported yet. Intended shape:
 *
 *   1. Parse argv, open BIOS + ROM files.
 *   2. cpu_init() / bus_init() / backup_init() / ppu_init() / apu_init()
 *   3. backup_detect_type() + backup_load() using the loaded ROM.
 *   4. video_frontend_init() / audio_frontend_init() / timing_init()
 *   5. cpu_reset()
 *   6. loop: ppu_run_frame() -> timing_sync_frame() -> poll input/events
 *   7. backup_save(), then tear down every subsystem in reverse order.
 */

 // arg:  ./GBA /path/to/rom.gba
int main(int argc, char *argv[]) {
    //TODO: implement
    return 0;
}
