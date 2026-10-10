#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "debugger.h"
#include "dbg_server.h"
#include "disasm.h"
#include "../core/cpu.h"
#include "../memory/arm_bus.h"
#include "../memory/dma.h"
#include "../io/io_regs.h"
#include "../io/keypad.h"
#include "../io/timer.h"

#define MAX_BREAKPOINTS  64
#define MAX_WATCHPOINTS  32
#define MAX_FRAMES       128
#define MAX_ARGS         8
#define NO_ADDR          0xffffffffu

enum { WATCH_READ = 1, WATCH_WRITE = 2 };

typedef enum { RUN, STEP_INTO, STEP_OVER, STEP_OUT, RUN_TO } run_mode_e;
typedef enum { FRAME_CALL, FRAME_EXCEPTION } frame_kind_e;

typedef struct {
    uint32_t addr;
    uint32_t hits;
} breakpoint_t;

typedef struct {
    uint32_t addr;
    uint32_t len;
    uint8_t  kind;
} watchpoint_t;

// Shadow call stack entry: `ret` is where execution resumes once this frame
// returns (bit 0 set for Thumb), `from` is the instruction that entered it.
typedef struct {
    uint32_t     from;
    uint32_t     ret;
    frame_kind_e kind;
    uint32_t     vector;
} frame_t;

bool dbg_enabled      = false;
bool dbg_watch_active = false;

static volatile sig_atomic_t break_requested = 0;
static volatile sig_atomic_t in_prompt       = 0;

static struct {
    breakpoint_t bp[MAX_BREAKPOINTS];
    int          bp_count;

    watchpoint_t wp[MAX_WATCHPOINTS];
    int          wp_count;

    frame_t frames[MAX_FRAMES];
    int     depth;

    run_mode_e mode;
    uint32_t   step_left;
    int        target_depth;
    uint32_t   run_to;
    uint32_t   skip_addr; // Thumb BL suffix: a step never stops half-way through the pair

    uint8_t  catch_exc;   // bit per vector index (vector >> 2)
    bool     catch_vblank;
    bool     vblank_once; // one-shot catch_vblank, for frame stepping
    bool     catch_hblank;
    int32_t  catch_line;
    uint8_t  catch_dma;   // bit per channel
    uint8_t  catch_timer; // bit per timer

    bool stop_pending;
    char reason[192];

    bool     trace;
    uint32_t cur_pc;
    uint64_t insn_count;
    uint64_t frame_count;

    char     last_line[256];
    uint32_t x_next;
    uint32_t x_count;
    char     x_fmt;
    uint32_t dis_next;
    uint32_t dis_count;
    bool     dis_thumb;
} dbg;

static const char *reg_names[16] = {
    "r0", "r1", "r2",  "r3",  "r4",  "r5", "r6", "r7",
    "r8", "r9", "r10", "r11", "r12", "sp", "lr", "pc"
};

static const char *exc_names[8] = { "reset", "und", "swi", "pabt", "dabt", "addr26", "irq", "fiq" };

//================CPU state helpers================

static uint32_t exec_pc(void) {
    return arm_registers.reg[15] - (arm_in_thumb() ? 4 : 8);
}

static const char *mode_name(uint8_t mode) {
    switch (mode) {
        case ARM_USR: return "usr";
        case ARM_FIQ: return "fiq";
        case ARM_IRQ: return "irq";
        case ARM_SVC: return "svc";
        case ARM_MON: return "mon";
        case ARM_ABT: return "abt";
        case ARM_UND: return "und";
        case ARM_SYS: return "sys";
        default:      return "???";
    }
}

// Reload the pipeline at `addr` from inside the debugger. The execute loop must
// not skip its PC increment afterwards (that skip belongs to branches), and the
// refill fetches are not charged to the emulated program.
static void set_pc(uint32_t addr) {
    uint32_t cycles = arm_cycles;

    arm_registers.reg[15] = addr;
    arm_r15_align();
    arm_load_pipe();

    pipe_reload = false;
    arm_cycles  = cycles;
    dbg.cur_pc  = exec_pc();
}

//================Side-effect free memory access================
// The debugger must never go through the bus: that would charge cycles,
// trigger I/O side effects, and fire watchpoints.

static uint32_t rom_mask(void) {
    return cart_rom_mask ? cart_rom_mask : 0x1ffffff;
}

static uint8_t *mem_ptr(uint32_t addr) {
    switch (addr >> 24) {
        case 0x0: return addr < 0x4000 ? &bios[addr] : NULL;
        case 0x2: return &wram[addr & 0x3ffff];
        case 0x3: return &iwram[addr & 0x7fff];
        case 0x5: return &pram[addr & 0x3ff];
        case 0x6: return &vram[addr & (addr & 0x10000 ? 0x17fff : 0x1ffff)];
        case 0x7: return &oam[addr & 0x3ff];

        case 0x8: case 0x9:
        case 0xa: case 0xb:
        case 0xc: case 0xd:
            return &rom[addr & rom_mask()];

        case 0xe: case 0xf:
            return flash_used ? &flash[flash_bank | (addr & 0xffff)] : &sram[addr & 0xffff];

        default:
            return NULL; // I/O registers have read side effects; use the `io` command
    }
}

static bool peek(uint32_t addr, uint8_t size, uint32_t *out) {
    uint32_t v = 0;
    uint8_t i;

    for (i = 0; i < size; i++) {
        uint8_t *p = mem_ptr(addr + i);
        if (!p) return false;
        v |= (uint32_t)*p << (i * 8);
    }

    *out = v;
    return true;
}

static bool poke(uint32_t addr, uint8_t size, uint32_t value) {
    uint8_t i;

    for (i = 0; i < size; i++) {
        if (!mem_ptr(addr + i)) return false;
    }

    for (i = 0; i < size; i++) {
        *mem_ptr(addr + i) = value >> (i * 8);
    }

    return true;
}

