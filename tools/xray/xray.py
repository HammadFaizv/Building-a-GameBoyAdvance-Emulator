"""GBA X-ray: a live inspector GUI for the emulator's debug server.

    bin/GameBoyAdvance -s roms/game.gba                 # emulator, server on :7070
    tools/xray/.venv/bin/python tools/xray/xray.py      # this window

Screen with sprite/window/scanline overlays, CPU registers, disassembly with
breakpoints, memory, decoded I/O, tiles, palettes, full background maps with
the visible viewport, OAM, breakpoints/watchpoints/catches and a console that
takes any command of the terminal debugger.

Keys: F5 pause/continue, F10 step over, F11 step into, Shift+F11 step out,
F6 run one frame.
"""

import argparse
import json
import queue
import threading
import time

import numpy as np
import dearpygui.dearpygui as dpg

import gba_decode as dec
from client import DEFAULT_PORT, GBAClient, GBAError

SCALE = 2                    # screen zoom
DIS_ROWS = 40                # disassembly lines
DIS_BEFORE = 12              # lines shown above the PC
MEM_ROWS = 32                # hex dump rows of 16 bytes
BG_TEX = 1024                # largest map (affine 128x128 tiles)
TILE_TEX_W, TILE_TEX_H = 512, 1024
PAL_CELL = 14
SPRITE_ZOOM = 4

REGIONS = {
    "BIOS  00000000": 0x00000000,
    "EWRAM 02000000": 0x02000000,
    "IWRAM 03000000": 0x03000000,
    "I/O   04000000": 0x04000000,
    "PRAM  05000000": 0x05000000,
    "VRAM  06000000": 0x06000000,
    "OAM   07000000": 0x07000000,
    "ROM   08000000": 0x08000000,
    "SRAM  0e000000": 0x0e000000,
}

REG_NAMES = [f"r{i}" for i in range(13)] + ["sp", "lr", "pc"]

CATCHES = ["irq", "swi", "und", "pabt", "dabt", "vblank", "hblank", "dma", "timer"]

RED = (255, 95, 95)
YELLOW = (255, 220, 90)
GREEN = (110, 230, 120)
CYAN = (90, 210, 255)
GREY = (150, 150, 150)
WHITE = (230, 230, 230)
MAGENTA = (255, 90, 255)


def upscale(img, k):
    return np.repeat(np.repeat(img, k, axis=0), k, axis=1)


def parse_addr(text, default=None):
    try:
        return int(text.strip().lower().removeprefix("0x"), 16)
    except ValueError:
        return default


# ====================================================================== link

class Link(threading.Thread):
    """Owns the socket. Runs queued commands, then fetches a snapshot of
    whatever the GUI is showing, and posts results to `events`."""

    def __init__(self, host, port):
        super().__init__(daemon=True)
        self.host, self.port = host, port
        self.commands = queue.Queue()
        self.events = queue.Queue()
        self.view = {"tab": "I/O", "mem_addr": 0x02000000, "follow": True,
                     "dis_addr": 0, "dis_mode": "auto"}
        self.rate = 20
        self.dirty = True

    def command(self, method, *args, tag=None):
        self.commands.put((method, args, tag))

    def run(self):
        while True:
            try:
                gba = GBAClient(self.host, self.port, timeout=10)
            except OSError:
                self.events.put(("disconnected", None))
                time.sleep(1)
                continue

            self.events.put(("connected", gba.info))
            self.dirty = True

            try:
                self.serve(gba)
            except (OSError, ConnectionError, ValueError) as e:
                self.events.put(("disconnected", str(e)))
            finally:
                try:
                    gba.close()
                except OSError:
                    pass

    def serve(self, gba):
        last_refresh = 0.0
        last_stops = None
        paused = False

        while True:
            while True:
                try:
                    method, args, tag = self.commands.get_nowait()
                except queue.Empty:
                    break
                try:
                    result = getattr(gba, method)(*args)
                except GBAError as e:
                    result = e
                self.events.put(("reply", tag, result))
                self.dirty = True

            now = time.monotonic()

            if self.dirty or now - last_refresh >= 1.0 / self.rate:
                # Stopped and nothing asked for: the state can't have changed.
                if paused and not self.dirty:
                    st = gba.status()
                    if st["paused"] and st["stops"] == last_stops:
                        self.events.put(("status", st))
                        last_refresh = now
                        time.sleep(0.01)
                        continue

                self.dirty = False
                snap = self.fetch(gba)
                paused = snap["status"]["paused"]
                last_stops = snap["status"]["stops"]
                last_refresh = now
                self.events.put(("snapshot", snap))

            time.sleep(0.004)

    def fetch(self, gba):
        v = dict(self.view)
        names = ["status", "regs", "io", "screen", "pram", "oam", "bps"]
        lines = ["status", "regs", "io", "screen", "read 5000000 400", "read 7000000 400", "bps"]

        if v["tab"] in ("Tiles", "Backgrounds", "Sprites"):
            names.append("vram")
            lines.append("read 6000000 18000")
        if v["tab"] == "Memory":
            names.append("mem")
            lines.append(f"read {v['mem_addr']:x} {MEM_ROWS * 16:x}")

        replies = gba.batch(lines)
        snap = {"view": v}

        for name, data in zip(names, replies):
            if isinstance(data, GBAError):
                snap[name] = None
            elif name in ("status", "regs", "io", "bps"):
                snap[name] = json.loads(data)
            else:
                snap[name] = data

        st = snap["status"]
        mode = v["dis_mode"]
        thumb = st["thumb"] if mode == "auto" else mode == "thumb"
        size = 2 if thumb else 4
        center = st["pc"] if v["follow"] else v["dis_addr"]
        start = max(0, center - DIS_BEFORE * size)

        snap["dis"] = gba.dis(start, DIS_ROWS, "thumb" if thumb else "arm")
        snap["dis_thumb"] = thumb
        return snap


