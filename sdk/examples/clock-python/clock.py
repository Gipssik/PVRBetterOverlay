"""Example PVRBetterOverlay plugin: a digital clock, drawn with plain Python (no packages needed).

The overlay starts this script (see plugin.json) and creates one shared-memory section per widget:
    Local\\PVRBetterOverlay.Plugin.<plugin id>.<widget id>
a 64-byte header followed by width * height BGRA pixels (premultiplied alpha). We draw into a buffer and
publish it with the frame counter (a seqlock): odd while writing, even when the frame is complete.
The protocol is described in docs/plugins.md and sdk/include/pvrbo_plugin.h.

Run it by hand to test without the overlay:  python clock.py --standalone  (writes clock.bmp and exits)
"""

import mmap
import os
import struct
import sys
import time

MAGIC = 0x57425650
SHOWN, EDITING, DRIVING = 0x1, 0x2, 0x4
HEADER_SIZE = 64
OFF_MAGIC, OFF_WIDTH, OFF_HEIGHT, OFF_FLAGS, OFF_SEQ = 0, 8, 12, 20, 24

WIDGET_ID = "clock"
W, H = 480, 160  # must match plugin.json


def pixel(r, g, b, a):
    """A premultiplied BGRA pixel from straight 0..255 color and 0..1 alpha."""
    return bytes((int(b * a), int(g * a), int(r * a), int(255 * a)))


PLATE = pixel(10, 12, 16, 0.62)
LIT = pixel(235, 240, 248, 1.0)
DIM = pixel(34, 38, 46, 0.66)  # unlit segments: the plate, a touch lighter (pixels replace, not blend)
ACCENT = pixel(92, 158, 255, 1.0)


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.buf = bytearray(w * h * 4)

    def clear(self):
        self.buf[:] = bytes(len(self.buf))

    def rect(self, x0, y0, x1, y1, px):
        x0, x1 = max(0, int(x0)), min(self.w, int(x1))
        y0, y1 = max(0, int(y0)), min(self.h, int(y1))
        if x1 <= x0:
            return
        row = px * (x1 - x0)
        for y in range(y0, y1):
            start = (y * self.w + x0) * 4
            self.buf[start:start + len(row)] = row

    def rounded(self, x0, y0, x1, y1, radius, px):
        for y in range(int(y0), int(y1)):
            # Inset of the row at the corners (a circle of `radius`).
            dy = max(0.0, max(y0 + radius - y - 0.5, y + 0.5 - (y1 - radius)))
            inset = radius - (max(0.0, radius * radius - dy * dy)) ** 0.5 if dy > 0 else 0
            self.rect(x0 + inset, y, x1 - inset, y + 1, px)


# Seven-segment digits: which of a b c d e f g are on.
SEGMENTS = {
    "0": "abcdef", "1": "bc", "2": "abdeg", "3": "abcdg", "4": "bcfg",
    "5": "acdfg", "6": "acdefg", "7": "abc", "8": "abcdefg", "9": "abcdfg",
}


def digit(c, ch, x, y, w, h, t):
    on = SEGMENTS.get(ch, "")
    half = h // 2
    spots = {
        "a": (x + t, y, x + w - t, y + t),
        "b": (x + w - t, y + t, x + w, y + half),
        "c": (x + w - t, y + half, x + w, y + h - t),
        "d": (x + t, y + h - t, x + w - t, y + h),
        "e": (x, y + half, x + t, y + h - t),
        "f": (x, y + t, x + t, y + half),
        "g": (x + t, y + half - t // 2, x + w - t, y + half + t - t // 2),
    }
    for name, r in spots.items():
        c.rect(*r, LIT if name in on else DIM)


def draw(c, flags):
    c.clear()
    c.rounded(8, 8, W - 8, H - 8, 28, PLATE)
    now = time.localtime()
    text = time.strftime("%H%M%S", now)
    dw, dh, t, gap, colon = 44, 84, 10, 14, 34
    x = (W - (6 * dw + 5 * gap + 2 * colon)) // 2
    y = (H - dh) // 2 - 6
    for i, ch in enumerate(text):
        digit(c, ch, x, y, dw, dh, t)
        x += dw + gap
        if i in (1, 3):  # colon, centered in its slot
            cx = x + (colon - gap - t) // 2
            c.rect(cx, y + 22, cx + t, y + 22 + t, ACCENT)
            c.rect(cx, y + dh - 32, cx + t, y + dh - 22, ACCENT)
            x += colon
    # A thin line that shows the flags: blue while driving, grey otherwise.
    c.rect(60, H - 30, W - 60, H - 27, ACCENT if flags & DRIVING else DIM)


def open_section(prefix):
    """Opens the widget's section once the overlay has set it up (magic and size written)."""
    name = prefix + WIDGET_ID
    size = HEADER_SIZE + W * H * 4
    while True:
        m = mmap.mmap(-1, size, tagname=name)
        magic, = struct.unpack_from("<I", m, OFF_MAGIC)
        width, height = struct.unpack_from("<II", m, OFF_WIDTH)
        if magic == MAGIC and (width, height) == (W, H):
            return m
        m.close()
        time.sleep(1)


def publish(m, pixels):
    seq, = struct.unpack_from("<I", m, OFF_SEQ)
    if seq & 1:
        seq += 1  # a previous run died mid-frame
    struct.pack_into("<I", m, OFF_SEQ, seq + 1)  # odd: writing
    m[HEADER_SIZE:HEADER_SIZE + len(pixels)] = pixels
    struct.pack_into("<I", m, OFF_SEQ, seq + 2)  # even: complete


def write_bmp(path, c):
    """Saves the canvas as a 32-bit BMP (handy to check the drawing without a headset)."""
    rows = b"".join(bytes(c.buf[(y * c.w) * 4:(y * c.w + c.w) * 4]) for y in reversed(range(c.h)))
    header = struct.pack("<2sIHHI", b"BM", 54 + len(rows), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, c.w, c.h, 1, 32, 0, len(rows), 2835, 2835, 0, 0)
    with open(path, "wb") as f:
        f.write(header + info + rows)


def main():
    canvas = Canvas(W, H)
    if "--standalone" in sys.argv:
        draw(canvas, 0)
        write_bmp("clock.bmp", canvas)
        print("wrote clock.bmp")
        return
    prefix = os.environ.get("PVRBO_SECTION_PREFIX")
    if not prefix:
        sys.exit("Start me from PVRBetterOverlay (or pass --standalone).")
    section = open_section(prefix)
    last = None
    while True:
        flags, = struct.unpack_from("<I", section, OFF_FLAGS)
        stamp = (time.strftime("%H%M%S"), flags & DRIVING)
        if flags & SHOWN and stamp != last:
            draw(canvas, flags)
            publish(section, canvas.buf)
            last = stamp
        time.sleep(0.1)


if __name__ == "__main__":
    main()
