#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include "dbg_server.h"
#include "debugger.h"
#include "disasm.h"
#include "../core/cpu.h"
#include "../memory/arm_bus.h"
#include "../memory/dma.h"
#include "../io/io_regs.h"
#include "../io/keypad.h"
#include "../io/timer.h"
#include "../platform/video_frontend.h"

// Commands (addresses, lengths and values are hex):
//
//   hello                       {"name", "protocol"}
//   status                      paused?, stop reason and count, pc, frame...
//   regs                        CPU registers, including the banked copies
//   io                          latched I/O registers, write-only ones too
//   read <addr> <len>           raw bytes; I/O reads go through io_read
//   write <addr> <hex bytes>    poke memory ("write 2000000 0a0b")
//   screen                      240x160 framebuffer, 4 bytes per pixel (A R G B)
//   dis <addr> <n> [arm|thumb]  n lines "addr<TAB>raw<TAB>text"; default: CPU state
//   bps                         breakpoints and watchpoints
//   pause                       stop at the next instruction
//   cont | step [n] | next | finish | until <addr>
//   frame                       run until the next VBlank
//   cli <command line>          any prompt command; replies with its output

#define PROTOCOL_VERSION  1
#define LINE_MAX_LEN      4096
#define READ_MAX_LEN      0x2000000 // a whole 32MB ROM
#define MAX_POINTS        64
#define IDLE_MS           16

static int  listen_fd = -1;
static int  client_fd = -1;
static char in_buf[LINE_MAX_LEN];
static size_t in_len;

static dbg_idle_fn idle_fn;
static uint16_t    server_port;

static bool     paused;
static bool     resume_requested;
static uint32_t stop_count;

//================Connection================

static void drop_client(void) {
    if (client_fd < 0) return;

    close(client_fd);
    client_fd = -1;
    in_len    = 0;

    printf("Debug client disconnected.\n");
}

static void accept_client(void) {
    int fd = accept(listen_fd, NULL, NULL);
    if (fd < 0) return;

    // A new client replaces the old one: a restarted GUI shouldn't have to
    // wait for the dead connection to time out.
    drop_client();

    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    client_fd = fd;
    printf("Debug client connected.\n");
}

static void send_all(const void *data, size_t len) {
    const uint8_t *p = data;

    while (len && client_fd >= 0) {
        ssize_t n = send(client_fd, p, len, MSG_NOSIGNAL);

        if (n < 0) {
            if (errno == EINTR) continue;
            drop_client();
            return;
        }

        p   += n;
        len -= n;
    }
}

static void reply_ok(const void *data, size_t len) {
    char header[32];
    int  n = snprintf(header, sizeof(header), "OK %zu\n", len);

    send_all(header, n);
    send_all(data, len);
}

static void reply_err(const char *fmt, ...) {
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char line[300];
    int  n = snprintf(line, sizeof(line), "ERR %s\n", msg);

    send_all(line, n);
}

//================JSON payloads================
// Built with open_memstream, then sent as one reply.

typedef struct {
    FILE  *f;
    char  *buf;
    size_t len;
} json_t;

static bool json_begin(json_t *j) {
    j->buf = NULL;
    j->len = 0;
    j->f   = open_memstream(&j->buf, &j->len);

    if (!j->f) reply_err("out of memory");

    return j->f != NULL;
}

static void json_end(json_t *j) {
    fclose(j->f);
    reply_ok(j->buf, j->len);
    free(j->buf);
}

static void json_string(FILE *f, const char *s) {
    fputc('"', f);

    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            fprintf(f, "\\%c", *s);
        else if ((unsigned char)*s < 0x20)
            fprintf(f, "\\u%04x", *s);
        else
            fputc(*s, f);
    }

    fputc('"', f);
}

static void json_u32_array(FILE *f, const uint32_t *v, int n) {
    int i;

    fputc('[', f);
    for (i = 0; i < n; i++) fprintf(f, "%s%u", i ? "," : "", v[i]);
    fputc(']', f);
}

//================Commands================

static bool parse_hex(const char *s, uint32_t *out) {
    char *end;

    if (!s || !*s) return false;

    errno = 0;
    unsigned long v = strtoul(s, &end, 16);

    if (*end || errno) return false;

    *out = (uint32_t)v;
    return true;
}