//================Output================

static void set_reason(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dbg.reason, sizeof(dbg.reason), fmt, ap);
    va_end(ap);
}

// First event wins: several hooks can fire during one instruction (e.g. an LDM
// touching two watched words); the prompt reports the first.
static void request_stop(const char *fmt, ...) {
    if (dbg.stop_pending) return;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dbg.reason, sizeof(dbg.reason), fmt, ap);
    va_end(ap);

    dbg.stop_pending = true;
}

static int find_bp(uint32_t addr) {
    int i;

    for (i = 0; i < dbg.bp_count; i++) {
        if (dbg.bp[i].addr == addr) return i;
    }

    return -1;
}

// Prints one disassembled line and returns the instruction size.
static int print_insn(uint32_t addr, bool thumb) {
    char raw[16], text[96];
    int size;

    if (thumb) {
        uint32_t op, next = 0;

        if (!peek(addr, 2, &op)) {
            snprintf(raw, sizeof(raw), "????");
            snprintf(text, sizeof(text), "<unreadable>");
            size = 2;
        } else {
            peek(addr + 2, 2, &next);
            size = disasm_thumb(addr, op, next, text, sizeof(text));

            if (size == 4)
                snprintf(raw, sizeof(raw), "%04x %04x", op, next);
            else
                snprintf(raw, sizeof(raw), "%04x", op);
        }
    } else {
        uint32_t op;

        if (!peek(addr, 4, &op)) {
            snprintf(raw, sizeof(raw), "????????");
            snprintf(text, sizeof(text), "<unreadable>");
        } else {
            snprintf(raw, sizeof(raw), "%08x", op);
            disasm_arm(addr, op, text, sizeof(text));
        }

        size = 4;
    }

    bool current = addr == dbg.cur_pc;
    bool bp      = find_bp(addr) >= 0;
    const char *mark = current ? (bp ? "*>" : "=>") : (bp ? "* " : "  ");

    printf("%s 0x%08x: %-9s  %s\n", mark, addr, raw, text);

    return size;
}

//================Shadow call stack================

static void push_frame(uint32_t from, uint32_t ret, frame_kind_e kind, uint32_t vector) {
    if (dbg.depth == MAX_FRAMES) {
        memmove(&dbg.frames[0], &dbg.frames[1], sizeof(frame_t) * (MAX_FRAMES - 1));
        dbg.depth--;
    }

    frame_t f = { from, ret, kind, vector };
    dbg.frames[dbg.depth++] = f;
}

// Arriving at a frame's return address pops it, plus anything above it that
// never returned normally (longjmp, a task switch, a clobbered LR).
static void pop_frames(uint32_t pc) {
    int i;

    for (i = dbg.depth - 1; i >= 0; i--) {
        if ((dbg.frames[i].ret & ~1u) == pc) {
            dbg.depth = i;
            return;
        }
    }
}

// SWIs and interrupts are pushed by dbg_on_exception instead, since they enter
// through arm_int rather than a branch.
static void record_call(uint32_t pc, bool thumb) {
    uint32_t op  = arm_pipe[0];
    uint32_t lr  = arm_registers.reg[14] & ~1u;
    uint32_t ret = NO_ADDR;
    uint32_t from = pc;

    if (thumb) {
        uint16_t t  = op & 0xffff;
        uint8_t  rm = (t >> 3) & 0xf;

        uint32_t prev;

        if ((t & 0xf800) == 0xf800 || (t & 0xf800) == 0xe800) {
            ret = (pc + 2) | 1;
            if (peek(pc - 2, 2, &prev) && (prev & 0xf800) == 0xf000) from = pc - 2;
        } else if ((t & 0xff80) == 0x4780) {
            ret = (pc + 2) | 1;
        }
        else if ((t & 0xff87) == 0x4700 && rm != 14 && lr == pc + 2)
            ret = (pc + 2) | 1; // mov lr, pc; bx rN
    } else {
        uint8_t cond = op >> 28;

        if (cond == 0xf) {
            if ((op & 0x0e000000) == 0x0a000000) ret = pc + 4;
        } else if (arm_cond(cond)) {
            if ((op & 0x0f000000) == 0x0b000000 || (op & 0x0ffffff0) == 0x012fff30)
                ret = pc + 4;
            else if ((op & 0x0ffffff0) == 0x012fff10 && (op & 0xf) != 14 && lr == pc + 4)
                ret = pc + 4; // mov lr, pc; bx rN
        }
    }

    if (ret != NO_ADDR) push_frame(from, ret, FRAME_CALL, 0);
}

//================Argument parsing================

static int parse_reg(const char *s) {
    int i;

    for (i = 0; i < 16; i++) {
        if (!strcmp(s, reg_names[i])) return i;
    }

    if (!strcmp(s, "r13"))  return 13;
    if (!strcmp(s, "r14"))  return 14;
    if (!strcmp(s, "r15"))  return 15;
    if (!strcmp(s, "cpsr")) return 16;

    return -1;
}

static uint32_t reg_value(int idx) {
    if (idx == 15) return exec_pc();
    if (idx == 16) return arm_registers.cpsr;
    return arm_registers.reg[idx];
}

// "0x" forces hex and "#" forces decimal; otherwise `base` applies, except
// that a token with a-f digits is always hex.
static bool parse_number(const char *s, int base, uint32_t *out) {
    char *end;
    const char *p;
    bool decimal_forced = false;

    if (s[0] == '0' && s[1] == 'x') {
        s += 2;
        base = 16;
    } else if (s[0] == '#') {
        s += 1;
        base = 10;
        decimal_forced = true;
    }

    if (!*s) return false;

    for (p = s; *p; p++) {
        if (!isxdigit((unsigned char)*p)) return false;
        if (!isdigit((unsigned char)*p)) {
            if (decimal_forced) return false;
            base = 16;
        }
    }

    *out = strtoul(s, &end, base);
    return *end == '\0';
}

