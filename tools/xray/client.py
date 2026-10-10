"""Client for the emulator's debug server (src/debug/dbg_server.c).

Start the emulator with `-s`, then:

    from client import GBAClient
    gba = GBAClient()            # 127.0.0.1:7070
    gba.pause()
    print(gba.regs()["r"])
    vram = gba.read(0x06000000, 0x18000)

Requests are one text line; replies are "OK <n>\\n" + n bytes, or "ERR msg\\n".
`batch()` pipelines several requests so they cost one round trip, which
matters while the game runs: the emulator only answers between frames.
"""

import json
import socket

DEFAULT_PORT = 7070

# Memory regions: (start, size)
BIOS  = (0x00000000, 0x4000)
EWRAM = (0x02000000, 0x40000)
IWRAM = (0x03000000, 0x8000)
IO    = (0x04000000, 0x400)
PRAM  = (0x05000000, 0x400)
VRAM  = (0x06000000, 0x18000)
OAM   = (0x07000000, 0x400)
ROM   = (0x08000000, 0x2000000)


class GBAError(Exception):
    """The server answered ERR."""


class GBAClient:
    def __init__(self, host="127.0.0.1", port=DEFAULT_PORT, timeout=5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.reader = self.sock.makefile("rb")
        self.info = self.json("hello")

    def close(self):
        self.reader.close()
        self.sock.close()

    # ---- raw protocol ----

    def _read_reply(self):
        header = self.reader.readline()
        if not header:
            raise ConnectionError("emulator closed the connection")

        header = header.decode().rstrip("\n")

        if header.startswith("OK "):
            size = int(header[3:])
            data = self.reader.read(size)
            if len(data) != size:
                raise ConnectionError("connection closed mid-reply")
            return data

        if header.startswith("ERR "):
            return GBAError(header[4:])

        raise ConnectionError(f"bad reply header {header!r}")

    def batch(self, lines):
        """Send all requests at once, then collect the replies in order.
        Each reply is bytes, or a GBAError instance (not raised)."""
        self.sock.sendall("".join(line + "\n" for line in lines).encode())
        return [self._read_reply() for _ in lines]

    def request(self, line):
        reply = self.batch([line])[0]
        if isinstance(reply, GBAError):
            raise reply
        return reply

    def json(self, line):
        return json.loads(self.request(line))

    # ---- inspection ----

    def status(self):
        return self.json("status")

    def regs(self):
        return self.json("regs")

    def io(self):
        return self.json("io")

    def read(self, addr, length):
        return self.request(f"read {addr:x} {length:x}")

    def read_region(self, region):
        return self.read(*region)

    def read32(self, addr):
        return int.from_bytes(self.read(addr, 4), "little")

    def write(self, addr, data: bytes):
        self.request(f"write {addr:x} {data.hex()}")

    def screen(self):
        """240*160*4 bytes, each pixel A R G B."""
        return self.request("screen")

    def dis(self, addr, count, mode=None):
        """[(addr, raw, text)]; mode is 'arm', 'thumb' or None (CPU state)."""
        line = f"dis {addr:x} {count:x}" + (f" {mode}" if mode else "")
        out = []
        for row in self.request(line).decode().splitlines():
            a, raw, text = row.split("\t", 2)
            out.append((int(a, 16), raw, text))
        return out

    def bps(self):
        return self.json("bps")

    def cli(self, line):
        """Run any command of the terminal debugger prompt; returns its output."""
        return self.request(f"cli {line}").decode()

    # ---- execution ----

    def pause(self):
        self.request("pause")

    def cont(self):
        self.request("cont")

    def step(self, count=1):
        self.request(f"step {count:x}")

    def next(self):
        self.request("next")

    def finish(self):
        self.request("finish")

    def until(self, addr):
        self.request(f"until {addr:x}")

    def frame(self):
        """Run to the next VBlank (a complete picture), then stop."""
        self.request("frame")

    def breakpoint(self, addr):
        return self.cli(f"b {addr:x}")

    def delete_breakpoint(self, addr):
        return self.cli(f"d {addr:x}")

    def watch(self, addr, length=4, kind="w"):
        return self.cli(f"watch {addr:x} {length} {kind}")

    def unwatch(self, addr):
        return self.cli(f"unwatch {addr:x}")

    def catch(self, event):
        return self.cli(f"catch {event}")

    def wait_paused(self, timeout=5.0, poll=0.01):
        """Block until the emulator is stopped; returns the status."""
        import time

        end = time.monotonic() + timeout
        while True:
            st = self.status()
            if st["paused"] or time.monotonic() > end:
                return st
            time.sleep(poll)
