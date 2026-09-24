/*
 * Entry point: argument parsing, BIOS/ROM/save loading, subsystem init,
 * top-level run loop (frame pacing + input polling), and shutdown.
 *
 * Maps to: GBA_EMU/main.c
 *
 *   1. Parse argv, open BIOS + ROM files.
 *   2. cpu_init() / bus_init() / backup_init() / ppu_init() / apu_init()
 *   3. backup_detect_type() + backup_load() using the loaded ROM.
 *   4. video_frontend_init() / audio_frontend_init() / timing_init()
 *   5. cpu_reset()
 *   6. loop: ppu_run_frame() -> timing_sync_frame() -> poll input/events
 *   7. backup_save(), then tear down every subsystem in reverse order.
 */

#include <stdio.h>
#include <stdlib.h>

#include "memory/arm_bus.h"
#include "util/common.h"

const int64_t max_rom_size = 32 * 1024 * 1024;
char rom_save_path[4096];

// CPU clock: 2 ^ 24Hz (~ 16.78 MHz)
#define GBA_CPU_HZ   16777216.0
#define CYCLES_PER_FRAME   280896.0 // 228 scanline per frames * 1232 cycles per scanlines

 // arg:  ./GameBoyAdvance /path/to/rom.gba
int main(int argc, char *argv[]) {
    printf("====GameBoy Advance Emulator====\n");
    
    arm_init(); // initialize the processor

    if(argc < 2) {
        printf("Error: Invalid arguments\nSpecify ROM file.\n");
        return 0;
    }
    // first step is open bios
    FILE *bios_image;
    bios_image = fopen("../bios/gba_bios.bin", "rb");
    
    if (bios_image == NULL) {
        printf("Error: GBA BIOS not found\nPlace it inside the bios directory with the name \"gba_bios.bin\".\n");
        return 0;
    }
    
    fread(bios, 16384, 1, bios_image);
    fclose(bios_image);
    
    printf("Bios loaded suceess\n");

    return 0;
}