// value := (register | number) [(+|-) number]
static bool parse_value(const char *s, uint32_t *out) {
    char base[64];
    const char *op = NULL;
    size_t i;

    for (i = 1; s[i]; i++) {
        if (s[i] == '+' || s[i] == '-') op = &s[i];
    }

    size_t len = op ? (size_t)(op - s) : strlen(s);
    if (len >= sizeof(base)) return false;

    memcpy(base, s, len);
    base[len] = '\0';

    uint32_t v;
    int reg = parse_reg(base);

    if (reg >= 0)
        v = reg_value(reg);
    else if (!parse_number(base, 16, &v))
        return false;

    if (op) {
        uint32_t off;
        if (!parse_number(op + 1, 16, &off)) return false;
        v = *op == '+' ? v + off : v - off;
    }

    *out = v;
    return true;
}

// Addresses and values: hex by default, registers allowed.
static bool arg_value(const char *s, uint32_t *out) {
    if (parse_value(s, out)) return true;
    printf("Bad value '%s'\n", s);
    return false;
}

// Counts, lengths, scanlines and channel numbers: decimal by default.
static bool arg_count(const char *s, uint32_t *out) {
    if (parse_number(s, 10, out)) return true;
    printf("Bad number '%s'\n", s);
    return false;
}

//================Commands================

static void cmd_help(void) {
    printf(
        "Execution\n"
        "  c                            continue\n"
        "  s [n]                        step n instructions (into calls)\n"
        "  n                            step over calls, SWIs and interrupts\n"
        "  finish                       run until the current function returns\n"
        "  until <addr>                 run until pc reaches addr\n"
        "Breakpoints and events\n"
        "  b [addr]                     set breakpoint (no addr: list)\n"
        "  d <addr>|all                 delete breakpoint\n"
        "  watch [addr [len] [r|w|rw]]  stop on memory access (default: 4 bytes, writes)\n"
        "  unwatch <addr>|all\n"
        "  catch [event]                irq fiq swi und pabt dabt reset\n"
        "                               vblank hblank line <n> dma [ch] timer [n]\n"
        "  uncatch <event>|all\n"
        "Inspection\n"
        "  r                            registers\n"
        "  x <addr> [n] [b|h|w]         examine memory\n"
        "  dis [addr] [n] [arm|thumb]   disassemble\n"
        "  bt                           call stack\n"
        "  io                           key I/O registers, DMA channels, timers\n"
        "  ppu                          display registers: BGs, affine, mosaic, windows, blend\n"
        "  info                         debugger status\n"
        "Modification\n"
        "  set <reg> <value>            r0-r15, sp, lr, pc, cpsr\n"
        "  poke <addr> <value> [b|h|w]\n"
        "Other\n"
        "  trace [on|off]               print every executed instruction\n"
        "  q                            quit the emulator\n"
        "\n"
        "Addresses/values are hex (8000100, 0x8000100) or #decimal; counts are decimal.\n"
        "Registers work as values, with offsets: x sp+10, b lr-4.\n"
        "An empty line repeats s, n, x and dis.\n");
}

static void cmd_regs(void) {
    int i;

    for (i = 0; i < 16; i++) {
        printf("%4s: %08x%s", reg_names[i], reg_value(i), (i % 4 == 3) ? "\n" : "  ");
    }

    uint32_t cpsr = arm_registers.cpsr;
    uint8_t  mode = cpsr & 0x1f;

    printf("cpsr: %08x  [%c%c%c%c %c%c%c]  mode: %s  state: %s\n",
        cpsr,
        (cpsr & ARM_N) ? 'N' : '-', (cpsr & ARM_Z) ? 'Z' : '-',
        (cpsr & ARM_C) ? 'C' : '-', (cpsr & ARM_V) ? 'V' : '-',
        (cpsr & ARM_I) ? 'I' : '-', (cpsr & ARM_F) ? 'F' : '-',
        (cpsr & ARM_T) ? 'T' : '-',
        mode_name(mode), (cpsr & ARM_T) ? "thumb" : "arm");

    if (mode != ARM_USR && mode != ARM_SYS) {
        uint32_t spsr = 0;
        arm_spsr_get(&spsr);
        printf("spsr: %08x\n", spsr);
    }
}

static void examine(uint32_t addr, uint32_t count, char fmt) {
    uint8_t  size     = fmt == 'b' ? 1 : fmt == 'h' ? 2 : 4;
    uint32_t per_line = 16 / size;
    uint32_t i = 0, j;

    addr &= ~(uint32_t)(size - 1);

    while (i < count) {
        uint32_t row = addr + i * size;
        uint32_t n   = count - i < per_line ? count - i : per_line;
        uint32_t v;

        printf("0x%08x:", row);

        for (j = 0; j < n; j++) {
            if (peek(row + j * size, size, &v))
                printf(" %0*x", size * 2, v);
            else
                printf(" %.*s", size * 2, "????????");
        }

        if (size == 1) {
            printf("%*s  |", (int)((per_line - n) * 3), "");

            for (j = 0; j < n; j++) {
                putchar(peek(row + j, 1, &v) && isprint((int)v) ? (int)v : '.');
            }

            printf("|");
        }

        printf("\n");
        i += n;
    }

    dbg.x_next  = addr + count * size;
    dbg.x_count = count;
    dbg.x_fmt   = fmt;
}

static void cmd_examine(int argc, char **argv) {
    if (argc < 2) {
        printf("Usage: x <addr> [count] [b|h|w]\n");
        return;
    }

    uint32_t addr;
    if (!arg_value(argv[1], &addr)) return;

    char fmt = dbg.x_fmt;
    uint32_t count = 0;
    int i;

    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "b") || !strcmp(argv[i], "h") || !strcmp(argv[i], "w"))
            fmt = argv[i][0];
        else if (!arg_count(argv[i], &count))
            return;
    }

    if (!count) count = fmt == 'b' ? 64 : fmt == 'h' ? 32 : 16;

    examine(addr, count, fmt);
}