static void cmd_status(void) {
    json_t j;
    if (!json_begin(&j)) return;

    fprintf(j.f, "{\"paused\":%s,\"reason\":", paused ? "true" : "false");
    json_string(j.f, dbg_stop_reason());
    fprintf(j.f, ",\"stops\":%u,\"pc\":%u,\"thumb\":%s,\"halted\":%s,"
                 "\"frame\":%llu,\"instructions\":%llu,\"vcount\":%u}",
        stop_count, dbg_pc(), arm_in_thumb() ? "true" : "false", int_halt ? "true" : "false",
        (unsigned long long)dbg_frame_count(), (unsigned long long)dbg_instruction_count(),
        v_count.w & 0xffff);

    json_end(&j);
}

static void cmd_regs(void) {
    const arm_regs_t *r = &arm_registers;
    uint32_t active[16];
    json_t j;

    if (!json_begin(&j)) return;

    memcpy(active, r->reg, sizeof(active));
    active[15] = dbg_pc();

    uint32_t usr[7] = { r->reg8_usr, r->reg9_usr, r->reg10_usr, r->reg11_usr, r->reg12_usr, r->reg13_usr, r->reg14_usr };
    uint32_t fiq[7] = { r->reg8_fiq, r->reg9_fiq, r->reg10_fiq, r->reg11_fiq, r->reg12_fiq, r->reg13_fiq, r->reg14_fiq };

    fprintf(j.f, "{\"r\":");
    json_u32_array(j.f, active, 16);
    fprintf(j.f, ",\"r15_fetch\":%u,\"cpsr\":%u", r->reg[15], r->cpsr);

    // The banked copies are what was saved when the CPU last left each mode;
    // the current mode's live values are in "r".
    fprintf(j.f, ",\"banked\":{\"usr\":");
    json_u32_array(j.f, usr, 7);
    fprintf(j.f, ",\"fiq\":");
    json_u32_array(j.f, fiq, 7);
    fprintf(j.f, ",\"irq\":[%u,%u],\"svc\":[%u,%u],\"abt\":[%u,%u],\"und\":[%u,%u]}",
        r->reg13_irq, r->reg14_irq, r->reg13_svc, r->reg14_svc,
        r->reg13_abt, r->reg14_abt, r->reg13_und, r->reg14_und);
    fprintf(j.f, ",\"spsr\":{\"fiq\":%u,\"irq\":%u,\"svc\":%u,\"abt\":%u,\"und\":%u}",
        r->spsr_fiq, r->spsr_irq, r->spsr_svc, r->spsr_abt, r->spsr_und);
    fprintf(j.f, ",\"pipe\":[%u,%u],\"cycles\":%u}", arm_pipe[0], arm_pipe[1], arm_cycles);

    json_end(&j);
}

#define IO16(name, reg) fprintf(j.f, ",\"" name "\":%u", (reg).w & 0xffff)
#define IO32(name, reg) fprintf(j.f, ",\"" name "\":%u", (reg).w)

// Latched values straight from the register variables: write-only registers
// (scroll, affine, windows, mosaic, blending, DMA) read back as 0 on hardware,
// but here they show what the game last wrote.
static void cmd_io(void) {
    char name[32];
    int i;
    json_t j;

    if (!json_begin(&j)) return;

    fprintf(j.f, "{\"dispcnt\":%u", disp_cnt.w & 0xffff);
    IO16("dispstat", disp_stat);
    IO16("vcount",   v_count);

    for (i = 0; i < 4; i++) {
        snprintf(name, sizeof(name), "bg%d", i);
        fprintf(j.f, ",\"%s\":{\"cnt\":%u,\"hofs\":%u,\"vofs\":%u}", name,
            bg[i].ctrl.w & 0xffff, bg[i].hofs.w & 0x1ff, bg[i].vofs.w & 0x1ff);
    }

    for (i = 2; i < 4; i++) {
        fprintf(j.f, ",\"affine%d\":{\"pa\":%d,\"pb\":%d,\"pc\":%d,\"pd\":%d,"
                     "\"x\":%d,\"y\":%d,\"x_line\":%d,\"y_line\":%d}", i,
            (int16_t)bg_pa[i].w, (int16_t)bg_pb[i].w, (int16_t)bg_pc[i].w, (int16_t)bg_pd[i].w,
            ((int32_t)bg_refxe[i].w << 4) >> 4, ((int32_t)bg_refye[i].w << 4) >> 4,
            ((int32_t)bg_refxi[i].w << 4) >> 4, ((int32_t)bg_refyi[i].w << 4) >> 4);
    }

    IO16("win0h",    win_h[0]);
    IO16("win1h",    win_h[1]);
    IO16("win0v",    win_v[0]);
    IO16("win1v",    win_v[1]);
    IO16("winin",    win_in);
    IO16("winout",   win_out);
    IO16("mosaic",   mosaic);
    IO16("bldcnt",   bld_cnt);
    IO16("bldalpha", bld_alpha);
    IO16("bldy",     bld_bright);

    fprintf(j.f, ",\"dma\":[");
    for (i = 0; i < 4; i++) {
        fprintf(j.f, "%s{\"src\":%u,\"dst\":%u,\"count\":%u,\"cnt\":%u,"
                     "\"cur_src\":%u,\"cur_dst\":%u,\"left\":%u}", i ? "," : "",
            dma_ch[i].src.w, dma_ch[i].dst.w, dma_ch[i].count.w & 0xffff, dma_ch[i].ctrl.w & 0xffff,
            dma_src_addr[i], dma_dst_addr[i], dma_count[i]);
    }

    fprintf(j.f, "],\"timers\":[");
    for (i = 0; i < 4; i++) {
        fprintf(j.f, "%s{\"count\":%u,\"reload\":%u,\"cnt\":%u}", i ? "," : "",
            tmr[i].count.w & 0xffff, tmr[i].reload.w & 0xffff, tmr[i].ctrl.w & 0xffff);
    }
    fprintf(j.f, "]");

    IO16("ie",       int_enb);
    IO16("if",       int_ack);
    IO16("ime",      int_enb_m);
    IO16("waitcnt",  wait_cnt);
    IO16("keyinput", key_input);
    IO16("keycnt",   key_cnt);
    fprintf(j.f, ",\"halted\":%s}", int_halt ? "true" : "false");

    json_end(&j);
}

