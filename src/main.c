/*
 * Entry point: argument parsing, BIOS/ROM/save loading, subsystem init,
 * top-level run loop (frame pacing + input polling), and shutdown.
 *
 * Paths are resolved against the executable's folder (bin/), so the emulator
 * works from any working directory:
 *   BIOS   bin/../bios/gba_bios.bin
 *   saves  bin/../saves/<rom name>.sav
 *   keys   <rom folder>/keybinds.cfg
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL2/SDL.h>

#include "core/cpu.h"
#include "memory/arm_bus.h"
#include "memory/backup.h"
#include "ppu/ppu.h"
#include "debug/debugger.h"
#include "debug/dbg_server.h"
#include "platform/video_frontend.h"
#include "platform/audio_frontend.h"
#include "platform/timing.h"
#include "platform/input.h"
#include "util/common.h"

#define BIOS_SIZE      0x4000
#define MAX_ROM_SIZE   (32 * 1024 * 1024)
#define PATH_LEN       4096

static void usage(const char *prog) {
    printf("Usage: %s [-d] [-s] [--port N] path/to/rom.gba\n", prog);
    printf("  -d        start in the debugger, paused before the first instruction\n");
    printf("  -s        run the debug server for tools/xray (the inspector GUI)\n");
    printf("  --port N  debug server port (default %d)\n", DBG_SERVER_DEFAULT_PORT);
}

static char save_path[PATH_LEN];

static void emu_shutdown(void) {
    backup_save_mem(save_path);

    dbg_server_uninit();
    audio_frontend_uninit();
    video_frontend_uninit();
    SDL_Quit();

    arm_uninit();
}

// While the debug server holds the emulator stopped: keep the window alive,
// showing the frame as far as it has been drawn, and honour closing it.
static void debug_idle(void) {
    SDL_Event event;

    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            emu_shutdown();
            exit(0);
        }

        input_handle_event(&event);
    }

    video_frontend_present();
}

// "roms/Pokemon Emerald.gba" -> "Pokemon Emerald"
static void rom_stem(const char *rom_path, char *out, size_t len) {
    const char *name = strrchr(rom_path, '/');
    const char *dot;

    name = name ? name + 1 : rom_path;
    dot  = strrchr(name, '.');

    snprintf(out, len, "%.*s", dot ? (int)(dot - name) : (int)strlen(name), name);
}

static bool load_bios(const char *path) {
    FILE *f = fopen(path, "rb");

    if (!f) {
        printf("Error: GBA BIOS not found at %s\n", path);
        printf("Place it in the bios directory with the name \"gba_bios.bin\".\n");
        return false;
    }

    size_t read = fread(bios, 1, BIOS_SIZE, f);
    fclose(f);

    if (read != BIOS_SIZE) {
        printf("Error: %s is %zu bytes, expected a %d byte GBA BIOS.\n", path, read, BIOS_SIZE);
        return false;
    }

    return true;
}

static bool load_rom(const char *path) {
    FILE *f = fopen(path, "rb");

    if (!f) {
        printf("Error: could not open ROM %s\n", path);
        return false;
    }

    fseek(f, 0, SEEK_END);
    cart_rom_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (cart_rom_size <= 0) {
        printf("Error: %s is empty.\n", path);
        fclose(f);
        return false;
    }

    if (cart_rom_size > MAX_ROM_SIZE) {
        printf("Warning: %s is larger than 32MB; only the first 32MB are loaded.\n", path);
        cart_rom_size = MAX_ROM_SIZE;
    }

    cart_rom_mask = to_pow2(cart_rom_size) - 1;

    size_t read = fread(rom, 1, cart_rom_size, f);
    fclose(f);

    if ((int64_t)read != cart_rom_size) {
        printf("Error: could not read %s\n", path);
        return false;
    }

    return true;
}

int main(int argc, char *argv[]) {
    const char *rom_path = NULL;
    bool debug = false, server = false;
    long port = DBG_SERVER_DEFAULT_PORT;
    int i;

    printf("====GameBoy Advance Emulator====\n");

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d")) {
            debug = true;
        } else if (!strcmp(argv[i], "-s")) {
            server = true;
        } else if (!strcmp(argv[i], "--port") && i + 1 < argc) {
            char *end;
            port = strtol(argv[++i], &end, 10);

            if (*end || port <= 0 || port > 65535) {
                printf("Error: bad port '%s'\n", argv[i]);
                return 1;
            }
        } else if (!rom_path) {
            rom_path = argv[i];
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    if (!rom_path) {
        usage(argv[0]);
        return 1;
    }

    // Before SDL starts, so Ctrl+C breaks into the debugger rather than
    // being turned into a quit event by SDL.
    if (debug || server) dbg_init();

    char *base = SDL_GetBasePath();
    const char *bin_dir = base ? base : "./";

    char name[PATH_LEN], bios_path[PATH_LEN], keys_path[PATH_LEN];
    const char *slash = strrchr(rom_path, '/');

    rom_stem(rom_path, name, sizeof(name));
    snprintf(bios_path, sizeof(bios_path), "%s../bios/gba_bios.bin", bin_dir);
    if (snprintf(save_path, sizeof(save_path), "%s../saves/%s.sav", bin_dir, name) >= (int)sizeof(save_path)) {
        printf("Error: save file path is too long.\n");
        SDL_free(base);
        return 1;
    }
    snprintf(keys_path, sizeof(keys_path), "%.*s%s", slash ? (int)(slash - rom_path + 1) : 0, rom_path, INPUT_CONFIG_NAME);

    arm_init();

    if (!load_bios(bios_path) || !load_rom(rom_path)) {
        arm_uninit();
        SDL_free(base);
        return 1;
    }

    backup_load_mem(save_path);
    input_load_bindings(keys_path);

    char title[256];
    snprintf(title, sizeof(title), "GameBoy Advance - %.200s", name);

    if (!video_frontend_init(title)) {
        arm_uninit();
        SDL_free(base);
        return 1;
    }

    audio_frontend_init();

    if (server && !dbg_server_init(port, debug_idle)) {
        emu_shutdown();
        SDL_free(base);
        return 1;
    }

    arm_reset();

    if (debug) dbg_request_break();

    timing_init();

    bool run = true;

    while (run) {
        run_frame();

        if (server) dbg_server_poll();

        timing_sync_frame();

        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT)
                run = false;
            else
                input_handle_event(&event);
        }
    }

    emu_shutdown();
    SDL_free(base);

    return 0;
}