static void disassemble(uint32_t addr, uint32_t count, bool thumb) {
    uint32_t i;

    addr &= thumb ? ~1u : ~3u;

    for (i = 0; i < count; i++) {
        addr += print_insn(addr, thumb);
    }

    dbg.dis_next  = addr;
    dbg.dis_count = count;
    dbg.dis_thumb = thumb;
}

static void cmd_dis(int argc, char **argv) {
    uint32_t addr  = dbg.cur_pc;
    uint32_t count = 10;
    bool     thumb = arm_in_thumb();
    int i, positional = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "arm")) {
            thumb = false;
        } else if (!strcmp(argv[i], "thumb")) {
            thumb = true;
        } else if (positional == 0) {
            if (!arg_value(argv[i], &addr)) return;
            if (addr & 1) thumb = true;
            positional++;
        } else {
            if (!arg_count(argv[i], &count)) return;
            positional++;
        }
    }

    disassemble(addr, count, thumb);
}

static void cmd_break(int argc, char **argv) {
    int i;

    if (argc < 2) {
        if (!dbg.bp_count) printf("No breakpoints.\n");

        for (i = 0; i < dbg.bp_count; i++) {
            printf("  %2d  0x%08x  hits: %u\n", i + 1, dbg.bp[i].addr, dbg.bp[i].hits);
        }
        return;
    }

    uint32_t addr;
    if (!arg_value(argv[1], &addr)) return;
    addr &= ~1u;

    if (find_bp(addr) >= 0) {
        printf("Breakpoint already set at 0x%08x\n", addr);
        return;
    }

    if (dbg.bp_count == MAX_BREAKPOINTS) {
        printf("Too many breakpoints (max %d)\n", MAX_BREAKPOINTS);
        return;
    }

    breakpoint_t bp = { addr, 0 };
    dbg.bp[dbg.bp_count++] = bp;

    printf("Breakpoint %d at 0x%08x\n", dbg.bp_count, addr);
}

static void cmd_delete(int argc, char **argv) {
    if (argc < 2) {
        printf("Usage: d <addr>|all\n");
        return;
    }

    if (!strcmp(argv[1], "all")) {
        dbg.bp_count = 0;
        printf("All breakpoints deleted.\n");
        return;
    }

    uint32_t addr;
    if (!arg_value(argv[1], &addr)) return;

    int i = find_bp(addr & ~1u);

    if (i < 0) {
        printf("No breakpoint at 0x%08x\n", addr & ~1u);
        return;
    }

    dbg.bp[i] = dbg.bp[--dbg.bp_count];
    printf("Deleted breakpoint at 0x%08x\n", addr & ~1u);
}

static const char *watch_kind_s(uint8_t kind) {
    return kind == (WATCH_READ | WATCH_WRITE) ? "rw" : kind == WATCH_READ ? "r" : "w";
}

static void cmd_watch(int argc, char **argv) {
    int i;

    if (argc < 2) {
        if (!dbg.wp_count) printf("No watchpoints.\n");

        for (i = 0; i < dbg.wp_count; i++) {
            printf("  %2d  0x%08x-0x%08x  %s\n", i + 1, dbg.wp[i].addr,
                dbg.wp[i].addr + dbg.wp[i].len - 1, watch_kind_s(dbg.wp[i].kind));
        }
        return;
    }

    watchpoint_t w = { 0, 4, WATCH_WRITE };

    if (!arg_value(argv[1], &w.addr)) return;

    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "r"))
            w.kind = WATCH_READ;
        else if (!strcmp(argv[i], "w"))
            w.kind = WATCH_WRITE;
        else if (!strcmp(argv[i], "rw"))
            w.kind = WATCH_READ | WATCH_WRITE;
        else if (!arg_count(argv[i], &w.len))
            return;
    }

    if (!w.len) w.len = 1;

    if (dbg.wp_count == MAX_WATCHPOINTS) {
        printf("Too many watchpoints (max %d)\n", MAX_WATCHPOINTS);
        return;
    }

    dbg.wp[dbg.wp_count++] = w;
    dbg_watch_active = true;

    printf("Watchpoint %d: 0x%08x-0x%08x (%s)\n", dbg.wp_count, w.addr, w.addr + w.len - 1, watch_kind_s(w.kind));
}

static void cmd_unwatch(int argc, char **argv) {
    if (argc < 2) {
        printf("Usage: unwatch <addr>|all\n");
        return;
    }

    if (!strcmp(argv[1], "all")) {
        dbg.wp_count = 0;
        printf("All watchpoints deleted.\n");
    } else {
        uint32_t addr;
        int i, removed = 0;

        if (!arg_value(argv[1], &addr)) return;

        for (i = 0; i < dbg.wp_count; ) {
            if (dbg.wp[i].addr == addr) {
                dbg.wp[i] = dbg.wp[--dbg.wp_count];
                removed++;
            } else {
                i++;
            }
        }

        if (removed)
            printf("Deleted watchpoint at 0x%08x\n", addr);
        else
            printf("No watchpoint at 0x%08x\n", addr);
    }

    dbg_watch_active = dbg.wp_count > 0;
}

static void print_catches(void) {
    bool any = false;
    int i;

    printf("Catching:");

    for (i = 0; i < 8; i++) {
        if (dbg.catch_exc & (1 << i)) { printf(" %s", exc_names[i]); any = true; }
    }

    if (dbg.catch_vblank)     { printf(" vblank"); any = true; }
    if (dbg.catch_hblank)     { printf(" hblank"); any = true; }
    if (dbg.catch_line >= 0)  { printf(" line %d", dbg.catch_line); any = true; }

    for (i = 0; i < 4; i++) {
        if (dbg.catch_dma   & (1 << i)) { printf(" dma%d", i);   any = true; }
        if (dbg.catch_timer & (1 << i)) { printf(" timer%d", i); any = true; }
    }

    printf("%s\n", any ? "" : " nothing");
}

