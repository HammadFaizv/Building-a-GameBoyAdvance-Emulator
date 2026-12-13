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
    │   ├── dbg_server       TCP server that lets tools/xray drive the debugger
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

## X-ray inspector

A Python GUI that shows the emulator's insides live: the screen with sprite,
window and scanline overlays; CPU registers; disassembly with click-to-toggle
breakpoints; memory; every I/O register decoded (including write-only ones);
VRAM tiles; palettes; whole background maps with the visible viewport drawn on
them; OAM; watchpoints and event catches; and a console that runs any `(gba)`
prompt command.

```sh
python3 -m venv tools/xray/.venv                            # once
tools/xray/.venv/bin/pip install -r tools/xray/requirements.txt

bin/GameBoyAdvance -s roms/game.gba                         # 1. emulator with the debug server
tools/xray/.venv/bin/python tools/xray/xray.py              # 2. inspector (reconnects on its own)
```

`-s` listens on 127.0.0.1:7070 (`--port N` to change it); add `-d` to start
paused. With the server on, every stop (breakpoint, step, watchpoint, catch,
Ctrl+C) is handed to the inspector instead of the terminal prompt, and the SDL
window keeps refreshing while stopped, showing the frame as far as the PPU has
drawn it. Keys in the inspector: F5 pause/continue, F10 step over, F11 step
into, Shift+F11 step out, F6 run to the next frame.

The protocol is plain text over TCP (documented in `src/debug/dbg_server.c`),
and `tools/xray/client.py` wraps it for scripts:

```python
from client import GBAClient, VRAM
gba = GBAClient()
gba.pause(); gba.wait_paused()
print(gba.regs()["r"], gba.io()["mosaic"])
vram = gba.read(*VRAM)
gba.breakpoint(0x08000100); gba.cont()
```


# Implementation

Below will be a guide to help on how to build a GameBoy Advance emulator. The guide with start with a module (not necessarrily in an implementation order) and will explain how the actual component works and then explain how implementation works. I will not go through the code that u can copy or ask an llm to do it for you.

A must read documentations : 
* https://gbadev.net/gbadoc/intro.html
* https://www.coranac.com/tonc/text/toc.htm

1. Memory:
The basic idea to build memory will be using 3 layers of function calls.
 * The first layer of functions will explain the timing (memory operation cost)
 * Second will be calling the specific memory type (vram, wram, eeprom)
 * Third, the logic implemented which imitates like hardware.



## Regression tests

Requires GCC, SDL2 development libraries and pthreads; tests run headlessly
without a BIOS image or game ROM. C11 is required for the audio queue atomics.

```sh
make test               # all eight regression programs
make test-sanitize      # same suite with undefined-behavior checks
make test-audio-thread  # audio producer/callback stress test with ThreadSanitizer
```

Every test `.c` begins with its coverage and test method. The suite covers
window/alpha composition, sprite mosaic (including OBJ windows), bitmap BG2
transforms, CPU shifts/flags/PC/writeback, timer overflow ordering, audio queue
publication, bus mirrors/timing, DMA, Flash/EEPROM protocols and save round trips.
Temporary save files are created in `/tmp` and removed after successful tests.
These synthetic regressions do not replace hardware test ROMs or in-game visual
and audio checks; the emulator still renders at scanline granularity.