static uint8_t read_byte(uint32_t addr) {
    uint32_t v;

    if (dbg_peek(addr, 1, &v)) return v;

    if ((addr >> 24) == 0x04 && addr < 0x04000400) {
        // io_read only reports what hardware lets software read; its one side
        // effect is the open bus flag, which is put back.
        bool open_bus = io_open_bus;
        uint8_t b = io_read(addr);

        io_open_bus = open_bus;
        return b;
    }

    return 0;
}

static void cmd_read(int argc, char **argv) {
    uint32_t addr, len, i;

    if (argc < 3 || !parse_hex(argv[1], &addr) || !parse_hex(argv[2], &len)) {
        reply_err("usage: read <addr> <len>");
        return;
    }

    if (len > READ_MAX_LEN) {
        reply_err("len is larger than %x", READ_MAX_LEN);
        return;
    }

    uint8_t *buf = malloc(len ? len : 1);

    if (!buf) {
        reply_err("out of memory");
        return;
    }

    for (i = 0; i < len; i++) buf[i] = read_byte(addr + i);

    reply_ok(buf, len);
    free(buf);
}

static void cmd_write(int argc, char **argv) {
    uint32_t addr, i;

    if (argc < 3 || !parse_hex(argv[1], &addr) || strlen(argv[2]) % 2) {
        reply_err("usage: write <addr> <hex bytes>");
        return;
    }

    size_t n = strlen(argv[2]) / 2;

    for (i = 0; i < n; i++) {
        char pair[3] = { argv[2][i * 2], argv[2][i * 2 + 1], 0 };
        uint32_t b;

        if (!parse_hex(pair, &b)) {
            reply_err("bad hex byte '%s'", pair);
            return;
        }

        if (!dbg_poke(addr + i, 1, b)) {
            reply_err("0x%08x is not writable from the debugger", addr + i);
            return;
        }
    }

    reply_ok(NULL, 0);
}

static void cmd_screen(void) {
    reply_ok(video_frontend_lock_framebuffer(), SCREEN_PITCH * SCREEN_HEIGHT);
}

static void cmd_dis(int argc, char **argv) {
    uint32_t addr, count, i;
    bool thumb = arm_in_thumb();
    json_t j;

    if (argc < 3 || !parse_hex(argv[1], &addr) || !parse_hex(argv[2], &count) || count > 0x1000) {
        reply_err("usage: dis <addr> <count> [arm|thumb]");
        return;
    }

    if (argc > 3) thumb = !strcmp(argv[3], "thumb");

    if (!json_begin(&j)) return;

    addr &= thumb ? ~1u : ~3u;

    for (i = 0; i < count; i++) {
        char text[96];
        uint32_t op, next = 0;
        int size;

        if (thumb) {
            if (!dbg_peek(addr, 2, &op)) {
                fprintf(j.f, "%08x\t????\t<unreadable>\n", addr);
                addr += 2;
                continue;
            }

            dbg_peek(addr + 2, 2, &next);
            size = disasm_thumb(addr, op, next, text, sizeof(text));

            if (size == 4)
                fprintf(j.f, "%08x\t%04x %04x\t%s\n", addr, op, next, text);
            else
                fprintf(j.f, "%08x\t%04x\t%s\n", addr, op, text);
        } else {
            size = 4;

            if (!dbg_peek(addr, 4, &op)) {
                fprintf(j.f, "%08x\t????????\t<unreadable>\n", addr);
            } else {
                disasm_arm(addr, op, text, sizeof(text));
                fprintf(j.f, "%08x\t%08x\t%s\n", addr, op, text);
            }
        }

        addr += size;
    }

    json_end(&j);
}

