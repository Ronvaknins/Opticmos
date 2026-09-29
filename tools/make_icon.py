"""Renders the Opticmos logo (see src/app/resources/icons/logo.svg) into a
multi-resolution Windows .ico without third-party dependencies.

    python tools/make_icon.py src/app/resources/opticmos.ico
"""
import math
import struct
import sys
import zlib

SIZES = [16, 24, 32, 48, 64, 128, 256]
SS = 4  # supersampling factor per axis


def lerp(a, b, t):
    return a + (b - a) * t


def sample(x, y):
    """Colour (r, g, b, a) of the 64x64 design at point (x, y)."""
    # Rounded square 3..61 with radius 13.
    def in_rounded(px, py, x0=3.0, y0=3.0, x1=61.0, y1=61.0, r=13.0):
        cx = min(max(px, x0 + r), x1 - r)
        cy = min(max(py, y0 + r), y1 - r)
        return (px - cx) ** 2 + (py - cy) ** 2 <= r * r and x0 <= px <= x1 and y0 <= py <= y1

    if not in_rounded(x, y):
        return (0, 0, 0, 0)
    t = (y - 3.0) / 58.0
    col = (lerp(0x4a, 0x2a, t), lerp(0x4d, 0x2c, t), lerp(0x52, 0x30, t), 255)
    d = math.hypot(x - 32.0, y - 32.0)
    if abs(d - 17.0) <= 2.5:
        col = (0xd9, 0xdb, 0xde, 255)
    if d <= 7.5:
        col = (0xe5, 0x48, 0x4d, 255)
    return col


def render(size):
    rows = []
    scale = 64.0 / size
    for py in range(size):
        row = bytearray()
        for px in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    r, g, b, a = sample((px + (sx + 0.5) / SS) * scale, (py + (sy + 0.5) / SS) * scale)
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            n = SS * SS
            alpha = acc[3] / n
            if alpha > 0:
                row += bytes([round(acc[0] / acc[3]), round(acc[1] / acc[3]), round(acc[2] / acc[3]), round(alpha)])
            else:
                row += bytes(4)
        rows.append(bytes(row))
    return rows


def png(size, rows):
    raw = b"".join(b"\x00" + r for r in rows)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def main(out):
    images = [png(s, render(s)) for s in SIZES]
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    for s, data in zip(SIZES, images):
        entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    with open(out, "wb") as f:
        f.write(header + entries + b"".join(images))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "opticmos.ico")
