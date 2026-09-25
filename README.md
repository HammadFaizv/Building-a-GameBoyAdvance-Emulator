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
    │   ├── io_regs             I/O register file; routes timer/keypad ranges below
    │   ├── timer                Timers 0-3 (TMxCNT registers, prescaler, cascade, IRQ)
    │   └── keypad                KEYINPUT/KEYCNT, keypad IRQ
    ├── platform/          SDL-specific frontend (kept isolated from core)
    │   ├── video_frontend       Window/renderer/texture
    │   ├── audio_frontend       Audio device
    │   ├── input                 Keyboard -> button bindings from keybinds.cfg
    │   └── timing                Real-time frame pacing (16.78MHz clock)
    ├── debug/             Interactive debugger (see below)
    │   ├── debugger         Breakpoints, stepping, watchpoints, event catches, prompt
    │   └── disasm           ARM/Thumb disassembler
    └── util/
        ├── common.h            Shared includes/typedefs
        └── logo.h              Startup ASCII banner
```

## Building

```sh
make        # builds bin/GameBoyAdvance
make clean  # removes build/ and bin/
```

## Running

```sh
bin/GameBoyAdvance roms/game.gba
```

Needs `bios/gba_bios.bin`. Saves are written to `saves/<rom name>.sav` when the
window is closed, and loaded from there on the next start. Controls come from
`keybinds.cfg` in the ROM's folder (see `roms/keybinds.cfg`).

## Debugging

```sh
bin/GameBoyAdvance -d roms/game.gba
```

`-d` starts paused before the first instruction; Ctrl+C breaks back into the
`(gba)` prompt while running (press it twice to force-quit). Type `help` for
the full command list. Common ones:

```
b 8000100          breakpoint              s / n / finish   step into / over / out
watch 3007ff0 4 w  stop on write           c                continue
catch vblank       stop on an event        r, bt, io        registers, call stack, I/O
x sp 8, dis        examine / disassemble   set r0 5         change a register
```

Addresses are hex by default. Watchpoints and event catches stop at the next
instruction boundary, after the triggering instruction has finished. The SDL
window does not refresh while the prompt is open.

Each subsystem reports to the debugger from one choke point, behind a single
`if (dbg_enabled)` check: the `arm_exec` loop, the bus read/write functions,
`arm_int`, DMA start, and (once ported) the PPU scanline loop and timer
overflow.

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
 