static void cmd_catch(int argc, char **argv, bool on) {
    if (argc < 2) {
        if (on) print_catches();
        else    printf("Usage: uncatch <event>|all\n");
        return;
    }

    const char *ev = argv[1];
    uint32_t n = 0;
    bool has_n = argc > 2;
    int i;

    if (has_n && !arg_count(argv[2], &n)) return;

    for (i = 0; i < 8; i++) {
        if (!strcmp(ev, exc_names[i])) {
            if (on) dbg.catch_exc |=  (1 << i);
            else    dbg.catch_exc &= ~(1 << i);
            print_catches();
            return;
        }
    }

    if (!strcmp(ev, "all") && !on) {
        dbg.catch_exc = dbg.catch_dma = dbg.catch_timer = 0;
        dbg.catch_vblank = dbg.catch_hblank = false;
        dbg.catch_line = -1;
    } else if (!strcmp(ev, "vblank")) {
        dbg.catch_vblank = on;
    } else if (!strcmp(ev, "hblank")) {
        dbg.catch_hblank = on;
    } else if (!strcmp(ev, "line")) {
        if (on && (!has_n || n > 227)) {
            printf("Usage: catch line <0-227>\n");
            return;
        }
        dbg.catch_line = on ? (int32_t)n : -1;
    } else if (!strcmp(ev, "dma") || !strcmp(ev, "timer")) {
        uint8_t *mask = ev[0] == 'd' ? &dbg.catch_dma : &dbg.catch_timer;
        uint8_t bits  = has_n ? (1 << (n & 3)) : 0xf;

        if (has_n && n > 3) {
            printf("Channel must be 0-3\n");
            return;
        }

        if (on) *mask |= bits;
        else    *mask &= ~bits;
    } else {
        printf("Unknown event '%s' (see 'help')\n", ev);
        return;
    }

    print_catches();
}

static void cmd_backtrace(void) {
    int i, n = 1;

    printf("#0  0x%08x\n", dbg.cur_pc);

    for (i = dbg.depth - 1; i >= 0; i--, n++) {
        frame_t *f = &dbg.frames[i];

        if (f->kind == FRAME_CALL)
            printf("#%d  0x%08x  (call at 0x%08x)\n", n, f->ret & ~1u, f->from);
        else
            printf("#%d  0x%08x  (%s taken at 0x%08x)\n", n, f->ret & ~1u, exc_names[(f->vector >> 2) & 7], f->from);
    }
}

static void cmd_set(int argc, char **argv) {
    if (argc < 3) {
        printf("Usage: set <reg> <value>\n");
        return;
    }

    int reg = parse_reg(argv[1]);
    uint32_t v;

    if (reg < 0) {
        printf("Unknown register '%s'\n", argv[1]);
        return;
    }

    if (!arg_value(argv[2], &v)) return;

    if (reg == 15) {
        set_pc(v);
    } else if (reg == 16) {
        uint32_t pc  = exec_pc();
        uint8_t  old = arm_registers.cpsr & 0x1f;

        arm_registers.cpsr = v;

        if ((v & 0x1f) != old) {
            arm_regs_to_bank(old);
            arm_bank_to_regs(v & 0x1f);
        }

        set_pc(pc); // the T bit may have changed the pipeline width
    } else {
        arm_registers.reg[reg] = v;
    }

    cmd_regs();
}

static void cmd_poke(int argc, char **argv) {
    if (argc < 3) {
        printf("Usage: poke <addr> <value> [b|h|w]\n");
        return;
    }

    uint32_t addr, v;
    uint8_t size = 4;

    if (!arg_value(argv[1], &addr) || !arg_value(argv[2], &v)) return;

    if (argc > 3) {
        if      (!strcmp(argv[3], "b")) size = 1;
        else if (!strcmp(argv[3], "h")) size = 2;
        else if (strcmp(argv[3], "w"))  { printf("Size must be b, h or w\n"); return; }
    }

    if (!poke(addr, size, v))
        printf("0x%08x is not writable from the debugger\n", addr);
    else
        examine(addr, 1, size == 1 ? 'b' : size == 2 ? 'h' : 'w');
}

static void cmd_io(void) {
    int i;

    printf("DISPCNT  %04x  DISPSTAT %04x  VCOUNT   %04x\n",
        disp_cnt.w & 0xffff, disp_stat.w & 0xffff, v_count.w & 0xffff);
    printf("IE       %04x  IF       %04x  IME      %04x\n",
        int_enb.w & 0xffff, int_ack.w & 0xffff, int_enb_m.w & 0xffff);
    printf("WAITCNT  %04x  KEYINPUT %04x\n", wait_cnt.w & 0xffff, key_input.w & 0xffff);

    for (i = 0; i < 4; i++) {
        uint16_t ctrl = dma_ch[i].ctrl.w & 0xffff;

        printf("DMA%d  ctrl %04x %-3s  src %08x  dst %08x  count %04x",
            i, ctrl, (ctrl & DMA_ENB) ? "on" : "off",
            dma_ch[i].src.w, dma_ch[i].dst.w, dma_ch[i].count.w & 0xffff);

        if (ctrl & DMA_ENB)
            printf("  | now %08x -> %08x, %u left", dma_src_addr[i], dma_dst_addr[i], dma_count[i]);

        printf("\n");
    }

    for (i = 0; i < 4; i++) {
        printf("TM%d   ctrl %04x %-3s  count %04x  reload %04x\n",
            i, tmr[i].ctrl.w & 0xffff, (tmr[i].ctrl.w & 0x80) ? "on" : "off",
            tmr[i].count.w & 0xffff, tmr[i].reload.w & 0xffff);
    }
}