# ====================================================================== app

class XRay:
    def __init__(self, host, port):
        self.link = Link(host, port)
        self.address = f"{host}:{port}"
        self.snap = None
        self.status = None
        self.connected = False
        self.regs_at_stop = None   # registers at the previous stop: changes since then are red
        self.paused_regs = None
        self.last_stops = None
        self.selected_sprite = None
        self.sprites = []
        self.sprite_rows = {}
        self.catches = {c: False for c in CATCHES}
        self.bp_addrs = set()

        self.tex = {}
        self.palette = np.zeros((512, 4), np.float32)

    # ------------------------------------------------------------ helpers

    def set_view(self, **kw):
        view = dict(self.link.view)
        view.update(kw)
        self.link.view = view
        self.link.dirty = True

    def cmd(self, method, *args, tag=None):
        if self.connected:
            self.link.command(method, *args, tag=tag)

    def log(self, text, color=WHITE):
        for line in text.rstrip("\n").split("\n"):
            dpg.add_text(line, parent="console_log", color=color)
        # Keep the log bounded
        children = dpg.get_item_children("console_log", 1)
        for item in children[:-800]:
            dpg.delete_item(item)
        dpg.set_y_scroll("console_log", -1.0)

    def texture(self, tag, w, h):
        buf = np.zeros((h, w, 4), np.float32)
        self.tex[tag] = buf
        dpg.add_raw_texture(w, h, buf.ravel(), format=dpg.mvFormat_Float_rgba, tag=tag)

    def upload(self, tag, img):
        """Copy an RGBA image into the top-left of a texture."""
        buf = self.tex[tag]
        h, w = img.shape[:2]
        buf[:] = 0
        buf[:h, :w] = img
        dpg.set_value(tag, buf.ravel())

    @staticmethod
    def text_theme(color):
        with dpg.theme() as t:
            with dpg.theme_component(dpg.mvAll):
                dpg.add_theme_color(dpg.mvThemeCol_Text, color)
        return t

    # ------------------------------------------------------------ layout

    def build(self):
        with dpg.texture_registry():
            self.texture("tex_screen", 240 * SCALE, 160 * SCALE)
            self.texture("tex_tiles", TILE_TEX_W, TILE_TEX_H)
            self.texture("tex_pal", 16 * PAL_CELL, 32 * PAL_CELL)
            self.texture("tex_bg", BG_TEX, BG_TEX)
            self.texture("tex_sprite", 64 * SPRITE_ZOOM, 64 * SPRITE_ZOOM)

        self.theme_bp = self.text_theme(RED)
        self.theme_pc = self.text_theme(YELLOW)
        self.theme_bp_pc = self.text_theme(MAGENTA)

        with dpg.window(tag="main"):
            with dpg.group(horizontal=True):
                with dpg.child_window(width=500, border=False):
                    self.build_controls()
                    self.build_screen()
                    self.build_registers()
                with dpg.child_window(width=440):
                    self.build_disassembly()
                with dpg.child_window(border=False):
                    with dpg.tab_bar(tag="tabs", callback=self.on_tab):
                        self.build_io_tab()
                        self.build_memory_tab()
                        self.build_tiles_tab()
                        self.build_palette_tab()
                        self.build_bg_tab()
                        self.build_sprites_tab()
                        self.build_breakpoints_tab()
                        self.build_console_tab()

        with dpg.handler_registry():
            dpg.add_key_press_handler(dpg.mvKey_F5, callback=lambda: self.toggle_run())
            dpg.add_key_press_handler(dpg.mvKey_F6, callback=lambda: self.cmd("frame"))
            dpg.add_key_press_handler(dpg.mvKey_F10, callback=lambda: self.cmd("next"))
            dpg.add_key_press_handler(dpg.mvKey_F11, callback=self.on_f11)

    def build_controls(self):
        with dpg.group(horizontal=True):
            dpg.add_button(label="Pause", tag="btn_run", width=70, callback=lambda: self.toggle_run())
            dpg.add_button(label="Step", callback=lambda: self.cmd("step", 1))
            dpg.add_button(label="Over", callback=lambda: self.cmd("next"))
            dpg.add_button(label="Out", callback=lambda: self.cmd("finish"))
            dpg.add_button(label="Frame", callback=lambda: self.cmd("frame"))
            dpg.add_text("refresh")
            dpg.add_combo(["5", "10", "20", "30", "60"], default_value="20", width=45,
                          callback=lambda s, a: setattr(self.link, "rate", int(a)))
        dpg.add_text("", tag="status_line", color=GREY)
        dpg.add_text("", tag="reason_line", color=YELLOW)

    def build_screen(self):
        with dpg.drawlist(width=240 * SCALE, height=160 * SCALE, tag="screen"):
            dpg.draw_image("tex_screen", (0, 0), (240 * SCALE, 160 * SCALE))
            dpg.add_draw_layer(tag="screen_overlay")
        with dpg.group(horizontal=True):
            dpg.add_checkbox(label="OBJ boxes", tag="ov_obj", callback=self.redraw_overlay)
            dpg.add_checkbox(label="Windows", tag="ov_win", callback=self.redraw_overlay)
            dpg.add_checkbox(label="Beam", tag="ov_beam", default_value=True, callback=self.redraw_overlay)
        dpg.add_text("", tag="screen_hover", color=GREY)

    def build_registers(self):
        dpg.add_separator()
        with dpg.table(header_row=False, policy=dpg.mvTable_SizingFixedFit):
            for _ in range(4):
                dpg.add_table_column()
            for row in range(4):
                with dpg.table_row():
                    for col in range(4):
                        i = row + col * 4
                        dpg.add_text(f"{REG_NAMES[i]:>3}: --------", tag=f"reg{i}")
        dpg.add_text("cpsr: --------", tag="reg_cpsr")
        dpg.add_text("", tag="reg_spsr", color=GREY)
        dpg.add_text("", tag="reg_banked", color=GREY)

    def build_disassembly(self):
        with dpg.group(horizontal=True):
            dpg.add_checkbox(label="Follow PC", tag="dis_follow", default_value=True,
                             callback=lambda s, a: self.set_view(follow=a))
            dpg.add_combo(["auto", "arm", "thumb"], default_value="auto", width=60,
                          callback=lambda s, a: self.set_view(dis_mode=a))
            dpg.add_input_text(tag="dis_goto", hint="go to addr", width=90, on_enter=True,
                               callback=self.on_dis_goto)
            dpg.add_button(label="Run to", callback=self.on_run_to)
        dpg.add_text("click a line: toggle breakpoint", color=GREY)
        for i in range(DIS_ROWS):
            dpg.add_selectable(label="", tag=f"dis{i}", callback=self.on_dis_click, user_data=None)

    def build_io_tab(self):
        with dpg.tab(label="I/O", tag="tab_I/O"):
            with dpg.child_window(border=False):
                dpg.add_text("", tag="io_text")

    def build_memory_tab(self):
        with dpg.tab(label="Memory", tag="tab_Memory"):
            with dpg.group(horizontal=True):
                dpg.add_combo(list(REGIONS), default_value="EWRAM 02000000", width=140,
                              callback=lambda s, a: self.goto_mem(REGIONS[a]))
                dpg.add_input_text(tag="mem_addr", hint="address", width=90, on_enter=True,
                                   callback=lambda s, a: self.goto_mem(parse_addr(a)))
                dpg.add_button(label="<", callback=lambda: self.goto_mem(self.link.view["mem_addr"] - MEM_ROWS * 16))
                dpg.add_button(label=">", callback=lambda: self.goto_mem(self.link.view["mem_addr"] + MEM_ROWS * 16))
            with dpg.group(horizontal=True):
                dpg.add_input_text(tag="poke_addr", hint="addr", width=90)
                dpg.add_input_text(tag="poke_data", hint="hex bytes, e.g. 0a0b0c", width=160)
                dpg.add_button(label="Write", callback=self.on_poke)
                dpg.add_button(label="Watch writes", callback=lambda: self.on_watch_from_mem("w"))
                dpg.add_button(label="Watch reads", callback=lambda: self.on_watch_from_mem("r"))
            dpg.add_text("I/O here is what software can read back; the I/O tab has the latched values.",
                         color=GREY)
            dpg.add_text("", tag="mem_text")

    def build_tiles_tab(self):
        with dpg.tab(label="Tiles", tag="tab_Tiles"):
            with dpg.group(horizontal=True):
                dpg.add_combo(["BG  06000000", "OBJ 06010000"], default_value="BG  06000000", tag="tiles_src",
                              width=120, callback=lambda: self.redraw_tab())
                dpg.add_combo(["4bpp", "8bpp"], default_value="4bpp", tag="tiles_bpp", width=60,
                              callback=lambda: self.redraw_tab())
                dpg.add_slider_int(label="palette", tag="tiles_pal", min_value=0, max_value=15,
                                   width=120, callback=lambda: self.redraw_tab())
            dpg.add_text("", tag="tiles_hover", color=GREY)
            with dpg.child_window(border=False):
                with dpg.drawlist(width=TILE_TEX_W, height=TILE_TEX_H, tag="tiles_draw"):
                    dpg.draw_image("tex_tiles", (0, 0), (TILE_TEX_W, TILE_TEX_H), tag="tiles_img")

    def build_palette_tab(self):
        with dpg.tab(label="Palettes", tag="tab_Palettes"):
            dpg.add_text("BG (0-255)                          OBJ (256-511)", color=GREY)
            w, h = 16 * PAL_CELL, 16 * PAL_CELL
            with dpg.drawlist(width=w * 2 + 24, height=h, tag="pal_draw"):
                dpg.draw_image("tex_pal", (0, 0), (w, h), uv_min=(0, 0), uv_max=(1, 0.5))
                dpg.draw_image("tex_pal", (w + 24, 0), (2 * w + 24, h), uv_min=(0, 0.5), uv_max=(1, 1))
            dpg.add_text("", tag="pal_hover")

    def build_bg_tab(self):
        with dpg.tab(label="Backgrounds", tag="tab_Backgrounds"):
            with dpg.group(horizontal=True):
                dpg.add_radio_button(["BG0", "BG1", "BG2", "BG3"], tag="bg_sel", default_value="BG0",
                                     horizontal=True, callback=lambda: self.redraw_tab())
                dpg.add_checkbox(label="viewport", tag="bg_viewport", default_value=True,
                                 callback=lambda: self.redraw_tab())
                dpg.add_combo(["page 0", "page 1"], default_value="page 0", tag="bg_page", width=70,
                              callback=lambda: self.redraw_tab())
            dpg.add_text("", tag="bg_info", color=GREY)
            with dpg.child_window(border=False, horizontal_scrollbar=True):
                with dpg.drawlist(width=BG_TEX, height=BG_TEX, tag="bg_draw"):
                    dpg.draw_image("tex_bg", (0, 0), (BG_TEX, BG_TEX), tag="bg_img")
                    dpg.add_draw_layer(tag="bg_overlay")

    def build_sprites_tab(self):
        with dpg.tab(label="Sprites", tag="tab_Sprites"):
            with dpg.group(horizontal=True):
                with dpg.child_window(width=430, border=False):
                    with dpg.table(tag="oam_table", header_row=True, scrollY=True, height=-1,
                                   policy=dpg.mvTable_SizingFixedFit, row_background=True):
                        for col in ["#", "x", "y", "size", "tile", "pal", "prio", "mode", "flags"]:
                            dpg.add_table_column(label=col)
                        for i in range(128):
                            with dpg.table_row():
                                dpg.add_selectable(label=f"{i:3d}", tag=f"oam{i}_sel", span_columns=True,
                                                   callback=self.on_sprite_click, user_data=i)
                                for col in ["x", "y", "size", "tile", "pal", "prio", "mode", "flags"]:
                                    dpg.add_text("", tag=f"oam{i}_{col}")
                with dpg.group():
                    with dpg.drawlist(width=64 * SPRITE_ZOOM, height=64 * SPRITE_ZOOM, tag="sprite_draw"):
                        dpg.draw_image("tex_sprite", (0, 0), (64 * SPRITE_ZOOM, 64 * SPRITE_ZOOM), tag="sprite_img")
                    dpg.add_text("select a sprite", tag="sprite_info")

    def build_breakpoints_tab(self):
        with dpg.tab(label="Breakpoints", tag="tab_Breakpoints"):
            with dpg.group(horizontal=True):
                dpg.add_input_text(tag="bp_addr", hint="address", width=90, on_enter=True,
                                   callback=self.on_add_bp)
                dpg.add_button(label="Add breakpoint", callback=self.on_add_bp)
            dpg.add_group(tag="bp_list")
            dpg.add_separator()
            with dpg.group(horizontal=True):
                dpg.add_input_text(tag="wp_addr", hint="address", width=90)
                dpg.add_input_int(tag="wp_len", default_value=4, width=80, min_value=1, min_clamped=True)
                dpg.add_combo(["w", "r", "rw"], default_value="w", tag="wp_kind", width=45)
                dpg.add_button(label="Add watchpoint", callback=self.on_add_wp)
            dpg.add_group(tag="wp_list")
            dpg.add_separator()
            dpg.add_text("Stop on event:")
            with dpg.group(horizontal=True):
                for c in CATCHES:
                    dpg.add_checkbox(label=c, tag=f"catch_{c}", callback=self.on_catch, user_data=c)

    def build_console_tab(self):
        with dpg.tab(label="Console", tag="tab_Console"):
            dpg.add_input_text(tag="console_in", hint="debugger command (help, bt, x sp 16, ppu, set r0 5...)",
                               width=-1, on_enter=True, callback=self.on_console)
            with dpg.child_window(tag="console_log", border=True):
                pass

    # callbacks

    def toggle_run(self):
        if self.status and self.status["paused"]:
            self.cmd("cont")
        else:
            self.cmd("pause")

    def on_f11(self):
        shift_keys = [getattr(dpg, n) for n in ("mvKey_LShift", "mvKey_RShift") if hasattr(dpg, n)]

        if any(dpg.is_key_down(k) for k in shift_keys):
            self.cmd("finish")
        else:
            self.cmd("step", 1)

    def on_tab(self, sender, app_data):
        alias = dpg.get_item_alias(app_data) or ""
        self.set_view(tab=alias.removeprefix("tab_"))

    def on_dis_click(self, sender, app_data, user_data):
        dpg.set_value(sender, False)
        if user_data is None:
            return
        if user_data in self.bp_addrs:
            self.cmd("delete_breakpoint", user_data, tag="console")
        else:
            self.cmd("breakpoint", user_data, tag="console")

    def on_dis_goto(self, sender, app_data):
        addr = parse_addr(app_data)
        if addr is not None:
            dpg.set_value("dis_follow", False)
            self.set_view(follow=False, dis_addr=addr)

    def on_run_to(self):
        addr = parse_addr(dpg.get_value("dis_goto"))
        if addr is not None:
            self.cmd("until", addr, tag="console")

    def goto_mem(self, addr):
        if addr is None:
            return
        addr &= 0xfffffff0
        dpg.set_value("mem_addr", f"{addr:08x}")
        self.set_view(mem_addr=addr)

    def on_poke(self):
        addr = parse_addr(dpg.get_value("poke_addr"))
        try:
            data = bytes.fromhex(dpg.get_value("poke_data").replace(" ", ""))
        except ValueError:
            self.log("Write: bad hex bytes", RED)
            return
        if addr is None or not data:
            self.log("Write: need an address and bytes", RED)
            return
        self.cmd("write", addr, data, tag="write")

    def on_watch_from_mem(self, kind):
        addr = parse_addr(dpg.get_value("poke_addr"))
        if addr is None:
            self.log("Watch: put the address in the addr box", RED)
            return
        self.cmd("watch", addr, 4, kind, tag="console")

    def on_add_bp(self, *_):
        addr = parse_addr(dpg.get_value("bp_addr"))
        if addr is not None:
            self.cmd("breakpoint", addr, tag="console")

    def on_add_wp(self):
        addr = parse_addr(dpg.get_value("wp_addr"))
        if addr is not None:
            self.cmd("watch", addr, dpg.get_value("wp_len"), dpg.get_value("wp_kind"), tag="console")

    def on_catch(self, sender, app_data, user_data):
        self.cmd("cli", f"{'catch' if app_data else 'uncatch'} {user_data}", tag="console")

    def on_console(self, sender, app_data):
        line = app_data.strip()
        dpg.set_value("console_in", "")
        dpg.focus_item("console_in")
        if not line:
            return
        self.log("> " + line, CYAN)
        self.cmd("cli", line, tag="console")

    def on_sprite_click(self, sender, app_data, user_data):
        for i in range(128):
            dpg.set_value(f"oam{i}_sel", i == user_data)
        self.selected_sprite = user_data
        self.redraw_tab()
        self.redraw_overlay()

    # events

    def pump(self):
        while True:
            try:
                kind, *rest = self.link.events.get_nowait()
            except queue.Empty:
                return

            if kind == "connected":
                self.connected = True
                self.log(f"Connected to {self.address}: {rest[0]}", GREEN)
                # Catches don't survive an emulator restart; the checkboxes reset too.
                for c in CATCHES:
                    dpg.set_value(f"catch_{c}", False)
            elif kind == "disconnected":
                if self.connected:
                    self.log(f"Disconnected: {rest[0] or ''}", RED)
                self.connected = False
                dpg.set_value("status_line", f"Waiting for the emulator on {self.address} "
                                             "(start it with -s)...")
            elif kind == "reply":
                self.on_reply(*rest)
            elif kind == "status":
                self.show_status(rest[0])
            elif kind == "snapshot":
                self.show_snapshot(rest[0])

    def on_reply(self, tag, result):
        if isinstance(result, GBAError):
            self.log(f"error: {result}", RED)
        elif tag == "console" and result:
            self.log(result)
        elif tag == "write":
            self.log("Written.", GREEN)

    def show_status(self, st):
        self.status = st
        state = "PAUSED" if st["paused"] else "running"
        halted = "  (halted)" if st["halted"] else ""
        dpg.set_value("status_line", f"{state}  frame {st['frame']}  line {st['vcount']}  "
                                     f"pc {st['pc']:08x} {'thumb' if st['thumb'] else 'arm'}{halted}")
        dpg.set_value("reason_line", st["reason"] if st["paused"] else "")
        dpg.configure_item("btn_run", label="Continue" if st["paused"] else "Pause")

    def show_snapshot(self, snap):
        st = snap["status"]

        if st["paused"] and st["stops"] != self.last_stops:
            self.regs_at_stop, self.last_stops = self.paused_regs, st["stops"]

        self.snap = snap
        self.show_status(st)

        if snap.get("bps"):
            self.bp_addrs = {b["addr"] for b in snap["bps"]["breakpoints"]}

        self.palette = dec.palette_rgba(snap["pram"]) if snap.get("pram") else np.zeros((512, 4), np.float32)
        self.sprites = dec.parse_oam(snap["oam"]) if snap.get("oam") else []

        if snap.get("screen"):
            self.upload("tex_screen", upscale(dec.screen_rgba(snap["screen"]), SCALE))

        if snap.get("regs"):
            self.show_regs(snap["regs"], st["paused"])
            if st["paused"]:
                self.paused_regs = snap["regs"]

        self.show_disassembly(snap)
        self.redraw_overlay()
        self.redraw_tab()

    #  panels

    def show_regs(self, regs, paused):
        base = self.regs_at_stop if paused else None

        for i, v in enumerate(regs["r"]):
            changed = base is not None and base["r"][i] != v and i != 15
            dpg.set_value(f"reg{i}", f"{REG_NAMES[i]:>3}: {v:08x}")
            dpg.configure_item(f"reg{i}", color=RED if changed else WHITE)

        cpsr = regs["cpsr"]
        dpg.set_value("reg_cpsr", f"cpsr: {cpsr:08x}  {dec.cpsr_text(cpsr)}")

        mode = dec.MODE_NAMES.get(cpsr & 0x1f, "")
        spsr = regs["spsr"].get(mode)
        dpg.set_value("reg_spsr", f"spsr: {spsr:08x}  {dec.cpsr_text(spsr)}" if spsr is not None else "spsr: (none in usr/sys)")

        b = regs["banked"]
        dpg.set_value("reg_banked",
                      f"saved sp/lr  usr {b['usr'][5]:08x}/{b['usr'][6]:08x}  irq {b['irq'][0]:08x}/{b['irq'][1]:08x}\n"
                      f"             svc {b['svc'][0]:08x}/{b['svc'][1]:08x}")

    def show_disassembly(self, snap):
        pc = snap["status"]["pc"]
        rows = snap.get("dis") or []

        for i in range(DIS_ROWS):
            tag = f"dis{i}"
            if i >= len(rows):
                dpg.configure_item(tag, label="", user_data=None)
                continue

            addr, raw, text = rows[i]
            is_pc, is_bp = addr == pc, addr in self.bp_addrs
            mark = ("*" if is_bp else " ") + (">" if is_pc else " ")
            dpg.configure_item(tag, label=f"{mark} {addr:08x}  {raw:<9}  {text}", user_data=addr)
            dpg.bind_item_theme(tag, self.theme_bp_pc if is_pc and is_bp else
                                self.theme_pc if is_pc else self.theme_bp if is_bp else 0)

    def redraw_overlay(self, *_):
        dpg.delete_item("screen_overlay", children_only=True)
        snap = self.snap
        if not snap or not snap.get("io"):
            return

        io, st, S = snap["io"], snap["status"], SCALE

        if dpg.get_value("ov_beam") and st["paused"] and st["vcount"] < 160:
            y = (st["vcount"] + 1) * S
            # Below the beam is last frame's picture: this frame hasn't drawn it yet.
            dpg.draw_rectangle((0, y), (240 * S, 160 * S), fill=(0, 0, 0, 110), color=(0, 0, 0, 0),
                               parent="screen_overlay")
            dpg.draw_line((0, y), (240 * S, y), color=RED, thickness=1, parent="screen_overlay")

        if dpg.get_value("ov_win"):
            for w, color in ((0, YELLOW), (1, CYAN)):
                if io["dispcnt"] & (0x2000 << w):
                    h, v = io[f"win{w}h"], io[f"win{w}v"]
                    dpg.draw_rectangle(((h >> 8) * S, (v >> 8) * S), ((h & 0xff) * S, (v & 0xff) * S),
                                       color=color, thickness=1, parent="screen_overlay")

        for s in self.sprites:
            selected = s["index"] == self.selected_sprite
            if s["hidden"] or not (selected or dpg.get_value("ov_obj")):
                continue
            w, h = (s["w"] * 2, s["h"] * 2) if s["double"] else (s["w"], s["h"])
            if s["x"] + w <= 0 or s["x"] >= 240 or s["y"] + h <= 0 or s["y"] >= 160:
                continue
            dpg.draw_rectangle((s["x"] * S, s["y"] * S), ((s["x"] + w) * S, (s["y"] + h) * S),
                               color=MAGENTA if selected else GREEN, thickness=2 if selected else 1,
                               parent="screen_overlay")

    def redraw_tab(self):
        snap = self.snap
        if not snap:
            return

        tab = self.link.view["tab"]

        if tab == "I/O" and snap.get("io"):
            dpg.set_value("io_text", dec.describe_io(snap["io"]))
        elif tab == "Memory" and snap.get("mem") is not None:
            self.show_memory(snap["view"]["mem_addr"], snap["mem"])
        elif tab == "Palettes":
            pal = self.palette.reshape(32, 16, 4)
            self.upload("tex_pal", upscale(pal, PAL_CELL))
        elif tab == "Tiles" and snap.get("vram"):
            self.show_tiles(snap["vram"])
        elif tab == "Backgrounds" and snap.get("vram"):
            self.show_bg(snap["vram"], snap["io"])
        elif tab == "Sprites" and snap.get("vram"):
            self.show_sprites(snap["vram"], snap["io"])
        elif tab == "Breakpoints" and snap.get("bps"):
            self.show_breakpoints(snap["bps"])

    def show_memory(self, base, data):
        lines = []
        for row in range(len(data) // 16):
            chunk = data[row * 16:row * 16 + 16]
            hexpart = " ".join(f"{b:02x}" for b in chunk[:8]) + "  " + " ".join(f"{b:02x}" for b in chunk[8:])
            text = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
            lines.append(f"{base + row * 16:08x}  {hexpart}  {text}")
        dpg.set_value("mem_text", "\n".join(lines))

    def tile_params(self):
        obj = dpg.get_value("tiles_src").startswith("OBJ")
        c256 = dpg.get_value("tiles_bpp") == "8bpp"
        return obj, c256

    def show_tiles(self, vram):
        obj, c256 = self.tile_params()
        v = np.frombuffer(vram, np.uint8)
        data = v[0x10000:0x18000] if obj else v[:0x10000]
        tiles = dec.tiles_8bpp(data) if c256 else dec.tiles_4bpp(data)
        sheet = dec.tile_sheet(tiles, 32)

        base = (256 if obj else 0) + (0 if c256 else dpg.get_value("tiles_pal") * 16)
        img = upscale(dec.colorize(sheet, self.palette, base), 2)
        self.upload("tex_tiles", img)

        h = img.shape[0]
        dpg.configure_item("tiles_img", pmax=(TILE_TEX_W, h), uv_max=(1, h / TILE_TEX_H))
        dpg.configure_item("tiles_draw", height=h)

    def show_bg(self, vram, io):
        n = int(dpg.get_value("bg_sel")[2])
        mode = io["dispcnt"] & 7
        cnt = io[f"bg{n}"]["cnt"]
        info = dec.bg_info(cnt)
        enabled = bool(io["dispcnt"] & (0x100 << n))
        dpg.delete_item("bg_overlay", children_only=True)

        if mode >= 3:
            page = 1 if dpg.get_value("bg_page") == "page 1" else 0
            img = dec.render_bitmap(vram, mode, page, self.palette)
            desc = f"mode {mode} bitmap, page {page} shown (displaying page {(io['dispcnt'] >> 4) & 1})"
            scroll = None
        elif (mode == 1 and n == 2) or (mode == 2 and n >= 2):
            img = dec.colorize(dec.render_affine_bg(vram, cnt), self.palette)
            desc = (f"BG{n} affine {img.shape[1]}x{img.shape[0]}  char {info['char_base']:05x}  "
                    f"map {info['screen_base']:05x}  {'wrap' if info['wrap'] else 'no wrap'}")
            scroll = ("affine", io[f"affine{n}"])
        elif (mode == 1 and n == 3) or (mode == 2 and n < 2):
            img = np.zeros((8, 8, 4), np.float32)
            desc = f"BG{n} does not exist in mode {mode}"
            scroll = None
        else:
            img = dec.colorize(dec.render_text_bg(vram, cnt), self.palette)
            desc = (f"BG{n} text {img.shape[1]}x{img.shape[0]}  char {info['char_base']:05x}  "
                    f"map {info['screen_base']:05x}  {'256' if info['color256'] else '16'} colours  "
                    f"scroll ({io[f'bg{n}']['hofs']}, {io[f'bg{n}']['vofs']})")
            scroll = ("text", io[f"bg{n}"])

        prefix = "" if enabled or mode >= 3 else "[disabled]  "
        dpg.set_value("bg_info", prefix + desc + f"  prio {info['priority']}"
                      + ("  MOSAIC" if info["mosaic"] else ""))

        h, w = img.shape[:2]
        k = 2 if max(w, h) <= 256 else 1
        img = upscale(img, k)
        self.upload("tex_bg", img)
        dpg.configure_item("bg_img", pmax=(w * k, h * k), uv_max=(w * k / BG_TEX, h * k / BG_TEX))
        dpg.configure_item("bg_draw", width=w * k, height=h * k)

        if not scroll or not dpg.get_value("bg_viewport"):
            return

        if scroll[0] == "text":
            # The 240x160 view, wrapped around the map edges.
            x0, y0 = scroll[1]["hofs"] % w, scroll[1]["vofs"] % h
            for dx in (0, -w):
                for dy in (0, -h):
                    x, y = x0 + dx, y0 + dy
                    if x + 240 > 0 and y + 160 > 0 and x < w and y < h:
                        dpg.draw_rectangle((x * k, y * k), ((x + 240) * k, (y + 160) * k),
                                           color=YELLOW, thickness=2, parent="bg_overlay")
        else:
            quad = [(x * k, y * k) for x, y in dec.affine_viewport(scroll[1])]
            dpg.draw_quad(*quad, color=YELLOW, thickness=2, parent="bg_overlay")
            dpg.draw_circle(quad[0], 4, color=YELLOW, fill=YELLOW, parent="bg_overlay")

    def show_sprites(self, vram, io):
        for s in self.sprites:
            i = s["index"]
            flags = "".join([
                "A" if s["affine"] else "", "D" if s["double"] else "", "H" if s["hflip"] else "",
                "V" if s["vflip"] else "", "M" if s["mosaic"] else "", "8" if s["color256"] else "",
                "-" if s["hidden"] else "",
            ])
            row = (s["x"], s["y"], f"{s['w']}x{s['h']}", f"{s['tile']:03x}", s["palette"], s["priority"],
                   s["mode"], flags)
            if self.sprite_rows.get(i) == row:
                continue
            self.sprite_rows[i] = row
            # Games park unused sprites off-screen rather than hiding them
            w, h = (s["w"] * 2, s["h"] * 2) if s["double"] else (s["w"], s["h"])
            offscreen = s["x"] + w <= 0 or s["x"] >= 240 or s["y"] + h <= 0 or s["y"] >= 160
            for col, val in zip(["x", "y", "size", "tile", "pal", "prio", "mode", "flags"], row):
                dpg.set_value(f"oam{i}_{col}", str(val))
                dpg.configure_item(f"oam{i}_{col}", color=GREY if s["hidden"] or offscreen else WHITE)

        if self.selected_sprite is None:
            return

        s = self.sprites[self.selected_sprite]
        idx = dec.render_sprite(vram, s, bool(io["dispcnt"] & 0x40))
        img = upscale(dec.colorize(idx, self.palette), SPRITE_ZOOM)
        self.upload("tex_sprite", img)
        h, w = img.shape[:2]
        size = 64 * SPRITE_ZOOM
        dpg.configure_item("sprite_img", pmax=(w, h), uv_max=(w / size, h / size))

        a0, a1, a2 = s["attr"]
        info = [f"OBJ {s['index']}   attr {a0:04x} {a1:04x} {a2:04x}",
                f"pos ({s['x']}, {s['y']})  {s['w']}x{s['h']}  tile {s['tile']:03x}  "
                f"@ {0x06010000 + (s['tile'] & 0x3ff) * 32:08x}",
                f"{'256 colours' if s['color256'] else 'palette ' + str(s['palette'])}  "
                f"priority {s['priority']}  mode {s['mode']}",
                f"{'hidden' if s['hidden'] else 'visible'}  mosaic {'on' if s['mosaic'] else 'off'}  "
                f"flip {'H' if s['hflip'] else ''}{'V' if s['vflip'] else ''}"]
        if s["affine"]:
            pa, pb, pc, pd = dec.obj_affine_matrix(self.snap["oam"], s["affine_index"])
            info.append(f"affine #{s['affine_index']}{' double-size' if s['double'] else ''}  "
                        f"pa {pa / 256:+.3f} pb {pb / 256:+.3f} pc {pc / 256:+.3f} pd {pd / 256:+.3f}")
            info.append("(preview is untransformed)")
        dpg.set_value("sprite_info", "\n".join(info))

    def show_breakpoints(self, bps):
        dpg.delete_item("bp_list", children_only=True)
        if not bps["breakpoints"]:
            dpg.add_text("No breakpoints.", parent="bp_list", color=GREY)
        for b in bps["breakpoints"]:
            with dpg.group(horizontal=True, parent="bp_list"):
                dpg.add_button(label="x", callback=lambda s, a, u: self.cmd("delete_breakpoint", u, tag="console"),
                               user_data=b["addr"])
                dpg.add_text(f"{b['addr']:08x}   hits {b['hits']}")

        dpg.delete_item("wp_list", children_only=True)
        if not bps["watchpoints"]:
            dpg.add_text("No watchpoints.", parent="wp_list", color=GREY)
        for w in bps["watchpoints"]:
            kind = ("r" if w["read"] else "") + ("w" if w["write"] else "")
            with dpg.group(horizontal=True, parent="wp_list"):
                dpg.add_button(label="x", callback=lambda s, a, u: self.cmd("unwatch", u, tag="console"),
                               user_data=w["addr"])
                dpg.add_text(f"{w['addr']:08x}-{w['addr'] + w['len'] - 1:08x}  {kind}")

    #  hover readouts

    def hover(self):
        if not self.snap:
            return

        if dpg.is_item_hovered("screen"):
            x, y = (int(c // SCALE) for c in dpg.get_drawing_mouse_pos())
            if 0 <= x < 240 and 0 <= y < 160:
                hits = [s["index"] for s in self.sprites if not s["hidden"] and
                        s["x"] <= x < s["x"] + s["w"] * (2 if s["double"] else 1) and
                        s["y"] <= y < s["y"] + s["h"] * (2 if s["double"] else 1)]
                dpg.set_value("screen_hover", f"({x}, {y})" + (f"  OBJ {', '.join(map(str, hits[:8]))}" if hits else ""))

        if dpg.is_item_hovered("tiles_draw"):
            x, y = (int(c // 16) for c in dpg.get_drawing_mouse_pos())
            obj, c256 = self.tile_params()
            n = y * 32 + x
            addr = 0x06000000 + (0x10000 if obj else 0) + n * (64 if c256 else 32)
            # OBJ tile numbers count 32-byte units, so 8bpp tiles step by 2
            number = n * 2 if obj and c256 else n
            dpg.set_value("tiles_hover", f"tile {number:03x}  @ {addr:08x}")

        if dpg.is_item_hovered("pal_draw"):
            mx, my = dpg.get_drawing_mouse_pos()
            half = 16 * PAL_CELL
            obj = mx >= half + 24
            col, row = int((mx - (half + 24 if obj else 0)) // PAL_CELL), int(my // PAL_CELL)
            if 0 <= col < 16 and 0 <= row < 16:
                i = (256 if obj else 0) + row * 16 + col
                raw = int.from_bytes(self.snap["pram"][i * 2:i * 2 + 2], "little")
                dpg.set_value("pal_hover", f"{'OBJ' if obj else 'BG'} {i & 0xff:02x} (bank {row}, {col})  "
                                           f"{raw:04x}  r{raw & 31} g{(raw >> 5) & 31} b{(raw >> 10) & 31}  "
                                           f"@ {0x05000000 + i * 2:08x}")

    #  main loop

    def run(self):
        dpg.create_context()
        dpg.create_viewport(title="GBA X-ray", width=1640, height=960)
        self.build()
        dpg.setup_dearpygui()
        dpg.show_viewport()
        dpg.set_primary_window("main", True)

        self.link.start()

        while dpg.is_dearpygui_running():
            self.pump()
            self.hover()
            dpg.render_dearpygui_frame()

        dpg.destroy_context()


def main():
    ap = argparse.ArgumentParser(description="Live inspector for the GameBoyAdvance emulator (run it with -s).")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=DEFAULT_PORT)
    args = ap.parse_args()

    XRay(args.host, args.port).run()


if __name__ == "__main__":
    main()