static void cmd_bps(void) {
    uint32_t addr[MAX_POINTS], hits[MAX_POINTS], len[MAX_POINTS];
    uint8_t  kind[MAX_POINTS];
    int i, n;
    json_t j;

    if (!json_begin(&j)) return;

    n = dbg_list_breakpoints(addr, hits, MAX_POINTS);
    fprintf(j.f, "{\"breakpoints\":[");
    for (i = 0; i < n && i < MAX_POINTS; i++)
        fprintf(j.f, "%s{\"addr\":%u,\"hits\":%u}", i ? "," : "", addr[i], hits[i]);

    n = dbg_list_watchpoints(addr, len, kind, MAX_POINTS);
    fprintf(j.f, "],\"watchpoints\":[");
    for (i = 0; i < n && i < MAX_POINTS; i++)
        fprintf(j.f, "%s{\"addr\":%u,\"len\":%u,\"read\":%s,\"write\":%s}", i ? "," : "",
            addr[i], len[i], (kind[i] & 1) ? "true" : "false", (kind[i] & 2) ? "true" : "false");
    fprintf(j.f, "]}");

    json_end(&j);
}

// Run a prompt command with stdout redirected into a temp file, and reply
// with what it printed.
static void cmd_cli(const char *line) {
    FILE *tmp = tmpfile();

    if (!tmp) {
        reply_err("could not create a temp file");
        return;
    }

    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    dup2(fileno(tmp), STDOUT_FILENO);

    bool resumes = dbg_exec_command(line);

    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);

    long len = lseek(fileno(tmp), 0, SEEK_END);
    char *buf = malloc(len > 0 ? len : 1);

    if (len > 0 && buf) {
        lseek(fileno(tmp), 0, SEEK_SET);
        len = read(fileno(tmp), buf, len);
    }

    reply_ok(buf, len > 0 && buf ? len : 0);

    free(buf);
    fclose(tmp);

    if (resumes && paused) resume_requested = true;
}

// cont/step/next/finish/until: forwarded to the prompt's own commands.
static void cmd_resume(const char *line) {
    if (!paused) {
        reply_err("not paused");
        return;
    }

    if (dbg_exec_command(line)) {
        resume_requested = true;
        reply_ok(NULL, 0);
    } else {
        reply_err("bad arguments: %s", line);
    }
}

static void handle_line(char *line) {
    char  copy[LINE_MAX_LEN];
    char *argv[8];
    int   argc = 0;

    snprintf(copy, sizeof(copy), "%s", line);

    for (char *p = strtok(copy, " \t"); p && argc < 8; p = strtok(NULL, " \t"))
        argv[argc++] = p;

    if (argc == 0) return;

    const char *cmd = argv[0];

    if      (!strcmp(cmd, "hello"))  {
        char msg[64];
        int  n = snprintf(msg, sizeof(msg), "{\"name\":\"GameBoyAdvance\",\"protocol\":%d}", PROTOCOL_VERSION);
        reply_ok(msg, n);
    }
    else if (!strcmp(cmd, "status")) cmd_status();
    else if (!strcmp(cmd, "regs"))   cmd_regs();
    else if (!strcmp(cmd, "io"))     cmd_io();
    else if (!strcmp(cmd, "read"))   cmd_read(argc, argv);
    else if (!strcmp(cmd, "write"))  cmd_write(argc, argv);
    else if (!strcmp(cmd, "screen")) cmd_screen();
    else if (!strcmp(cmd, "dis"))    cmd_dis(argc, argv);
    else if (!strcmp(cmd, "bps"))    cmd_bps();
    else if (!strcmp(cmd, "cli"))    cmd_cli(line + 3 + strspn(line + 3, " \t"));
    else if (!strcmp(cmd, "pause")) {
        dbg_request_break();
        reply_ok(NULL, 0);
    }
    else if (!strcmp(cmd, "frame")) {
        dbg_stop_at_vblank();
        if (paused) resume_requested = dbg_exec_command("c");
        reply_ok(NULL, 0);
    }
    else if (!strcmp(cmd, "cont"))   cmd_resume("c");
    else if (!strcmp(cmd, "step") || !strcmp(cmd, "next") ||
             !strcmp(cmd, "finish") || !strcmp(cmd, "until")) {
        char resume_line[128];

        // The prompt reads hex addresses with or without 0x, and step's count
        // is decimal there, so convert it.
        if (!strcmp(cmd, "step") && argc > 1) {
            uint32_t n;
            if (!parse_hex(argv[1], &n) || !n) {
                reply_err("usage: step [count]");
                return;
            }
            snprintf(resume_line, sizeof(resume_line), "s %u", n);
        } else {
            snprintf(resume_line, sizeof(resume_line), "%s %s", cmd, argc > 1 ? argv[1] : "");
        }

        cmd_resume(resume_line);
    }
    else reply_err("unknown command '%s'", cmd);
}