// Display registers, decoded. Read straight from the latched values, so no
// read side effects (MOSAIC and most of these are write-only on hardware).
static void cmd_ppu(void) {
    uint16_t dispcnt = disp_cnt.w & 0xffff;
    uint8_t  mode    = dispcnt & 7;
    int i;

    printf("DISPCNT  %04x  mode %d  page %d  obj-map %s  forced-blank %s\n",
        dispcnt, mode, (dispcnt >> 4) & 1, (dispcnt & MAP_1D_FLAG) ? "1D" : "2D",
        (dispcnt & 0x80) ? "on" : "off");
    printf("         BG0 %c  BG1 %c  BG2 %c  BG3 %c  OBJ %c  WIN0 %c  WIN1 %c  OBJWIN %c\n",
        (dispcnt & BG0_ENB) ? '+' : '-', (dispcnt & BG1_ENB) ? '+' : '-',
        (dispcnt & BG2_ENB) ? '+' : '-', (dispcnt & BG3_ENB) ? '+' : '-',
        (dispcnt & OBJ_ENB) ? '+' : '-', (dispcnt & 0x2000) ? '+' : '-',
        (dispcnt & 0x4000) ? '+' : '-', (dispcnt & 0x8000) ? '+' : '-');
    printf("VCOUNT   %3d\n", v_count.w & 0xffff);

    for (i = 0; i < 4; i++) {
        uint16_t ctrl = bg[i].ctrl.w & 0xffff;

        printf("BG%dCNT   %04x  prio %d  char %04x  screen %04x  size %d  %s  mosaic %s%s"
               "  hofs %03x  vofs %03x\n",
            i, ctrl, ctrl & 3, ((ctrl >> 2) & 3) << 14, ((ctrl >> 8) & 0x1f) << 11,
            ctrl >> 14, (ctrl & 0x80) ? "256c" : " 16c", (ctrl & 0x40) ? "on " : "off",
            (ctrl & 0x2000) ? "  wrap" : "      ",
            bg[i].hofs.w & 0x1ff, bg[i].vofs.w & 0x1ff);
    }

    for (i = 2; i < 4; i++) {
        printf("BG%d affine  pa %04x pb %04x pc %04x pd %04x  ref %07x,%07x  (current %07x,%07x)\n",
            i, bg_pa[i].w & 0xffff, bg_pb[i].w & 0xffff, bg_pc[i].w & 0xffff, bg_pd[i].w & 0xffff,
            bg_refxe[i].w & 0xfffffff, bg_refye[i].w & 0xfffffff,
            bg_refxi[i].w & 0xfffffff, bg_refyi[i].w & 0xfffffff);
    }

    uint16_t mos = mosaic.w & 0xffff;

    printf("MOSAIC   %04x  bg %dx%d  obj %dx%d\n", mos,
        (mos & 0xf) + 1, ((mos >> 4) & 0xf) + 1, ((mos >> 8) & 0xf) + 1, ((mos >> 12) & 0xf) + 1);

    for (i = 0; i < 2; i++) {
        uint16_t h = win_h[i].w & 0xffff, v = win_v[i].w & 0xffff;

        printf("WIN%d     x %3d-%3d  y %3d-%3d\n", i, h >> 8, h & 0xff, v >> 8, v & 0xff);
    }

    printf("WININ    %04x  WINOUT %04x\n", win_in.w & 0xffff, win_out.w & 0xffff);
    printf("BLDCNT   %04x  BLDALPHA %04x  BLDY %04x\n",
        bld_cnt.w & 0xffff, bld_alpha.w & 0xffff, bld_bright.w & 0xffff);
}

static void cmd_info(void) {
    printf("pc 0x%08x  %s/%s%s\n", dbg.cur_pc, mode_name(arm_registers.cpsr & 0x1f),
        arm_in_thumb() ? "thumb" : "arm", int_halt ? "  [halted, waiting for IRQ]" : "");
    printf("instructions: %llu  frame cycles: %u  call depth: %d\n",
        (unsigned long long)dbg.insn_count, arm_cycles, dbg.depth);
    printf("breakpoints: %d  watchpoints: %d  trace: %s\n",
        dbg.bp_count, dbg.wp_count, dbg.trace ? "on" : "off");
    print_catches();
}

static void show_stop(void) {
    if (dbg.reason[0]) printf("%s\n", dbg.reason);

    if (int_halt)
        printf("   (CPU halted, waiting for an interrupt)\n");
    else
        print_insn(dbg.cur_pc, arm_in_thumb());
}

//================Prompt================

// Arms a resume command. A step started on a Thumb BL prefix treats the pair
// as one instruction.
static void resume(run_mode_e mode) {
    dbg.mode      = mode;
    dbg.skip_addr = NO_ADDR;

    if (arm_in_thumb() && mode != RUN) {
        uint32_t op, next;

        if (peek(dbg.cur_pc, 2, &op) && (op & 0xf800) == 0xf000 &&
            peek(dbg.cur_pc + 2, 2, &next) &&
            ((next & 0xf800) == 0xf800 || (next & 0xf800) == 0xe800))
            dbg.skip_addr = dbg.cur_pc + 2;
    }
}

