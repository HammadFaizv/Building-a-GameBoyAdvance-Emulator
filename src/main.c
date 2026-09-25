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
#include <string.h>

#include "memory/arm_bus.h"
#include "debug/debugger.h"
#include "platform/input.h"
#include "util/common.h"

const int64_t max_rom_size = 32 * 1024 * 1024;
char rom_save_path[4096];

// CPU clock: 2 ^ 24Hz (~ 16.78 MHz)
#define GBA_CPU_HZ   16777216.0
#define CYCLES_PER_FRAME   280896.0 // 228 scanline per frames * 1232 cycles per scanlines

 // arg:  ./GameBoyAdvance [-d] /path/to/rom.gba
 //       -d  start in the debugger, paused before the first instruction
int main(int argc, char *argv[]) {
    printf("====GameBoy Advance Emulator====\n");
    
    arm_init(); // initialize the processor

    const char *rom_path = NULL;
    bool debug = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d"))
            debug = true;
        else
            rom_path = argv[i];
    }

    if (!rom_path) {
        printf("Error: Invalid arguments\nUsage: %s [-d] rom.gba\n", argv[0]);
        return 0;
    }

    if (debug) {
        dbg_init();
        dbg_request_break();
    }

    // Key bindings live next to the ROM: roms/game.gba -> roms/keybinds.cfg
    char config_path[4096];
    const char *slash = strrchr(rom_path, '/');
    int dir_len = slash ? (int)(slash - rom_path + 1) : 0;

    snprintf(config_path, sizeof(config_path), "%.*s%s", dir_len, rom_path, INPUT_CONFIG_NAME);
    input_load_bindings(config_path);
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
