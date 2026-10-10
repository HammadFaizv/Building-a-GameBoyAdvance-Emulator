"""Decode raw GBA memory into images and readable register dumps.

Pure functions over bytes from the debug server, no GUI: tile sheets,
background maps, sprites, palettes, and the I/O register descriptions.
Images are palette-index arrays (0 = transparent) until colorize() turns them
into float32 RGBA, the format the GUI's textures take.
"""

import numpy as np

SCREEN_W, SCREEN_H = 240, 160

BG_VRAM = 0x10000   # BG tiles and maps (tiled modes)
OBJ_VRAM = 0x10000  # OBJ tiles start here, 32KB

# (shape, size) -> (width, height) in pixels
OBJ_SIZES = {
    (0, 0): (8, 8),   (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
    (1, 0): (16, 8),  (1, 1): (32, 8),  (1, 2): (32, 16), (1, 3): (64, 32),
    (2, 0): (8, 16),  (2, 1): (8, 32),  (2, 2): (16, 32), (2, 3): (32, 64),
}

MODE_NAMES = {0x10: "usr", 0x11: "fiq", 0x12: "irq", 0x13: "svc",
              0x17: "abt", 0x1b: "und", 0x1f: "sys"}

IRQ_NAMES = ["VBlank", "HBlank", "VCount", "Timer0", "Timer1", "Timer2", "Timer3",
             "Serial", "DMA0", "DMA1", "DMA2", "DMA3", "Keypad", "GamePak"]

KEY_NAMES = ["A", "B", "Select", "Start", "Right", "Left", "Up", "Down", "R", "L"]


# ---------------------------------------------------------------- colours

def palette_rgba(pram: bytes) -> np.ndarray:
    """512 BGR555 entries -> (512, 4) float32 RGBA. 0-255 are BG, 256-511 OBJ."""
    c = np.frombuffer(pram, "<u2")[:512].astype(np.uint32)
    rgb = np.stack([c & 31, (c >> 5) & 31, (c >> 10) & 31], axis=1) / 31.0
    return np.concatenate([rgb, np.ones((len(c), 1))], axis=1).astype(np.float32)


def bgr555_image(words: np.ndarray) -> np.ndarray:
    """Array of BGR555 halfwords -> same shape + RGBA float32."""
    c = words.astype(np.uint32)
    out = np.empty(c.shape + (4,), np.float32)
    out[..., 0] = (c & 31) / 31.0
    out[..., 1] = ((c >> 5) & 31) / 31.0
    out[..., 2] = ((c >> 10) & 31) / 31.0
    out[..., 3] = 1.0
    return out


def checkerboard(h: int, w: int, cell: int = 4) -> np.ndarray:
    """Grey checks shown where a layer is transparent."""
    y, x = np.indices((h, w))
    v = np.where(((y // cell) + (x // cell)) % 2, 0.22, 0.30).astype(np.float32)
    return np.stack([v, v, v, np.ones_like(v)], axis=-1)


def colorize(indices: np.ndarray, palette: np.ndarray, base: int = 0) -> np.ndarray:
    """Palette indices -> RGBA; index 0 shows the checkerboard."""
    rgba = palette[(indices.astype(np.int32) + base) & 0x1ff]
    clear = indices == 0
    if clear.any():
        rgba[clear] = checkerboard(*indices.shape)[clear]
    return rgba


def screen_rgba(fb: bytes) -> np.ndarray:
    """Framebuffer bytes (A R G B per pixel) -> (160, 240, 4) float32."""
    a = np.frombuffer(fb, np.uint8).reshape(SCREEN_H, SCREEN_W, 4)
    return (a[..., [1, 2, 3, 0]] / 255.0).astype(np.float32)


# ---------------------------------------------------------------- tiles

def _padded(data: np.ndarray, start: int, length: int) -> np.ndarray:
    """data[start:start+length], zero-filled past the end."""
    out = np.zeros(length, np.uint8)
    chunk = data[start:start + length]
    out[:len(chunk)] = chunk
    return out


def tiles_4bpp(data: np.ndarray) -> np.ndarray:
    """Bytes -> (n, 8, 8) indices 0-15; low nibble is the left pixel."""
    n = len(data) // 32
    a = data[:n * 32].reshape(n, 8, 4)
    return np.stack([a & 15, a >> 4], axis=-1).reshape(n, 8, 8)


def tiles_8bpp(data: np.ndarray) -> np.ndarray:
    n = len(data) // 64
    return data[:n * 64].reshape(n, 8, 8)


def tile_sheet(tiles: np.ndarray, cols: int = 32) -> np.ndarray:
    """(n, 8, 8) -> one image `cols` tiles wide."""
    n = len(tiles)
    rows = -(-n // cols)
    if rows * cols != n:
        tiles = np.concatenate([tiles, np.zeros((rows * cols - n, 8, 8), tiles.dtype)])
    return tiles.reshape(rows, cols, 8, 8).transpose(0, 2, 1, 3).reshape(rows * 8, cols * 8)


def _arrange(px: np.ndarray) -> np.ndarray:
    """(rows, cols, 8, 8) tile pixels -> (rows*8, cols*8) image."""
    r, c = px.shape[:2]
    return px.transpose(0, 2, 1, 3).reshape(r * 8, c * 8)


# ---------------------------------------------------------------- backgrounds

def bg_info(cnt: int) -> dict:
    return {
        "priority": cnt & 3,
        "char_base": ((cnt >> 2) & 3) * 0x4000,
        "mosaic": bool(cnt & 0x40),
        "color256": bool(cnt & 0x80),
        "screen_base": ((cnt >> 8) & 31) * 0x800,
        "wrap": bool(cnt & 0x2000),
        "size": cnt >> 14,
    }


def text_bg_size(size: int):
    """Map size in pixels of a text BG."""
    return [(256, 256), (512, 256), (256, 512), (512, 512)][size]


def affine_bg_size(size: int) -> int:
    return 128 << size


def render_text_bg(vram: bytes, cnt: int) -> np.ndarray:
    """Whole text-mode map as palette indices (with the 16-colour bank folded in)."""
    info = bg_info(cnt)
    v = np.frombuffer(vram, np.uint8)[:BG_VRAM]
    wb, hb = [(1, 1), (2, 1), (1, 2), (2, 2)][info["size"]]

    # Screen blocks are 32x32 entries each, laid out left-right then top-bottom
    rows = []
    for by in range(hb):
        row = []
        for bx in range(wb):
            block = _padded(v, info["screen_base"] + (by * wb + bx) * 0x800, 0x800)
            row.append(block.view("<u2").reshape(32, 32))
        rows.append(np.concatenate(row, axis=1))
    entries = np.concatenate(rows, axis=0).astype(np.int32)

    tile = entries & 0x3ff
    hflip = (entries >> 10) & 1
    vflip = (entries >> 11) & 1
    bank = entries >> 12

    if info["color256"]:
        tiles = tiles_8bpp(_padded(v, info["char_base"], 1024 * 64))
    else:
        tiles = tiles_4bpp(_padded(v, info["char_base"], 1024 * 32))

    px = tiles[tile].astype(np.int32)
    px = np.where(hflip[..., None, None].astype(bool), px[..., :, ::-1], px)
    px = np.where(vflip[..., None, None].astype(bool), px[..., ::-1, :], px)

    if not info["color256"]:
        px = np.where(px != 0, px + bank[..., None, None] * 16, 0)

    return _arrange(px)


def render_affine_bg(vram: bytes, cnt: int) -> np.ndarray:
    """Whole rotation/scaling map (one byte per entry, 256 colours, no flips)."""
    info = bg_info(cnt)
    v = np.frombuffer(vram, np.uint8)[:BG_VRAM]
    n = 16 << info["size"]

    entries = _padded(v, info["screen_base"], n * n).reshape(n, n)
    tiles = tiles_8bpp(_padded(v, info["char_base"], 256 * 64))

    return _arrange(tiles[entries].astype(np.int32))


def render_bitmap(vram: bytes, mode: int, page: int, palette: np.ndarray) -> np.ndarray:
    """Mode 3/4/5 frame as RGBA."""
    v = np.frombuffer(vram, np.uint8)
    base = page * 0xa000

    if mode == 3:
        return bgr555_image(v[:240 * 160 * 2].view("<u2").reshape(160, 240))
    if mode == 4:
        return palette[v[base:base + 240 * 160].reshape(160, 240)].copy()
    if mode == 5:
        return bgr555_image(v[base:base + 160 * 128 * 2].view("<u2").reshape(128, 160))

    raise ValueError(f"mode {mode} is not a bitmap mode")


def affine_viewport(aff: dict):
    """Corners of the screen mapped into BG space, from the reference point
    and matrix the game wrote (the 240x160 view as a quad, in BG pixels)."""
    x0, y0 = aff["x"] / 256.0, aff["y"] / 256.0
    pa, pb, pc, pd = (aff[k] / 256.0 for k in ("pa", "pb", "pc", "pd"))

    def at(sx, sy):
        return (x0 + pa * sx + pb * sy, y0 + pc * sx + pd * sy)

    return [at(0, 0), at(SCREEN_W, 0), at(SCREEN_W, SCREEN_H), at(0, SCREEN_H)]


# sprites

def parse_oam(oam: bytes) -> list:
    a = np.frombuffer(oam, "<u2")[:128 * 4].reshape(128, 4)
    out = []

    for i, (a0, a1, a2, _) in enumerate(a.tolist()):
        affine = bool(a0 & 0x100)
        shape, size = (a0 >> 14) & 3, (a1 >> 14) & 3
        w, h = OBJ_SIZES.get((shape, size), (8, 8))
        double = affine and bool(a0 & 0x200)

        y = a0 & 0xff
        x = a1 & 0x1ff
        if x >= 240:
            x -= 512
        if y + (h * 2 if double else h) > 255:
            y -= 256

        out.append({
            "index": i,
            "attr": (a0, a1, a2),
            "x": x, "y": y, "w": w, "h": h,
            "affine": affine,
            "double": double,
            "hidden": not affine and bool(a0 & 0x200),
            "mode": ["normal", "blend", "window", "prohibited"][(a0 >> 10) & 3],
            "mosaic": bool(a0 & 0x1000),
            "color256": bool(a0 & 0x2000),
            "affine_index": (a1 >> 9) & 31 if affine else None,
            "hflip": not affine and bool(a1 & 0x1000),
            "vflip": not affine and bool(a1 & 0x2000),
            "tile": a2 & 0x3ff,
            "priority": (a2 >> 10) & 3,
            "palette": (a2 >> 12) & 15,
        })

    return out


def obj_affine_matrix(oam: bytes, index: int):
    """PA, PB, PC, PD of OAM affine group `index` (8.8 fixed point)."""
    a = np.frombuffer(oam, "<i2")[:512].reshape(32, 16)[index]
    return int(a[3]), int(a[7]), int(a[11]), int(a[15])


def render_sprite(vram: bytes, spr: dict, map_1d: bool) -> np.ndarray:
    """Sprite pixels as palette indices into the 512-entry palette (0 = clear),
    unflipped by affine transforms but with its H/V flips applied."""
    v = np.frombuffer(vram, np.uint8)
    obj = _padded(v, OBJ_VRAM, 0x8000)
    tw, th = spr["w"] // 8, spr["h"] // 8
    step = 2 if spr["color256"] else 1
    base = spr["tile"] & ~1 if spr["color256"] else spr["tile"]

    px = np.zeros((th, tw, 8, 8), np.int32)

    for ty in range(th):
        for tx in range(tw):
            if map_1d:
                t = base + (ty * tw + tx) * step
            else:
                t = base + ty * 32 + tx * step

            addr = (t & 0x3ff) * 32
            if spr["color256"]:
                data = np.roll(obj, -addr)[:64] if addr + 64 > 0x8000 else obj[addr:addr + 64]
                px[ty, tx] = tiles_8bpp(data)[0]
            else:
                px[ty, tx] = tiles_4bpp(obj[addr:addr + 32])[0]

    img = _arrange(px)

    if spr["hflip"]:
        img = img[:, ::-1]
    if spr["vflip"]:
        img = img[::-1, :]

    bank = 0 if spr["color256"] else spr["palette"] * 16
    return np.where(img != 0, 256 + bank + img, 0)


# ---------------------------------------------------------------- registers

def flags(value: int, names) -> str:
    on = [n for i, n in enumerate(names) if value & (1 << i)]
    return " ".join(on) if on else "-"


def cpsr_text(cpsr: int) -> str:
    f = "".join(c if cpsr & (1 << b) else "-" for c, b in
                (("N", 31), ("Z", 30), ("C", 29), ("V", 28), ("I", 7), ("F", 6), ("T", 5)))
    return f"{f}  {MODE_NAMES.get(cpsr & 0x1f, '???')}  {'thumb' if cpsr & 0x20 else 'arm'}"


def _layers(v: int) -> str:
    return flags(v, ["BG0", "BG1", "BG2", "BG3", "OBJ", "SFX"])


def describe_io(io: dict) -> str:
    """Human-readable dump of the latched I/O registers."""
    L = []
    d = io["dispcnt"]
    mode = d & 7

    L.append("== Display ==")
    L.append(f"DISPCNT  {d:04x}  mode {mode}  page {(d >> 4) & 1}  "
             f"hblank-free {'on' if d & 0x20 else 'off'}  obj-map {'1D' if d & 0x40 else '2D'}  "
             f"forced-blank {'ON' if d & 0x80 else 'off'}")
    L.append("         layers: " + flags(d >> 8, ["BG0", "BG1", "BG2", "BG3", "OBJ", "WIN0", "WIN1", "OBJWIN"]))

    s = io["dispstat"]
    L.append(f"DISPSTAT {s:04x}  flags: {flags(s, ['vblank', 'hblank', 'vcount'])}  "
             f"irq: {flags(s >> 3, ['vblank', 'hblank', 'vcount'])}  vcount-match {s >> 8}")
    L.append(f"VCOUNT   {io['vcount']}")

    L.append("")
    L.append("== Backgrounds ==")
    affine = {0: (), 1: (2,), 2: (2, 3)}.get(mode, ())
    for i in range(4):
        b = io[f"bg{i}"]
        info = bg_info(b["cnt"])
        kind = "affine" if i in affine else ("bitmap" if mode >= 3 and i == 2 else "text")
        if kind == "affine":
            n = affine_bg_size(info["size"])
            size = f"{n}x{n}"
        else:
            size = "%dx%d" % text_bg_size(info["size"])
        L.append(f"BG{i}CNT  {b['cnt']:04x}  {kind:<6} prio {info['priority']}  "
                 f"char {info['char_base']:05x}  map {info['screen_base']:05x}  {size:<7} "
                 f"{'256c' if info['color256'] else ' 16c'}  mosaic {'ON ' if info['mosaic'] else 'off'}"
                 f"{'  wrap' if info['wrap'] else ''}")
        L.append(f"         scroll x {b['hofs']:3d}  y {b['vofs']:3d}")

    for i in (2, 3):
        a = io[f"affine{i}"]
        L.append(f"BG{i} affine  pa {a['pa'] / 256:+.3f}  pb {a['pb'] / 256:+.3f}  "
                 f"pc {a['pc'] / 256:+.3f}  pd {a['pd'] / 256:+.3f}")
        L.append(f"         ref ({a['x'] / 256:.2f}, {a['y'] / 256:.2f})  "
                 f"this line ({a['x_line'] / 256:.2f}, {a['y_line'] / 256:.2f})")

    m = io["mosaic"]
    L.append("")
    L.append("== Effects ==")
    L.append(f"MOSAIC   {m:04x}  bg {(m & 15) + 1}x{((m >> 4) & 15) + 1}  "
             f"obj {((m >> 8) & 15) + 1}x{((m >> 12) & 15) + 1}")

    for w in (0, 1):
        h, v = io[f"win{w}h"], io[f"win{w}v"]
        L.append(f"WIN{w}     x {h >> 8:3d}-{h & 0xff:3d}  y {v >> 8:3d}-{v & 0xff:3d}")
    wi, wo = io["winin"], io["winout"]
    L.append(f"WININ    {wi:04x}  win0: {_layers(wi)}  |  win1: {_layers(wi >> 8)}")
    L.append(f"WINOUT   {wo:04x}  outside: {_layers(wo)}  |  obj-win: {_layers(wo >> 8)}")

    bc = io["bldcnt"]
    bmode = ["none", "alpha", "brighten", "darken"][(bc >> 6) & 3]
    targets = ["BG0", "BG1", "BG2", "BG3", "OBJ", "BD"]
    L.append(f"BLDCNT   {bc:04x}  {bmode}  1st: {flags(bc, targets)}  2nd: {flags(bc >> 8, targets)}")
    ba = io["bldalpha"]
    L.append(f"BLDALPHA {ba:04x}  eva {min(ba & 31, 16)}/16  evb {min((ba >> 8) & 31, 16)}/16")
    L.append(f"BLDY     {io['bldy']:04x}  evy {min(io['bldy'] & 31, 16)}/16")

    L.append("")
    L.append("== Interrupts ==")
    L.append(f"IME {io['ime'] & 1}   halted: {'yes' if io['halted'] else 'no'}")
    L.append(f"IE  {io['ie']:04x}  {flags(io['ie'], IRQ_NAMES)}")
    L.append(f"IF  {io['if']:04x}  {flags(io['if'], IRQ_NAMES)}")

    L.append("")
    L.append("== DMA ==")
    for i, ch in enumerate(io["dma"]):
        c = ch["cnt"]
        timing = ["immediate", "vblank", "hblank", "special"][(c >> 12) & 3]
        dctl = ["inc", "dec", "fixed", "inc+reload"][(c >> 5) & 3]
        sctl = ["inc", "dec", "fixed", "?"][(c >> 7) & 3]
        state = "ON " if c & 0x8000 else "off"
        L.append(f"DMA{i} {state} {c:04x}  {ch['src']:08x} ({sctl}) -> {ch['dst']:08x} ({dctl})  "
                 f"x{ch['count']:04x} {'32' if c & 0x400 else '16'}-bit  {timing}"
                 f"{'  repeat' if c & 0x200 else ''}{'  irq' if c & 0x4000 else ''}")

    L.append("")
    L.append("== Timers ==")
    for i, t in enumerate(io["timers"]):
        c = t["cnt"]
        pre = "cascade" if c & 4 else "1/" + str([1, 64, 256, 1024][c & 3])
        L.append(f"TM{i} {'ON ' if c & 0x80 else 'off'} count {t['count']:04x}  reload {t['reload']:04x}  "
                 f"{pre}{'  irq' if c & 0x40 else ''}")

    L.append("")
    L.append("== Input / system ==")
    keys = ~io["keyinput"] & 0x3ff
    L.append(f"KEYINPUT {io['keyinput']:04x}  held: {flags(keys, KEY_NAMES)}")
    L.append(f"KEYCNT   {io['keycnt']:04x}")
    L.append(f"WAITCNT  {io['waitcnt']:04x}")

    return "\n".join(L)