// Returns true when the command resumes execution.
static bool run_command(int argc, char **argv) {
    const char *cmd = argv[0];

    if (!strcmp(cmd, "c") || !strcmp(cmd, "continue")) {
        resume(RUN);
        return true;
    }

    if (!strcmp(cmd, "s") || !strcmp(cmd, "step")) {
        uint32_t n = 1;
        if (argc > 1 && (!arg_count(argv[1], &n) || !n)) return false;

        dbg.step_left = n;
        resume(STEP_INTO);
        return true;
    }

    if (!strcmp(cmd, "n") || !strcmp(cmd, "next")) {
        dbg.target_depth = dbg.depth;
        resume(STEP_OVER);
        return true;
    }

    if (!strcmp(cmd, "finish")) {
        if (dbg.depth == 0) {
            dbg.run_to = arm_registers.reg[14] & ~1u;
            printf("No call recorded for this frame; running until lr (0x%08x)\n", dbg.run_to);
            resume(RUN_TO);
        } else {
            dbg.target_depth = dbg.depth;
            resume(STEP_OUT);
        }
        return true;
    }

    if (!strcmp(cmd, "until")) {
        if (argc < 2) {
            printf("Usage: until <addr>\n");
            return false;
        }
        if (!arg_value(argv[1], &dbg.run_to)) return false;

        dbg.run_to &= ~1u;
        resume(RUN_TO);
        return true;
    }

    if (!strcmp(cmd, "b") || !strcmp(cmd, "break"))     cmd_break(argc, argv);
    else if (!strcmp(cmd, "d") || !strcmp(cmd, "delete")) cmd_delete(argc, argv);
    else if (!strcmp(cmd, "watch"))                     cmd_watch(argc, argv);
    else if (!strcmp(cmd, "unwatch"))                   cmd_unwatch(argc, argv);
    else if (!strcmp(cmd, "catch"))                     cmd_catch(argc, argv, true);
    else if (!strcmp(cmd, "uncatch"))                   cmd_catch(argc, argv, false);
    else if (!strcmp(cmd, "r") || !strcmp(cmd, "regs")) cmd_regs();
    else if (!strcmp(cmd, "x"))                         cmd_examine(argc, argv);
    else if (!strcmp(cmd, "dis"))                       cmd_dis(argc, argv);
    else if (!strcmp(cmd, "bt"))                        cmd_backtrace();
    else if (!strcmp(cmd, "set"))                       cmd_set(argc, argv);
    else if (!strcmp(cmd, "poke"))                      cmd_poke(argc, argv);
    else if (!strcmp(cmd, "io"))                        cmd_io();
    else if (!strcmp(cmd, "ppu"))                       cmd_ppu();
    else if (!strcmp(cmd, "info"))                      cmd_info();
    else if (!strcmp(cmd, "h") || !strcmp(cmd, "help")) cmd_help();
    else if (!strcmp(cmd, "trace")) {
        dbg.trace = argc > 1 ? strcmp(argv[1], "off") != 0 : !dbg.trace;
        printf("Trace %s\n", dbg.trace ? "on" : "off");
    } else if (!strcmp(cmd, "q") || !strcmp(cmd, "quit")) {
        printf("Exiting.\n");
        exit(0);
    } else {
        printf("Unknown command '%s' (type 'help')\n", cmd);
    }

    return false;
}

static int tokenize(char *line, char **argv) {
    int argc = 0;
    char *p;

    for (p = line; *p; p++) *p = tolower((unsigned char)*p);

    for (p = strtok(line, " \t\r\n"); p && argc < MAX_ARGS; p = strtok(NULL, " \t\r\n")) {
        argv[argc++] = p;
    }

    return argc;
}

static void repl(void) {
    char line[256], work[256];
    char *argv[MAX_ARGS];

    dbg.mode         = RUN;
    dbg.stop_pending = false;
    break_requested  = 0;
    in_prompt        = 1;

    show_stop();

    if (dbg_server_running()) {
        dbg_server_pause();

        dbg.reason[0]   = '\0';
        in_prompt       = 0;
        break_requested = 0;
        return;
    }

    dbg.reason[0] = '\0';

    for (;;) {
        printf("(gba) ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) {
            printf("\nInput closed; debugger detached.\n");
            dbg_enabled = dbg_watch_active = false;
            break;
        }

        int argc;
        strcpy(work, line);

        if ((argc = tokenize(work, argv)) == 0) {
            strcpy(work, dbg.last_line);
            argc = tokenize(work, argv);

            if (argc == 0) continue;

            if (!strcmp(argv[0], "x")) {
                examine(dbg.x_next, dbg.x_count, dbg.x_fmt);
                continue;
            }

            if (!strcmp(argv[0], "dis")) {
                disassemble(dbg.dis_next, dbg.dis_count, dbg.dis_thumb);
                continue;
            }

            if (strcmp(argv[0], "s") && strcmp(argv[0], "step") &&
                strcmp(argv[0], "n") && strcmp(argv[0], "next"))
                continue;
        } else {
            snprintf(dbg.last_line, sizeof(dbg.last_line), "%s", line);
        }

        if (run_command(argc, argv)) break;
    }

    in_prompt       = 0;
    break_requested = 0;
}

//================Hooks================

static void on_sigint(int sig) {
    (void)sig;

    if (in_prompt) return;

    // A second Ctrl+C before the first was serviced means the emulator is not
    // reaching instruction boundaries; let the default handler kill it.
    if (break_requested) {
        signal(SIGINT, SIG_DFL);
        raise(SIGINT);
        return;
    }

    break_requested = 1;
}

void dbg_init(void) {
    memset(&dbg, 0, sizeof(dbg));

    dbg.catch_line = -1;
    dbg.skip_addr  = NO_ADDR;
    dbg.x_fmt      = 'w';

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sa.sa_flags   = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);

    dbg_enabled = true;

    printf("Debugger enabled: Ctrl+C breaks into the prompt, 'help' lists commands.\n");
}

void dbg_request_break(void) {
    break_requested = 1;
}