// Handle complete lines in the input buffer. Stops after a command that
// resumes execution: later pipelined requests must see the state after it.
static void process_lines(void) {
    while (client_fd >= 0 && !resume_requested) {
        char *nl = memchr(in_buf, '\n', in_len);
        if (!nl) break;

        *nl = '\0';
        if (nl > in_buf && nl[-1] == '\r') nl[-1] = '\0';

        size_t used = nl + 1 - in_buf;

        handle_line(in_buf);

        if (client_fd < 0) return; // dropped while replying

        memmove(in_buf, in_buf + used, in_len - used);
        in_len -= used;
    }
}

// Wait up to timeout_ms for activity; returns true if a request arrived.
static bool service(int timeout_ms) {
    struct pollfd fds[2];
    int n = 0;

    fds[n++] = (struct pollfd){ .fd = listen_fd, .events = POLLIN };
    if (client_fd >= 0) fds[n++] = (struct pollfd){ .fd = client_fd, .events = POLLIN };

    if (poll(fds, n, timeout_ms) <= 0) return false;

    if (fds[0].revents & POLLIN) accept_client();

    if (n < 2 || client_fd != fds[1].fd || !(fds[1].revents & (POLLIN | POLLHUP | POLLERR)))
        return false;

    ssize_t got = recv(client_fd, in_buf + in_len, sizeof(in_buf) - in_len, 0);

    if (got <= 0) {
        if (got < 0 && errno == EINTR) return false;
        drop_client();
        return false;
    }

    in_len += got;
    process_lines();

    if (in_len == sizeof(in_buf)) {
        printf("Debug client sent a line longer than %d bytes; dropping it.\n", LINE_MAX_LEN);
        drop_client();
    }

    return true;
}

//================Public================

bool dbg_server_init(uint16_t port, dbg_idle_fn idle) {
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (listen_fd < 0) {
        perror("Debug server: socket");
        return false;
    }

    int one = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family      = AF_INET;
    sa.sin_port        = htons(port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // never reachable from other machines

    if (bind(listen_fd, (struct sockaddr *)&sa, sizeof(sa)) < 0 || listen(listen_fd, 1) < 0) {
        printf("Debug server: could not listen on 127.0.0.1:%u: %s\n", port, strerror(errno));
        close(listen_fd);
        listen_fd = -1;
        return false;
    }

    idle_fn     = idle;
    server_port = port;

    printf("Debug server listening on 127.0.0.1:%u\n", port);

    return true;
}

void dbg_server_uninit(void) {
    drop_client();

    if (listen_fd >= 0) close(listen_fd);
    listen_fd = -1;
}

bool dbg_server_running(void) {
    return listen_fd >= 0;
}

void dbg_server_poll(void) {
    if (listen_fd < 0) return;

    // Drain everything that is already here; bounded so a chatty client can't
    // stall emulation.
    int i;
    for (i = 0; i < 64 && service(0); i++);
}

void dbg_server_pause(void) {
    paused           = true;
    resume_requested = false;
    stop_count++;

    if (client_fd < 0)
        printf("Stopped; waiting for a debug client on 127.0.0.1:%u\n", server_port);

    // Requests pipelined behind the one that resumed us last time.
    process_lines();

    while (!resume_requested && listen_fd >= 0) {
        service(IDLE_MS);

        if (idle_fn) idle_fn();
    }

    paused           = false;
    resume_requested = false;
}
