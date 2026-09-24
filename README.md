# GameBoyAdvance

## Layout

```
GameBoyAdvance/
├── Makefile              Recursive build: src/**/*.c -> build/ -> bin/GameBoyAdvance
├── bios/                 Place gba_bios.bin here
├── roms/                 Place .gba ROM files here
├── saves/                .sav backup files, one per ROM
└── src/
    ├── main.c            Entry point: arg parsing, subsystem init, run loop
    ├── core/              ARM7TDMI CPU
    │   ├── cpu             Register/mode/flag state, pipeline, exec dispatch
    │   ├── cpu_arm          32-bit ARM instruction decoder/executor
    │   ├── cpu_thumb        16-bit Thumb instruction decoder/executor
    │   └── interrupts       Exception vectoring (reset/UND/SWI/abort/IRQ/FIQ)
    ├── memory/            Address space
    │   ├── bus              Address dispatch + wait-state timing
    │   ├── backup           SRAM/Flash/EEPROM save memory + type autodetect
    │   └── dma               DMA channels 0-3
    ├── ppu/               Picture Processing Unit
    │   ├── ppu               Scanline scheduler, blanking IRQs, frame present
    │   ├── background        Text-mode tile maps, affine BGs, bitmap modes
    │   └── sprites            OAM/OBJ rendering
    ├── apu/               Audio Processing Unit
    │   ├── apu                Master clock, mixing, SOUNDCNT
    │   ├── square_channel      PSG channels 1 (sweep) & 2
    │   ├── wave_channel        PSG channel 3 (wave RAM)
    │   ├── noise_channel       PSG channel 4 (LFSR noise)
    │   └── fifo_channel        Direct Sound FIFO A/B
    ├── io/                Memory-mapped registers
    │   ├── io_regs             DISPCNT/DISPSTAT/BGxCNT/etc. register file
    │   ├── timer                Timers 0-3
    │   └── keypad                KEYINPUT
    ├── platform/          SDL-specific frontend (kept isolated from core)
    │   ├── video_frontend       Window/renderer/texture
    │   ├── audio_frontend       Audio device
    │   └── timing                Real-time frame pacing (16.78MHz clock)
    └── util/
        ├── common.h            Shared includes/typedefs
        └── logo.h              Startup ASCII banner
```

## Building

```sh
make        # builds bin/GameBoyAdvance
make clean  # removes build/ and bin/
```

## Porting checklist

Suggested order, each step keeping the tree building:

1. `util/`, `core/cpu*`, `core/interrupts` — get the CPU executing.
2. `memory/bus`, `memory/dma` — wire the address space.
3. `io/io_regs`, `io/timer`, `io/keypad` — registers CPU code depends on.
4. `ppu/*` — get a picture on screen.
5. `memory/backup` — save/load (see the flash-detection fix already applied
   in `GBA_EMU/arm_mem.c` — port that logic, not the old broken version).
6. `apu/*` — audio.
7. `platform/*`, `main.c` — SDL wiring and the top-level run loop, including
   the real-time frame limiter already added to `main.c`.


# Implementation

1. Memory:
The basic idea to build memory will be using 3 layers of function calls.
 * The first layer of functions will explain the timing (memory operation cost)
 * Second will be calling the specific memory type (vram, wram, eeprom)
 * Third, the logic implemented which imitates like hardware.

 ### The entire project will follow a similar structure of working out timing -> specify type of action -> hardware implementation.
 worked on memory bus, backup for rom storage (dma will be later).
 now on core.
 