void dbg_before_instruction(void) {
    bool thumb = arm_in_thumb();
    uint32_t pc = exec_pc();
    bool stop = false;

    dbg.cur_pc = pc;
    dbg.insn_count++;

    pop_frames(pc);

    if (dbg.stop_pending) {
        stop = true;
    } else if (break_requested) {
        set_reason("Paused.");
        stop = true;
    }

    int bp = find_bp(pc);

    if (bp >= 0) {
        dbg.bp[bp].hits++;

        if (!stop) set_reason("Breakpoint %d, 0x%08x", bp + 1, pc);
        stop = true;
    }

    if (!stop && dbg.mode != RUN) {
        if (pc == dbg.skip_addr) {
            dbg.skip_addr = NO_ADDR;
        } else {
            switch (dbg.mode) {
                case STEP_INTO: stop = --dbg.step_left == 0;             break;
                case STEP_OVER: stop = dbg.depth <= dbg.target_depth;   break;
                case STEP_OUT:  stop = dbg.depth <  dbg.target_depth;   break;
                case RUN_TO:    stop = pc == dbg.run_to;                break;
                case RUN:                                               break;
            }

            if (stop) set_reason("%s", dbg.mode == STEP_OUT ? "Returned." : "");
        }
    }

    if (stop)
        repl();
    else if (dbg.trace)
        print_insn(pc, thumb);

    if (!dbg_enabled) return;

    record_call(exec_pc(), arm_in_thumb());
}

void dbg_while_halted(void) {
    if (!dbg.stop_pending && !break_requested) return;

    if (!dbg.stop_pending) set_reason("Paused.");

    dbg.cur_pc = exec_pc();
    repl();
}

void dbg_on_mem_read(uint32_t addr, uint8_t size, uint32_t value) {
    int i;

    for (i = 0; i < dbg.wp_count; i++) {
        watchpoint_t *w = &dbg.wp[i];

        if ((w->kind & WATCH_READ) && addr < w->addr + w->len && w->addr < addr + size) {
            request_stop("Watchpoint %d: read%u  0x%08x -> %0*x  (by 0x%08x)",
                i + 1, (unsigned)size * 8, addr, size * 2, value, dbg.cur_pc);
            return;
        }
    }
}

void dbg_on_mem_write(uint32_t addr, uint8_t size, uint32_t value) {
    int i;

    for (i = 0; i < dbg.wp_count; i++) {
        watchpoint_t *w = &dbg.wp[i];

        if ((w->kind & WATCH_WRITE) && addr < w->addr + w->len && w->addr < addr + size) {
            char was[16] = "??";
            uint32_t old;

            if (peek(addr, size, &old)) snprintf(was, sizeof(was), "%0*x", size * 2, old);

            request_stop("Watchpoint %d: write%u 0x%08x <- %0*x (was %s)  (by 0x%08x)",
                i + 1, (unsigned)size * 8, addr, size * 2, value, was, dbg.cur_pc);
            return;
        }
    }
}

void dbg_on_exception(uint32_t vector) {
    uint32_t lr = arm_registers.reg[14];
    uint32_t idx = (vector >> 2) & 7;
    uint32_t ret;

    switch (vector) {
        case ARM_VEC_RESET:
            dbg.depth = 0;
            ret = NO_ADDR;
            break;

        case ARM_VEC_SVC:
        case ARM_VEC_UND:  ret = lr;     break;
        case ARM_VEC_DABT: ret = lr - 8; break;
        default:           ret = lr - 4; break;
    }

    if (ret != NO_ADDR) push_frame(dbg.cur_pc, ret, FRAME_EXCEPTION, vector);

    if (dbg.catch_exc & (1 << idx))
        request_stop("Exception: %s (vector 0x%02x), from 0x%08x", exc_names[idx], vector, dbg.cur_pc);
}

void dbg_on_dma(uint8_t ch, uint32_t src, uint32_t dst, uint32_t count, bool word) {
    if (dbg.catch_dma & (1 << ch))
        request_stop("DMA%u: 0x%08x -> 0x%08x, %u x %u-bit", ch, src, dst, count, word ? 32 : 16);
}

void dbg_on_scanline(uint16_t line) {
    if (line == 0) dbg.frame_count++;

    if (dbg.catch_line == line) {
        request_stop("Scanline %u", line);
    } else if ((dbg.catch_vblank || dbg.vblank_once) && line == 160) {
        dbg.vblank_once = false;
        request_stop("VBlank (scanline 160)");
    }
}

void dbg_on_hblank(uint16_t line) {
    if (dbg.catch_hblank) request_stop("HBlank, scanline %u", line);
}

void dbg_on_timer_overflow(uint8_t timer) {
    if (dbg.catch_timer & (1 << timer)) request_stop("Timer%u overflow", timer);
}

//================Debug server API================

bool dbg_peek(uint32_t addr, uint8_t size, uint32_t *out) {
    return peek(addr, size, out);
}

bool dbg_poke(uint32_t addr, uint8_t size, uint32_t value) {
    return poke(addr, size, value);
}

bool dbg_exec_command(const char *line) {
    char work[256];
    char *argv[MAX_ARGS];

    snprintf(work, sizeof(work), "%s", line);

    int argc = tokenize(work, argv);

    return argc > 0 && run_command(argc, argv);
}

const char *dbg_stop_reason(void) {
    return dbg.reason;
}

uint32_t dbg_pc(void) {
    return exec_pc();
}

uint64_t dbg_instruction_count(void) {
    return dbg.insn_count;
}

uint64_t dbg_frame_count(void) {
    return dbg.frame_count;
}

void dbg_stop_at_vblank(void) {
    dbg.vblank_once = true;
}

int dbg_list_breakpoints(uint32_t *addr, uint32_t *hits, int max) {
    int i;

    for (i = 0; i < dbg.bp_count && i < max; i++) {
        addr[i] = dbg.bp[i].addr;
        hits[i] = dbg.bp[i].hits;
    }

    return dbg.bp_count;
}

int dbg_list_watchpoints(uint32_t *addr, uint32_t *len, uint8_t *kind, int max) {
    int i;

    for (i = 0; i < dbg.wp_count && i < max; i++) {
        addr[i] = dbg.wp[i].addr;
        len[i]  = dbg.wp[i].len;
        kind[i] = dbg.wp[i].kind;
    }

    return dbg.wp_count;
}
