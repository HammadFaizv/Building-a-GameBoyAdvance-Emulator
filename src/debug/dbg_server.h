#ifndef GBA_DEBUG_DBG_SERVER_H
#define GBA_DEBUG_DBG_SERVER_H

/*
 * TCP debug server for external inspectors (tools/xray, a Python GUI).
 *
 * Single-threaded: the emulator services the socket itself, between frames
 * while running (dbg_server_poll) and continuously while stopped
 * (dbg_server_pause, entered from the debugger in place of the stdin prompt).
 * So every request sees a consistent machine state and nothing is locked.
 *
 * Protocol, one client at a time, localhost only:
 *   request   one text line: "<command> [args...]\n" (numbers in hex)
 *   reply     "OK <n>\n" then n bytes of payload (JSON, text or binary),
 *             or "ERR <message>\n"
 * Requests may be pipelined; replies come back in order. See dbg_server.c for
 * the command list.
 */

#include <stdbool.h>
#include <stdint.h>

#define DBG_SERVER_DEFAULT_PORT  7070

// Called about every 16ms while stopped, so the frontend keeps its window
// alive (event pumping, redraw). Owned by main.c.
typedef void (*dbg_idle_fn)(void);

// Listen on 127.0.0.1:port. Requires dbg_init() (the server reuses its hooks).
bool dbg_server_init(uint16_t port, dbg_idle_fn idle);

void dbg_server_uninit(void);

bool dbg_server_running(void);

// Answer whatever requests have arrived, without blocking. Call once per frame.
void dbg_server_poll(void);

// Stay stopped, serving requests, until the client resumes execution.
void dbg_server_pause(void);

#endif
