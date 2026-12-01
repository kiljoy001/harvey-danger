#!/usr/bin/env python3
"""Turn gpufs's fbdump console lines into a picture.

gpufs prints the scanout as runs on the console:

    FBD <width> <height> <stride>
    FBR <y> <x> <count> 0x<VALUE>       one line per run of equal pixels
    FBD END
    FBD TRUNC                            if the run cap was reached

The scanout is XRGB8888 (devvop publishes "vop 1 xrgb8888"; vop2 sets
vopfb.format = 0).  In Plan 9 channel notation that is 0xXXRRGGBB: the low
byte is blue, not red.  So a pixel word is decoded as

    r = (v >> 16) & 0xff
    g = (v >>  8) & 0xff
    b =  v        & 0xff
    x = (v >> 24) & 0xff        ignored (the VOP does not use it)

which is the opposite byte order from the 0xRRGGBBAA words the draw
targets use.  Everything here says "xrgb" so the two are not confused.

The X byte is not compared: the scanout carries 0xff there (the words
print as 0xff000000 for black), while the expected screen uses 0x00, so
comparison and the diff mask the top byte and report it separately.

Writes `<base>-raw.png` from the log, `<base>-expected.png` for what
quadtest asked for (a black screen with the four 64x64 quads at
x = 200 + i*400, y = 200, red/green/blue/white), and `<base>-diff.png`
magenta where the two differ.  Also prints each quad's centre pixel.

Tolerates interleaved console noise and CR/LF: the FBD/FBR lines are found
anywhere in a line, so a prompt or a kernel message on the same line does
not matter.

    fbdump2png.py [--out BASE] LOG
    fbdump2png.py --self-test
"""
import argparse
import re
import struct
import sys
import zlib
from pathlib import Path

# quadtest's geometry and the colours it asks for, as XRGB8888 words.
QUAD_Y = 200
QUAD_X0 = 200
QUAD_STEP = 400
QUAD_SIZE = 64
QUADS = [
    ("red", 0x00FF0000),
    ("green", 0x0000FF00),
    ("blue", 0x000000FF),
    ("white", 0x00FFFFFF),
]

FBD = re.compile(r"FBD\s+(\d+)\s+(\d+)\s+(\d+)")
FBR = re.compile(r"FBR\s+(\d+)\s+(\d+)\s+(\d+)\s+0x([0-9a-fA-F]+)")
FBD_END = re.compile(r"FBD\s+END")
FBD_TRUNC = re.compile(r"FBD\s+TRUNC")


def parse(path: Path):
    """Returns (w, h, stride, pixels, truncated, rows_seen)."""
    w = h = stride = 0
    pixels = None
    truncated = False
    rows = set()
    for raw in path.read_text(errors="replace").splitlines():
        line = raw.replace("\r", "").replace("\x00", "")
        if w == 0:
            m = FBD.search(line)
            if m:
                w, h, stride = (int(g) for g in m.groups())
                if not (0 < w <= 8192 and 0 < h <= 8192 and stride >= w * 4):
                    raise SystemExit(f"{path}: implausible FBD {w} {h} {stride}")
                continue
        if FBD_TRUNC.search(line):
            truncated = True
            continue
        m = FBR.search(line)
        if not m or w == 0:
            continue
        y, x, n = (int(g) for g in m.groups()[:3])
        v = int(m.group(4), 16)
        if y >= h or x + n > w or n <= 0:
            print(f"fbdump2png: {path}: run outside the image: {line.strip()}",
                  file=sys.stderr)
            continue
        if pixels is None:
            pixels = [0] * (w * h)
        rows.add(y)
        for i in range(n):
            pixels[y * w + x + i] = v
    if w == 0:
        raise SystemExit(f"{path}: no FBD line")
    if pixels is None:
        raise SystemExit(f"{path}: FBD without any FBR run")
    return w, h, stride, pixels, truncated, len(rows)


def expected(w: int, h: int):
    px = [0] * (w * h)
    for i, (_name, c) in enumerate(QUADS):
        x0 = QUAD_X0 + i * QUAD_STEP - QUAD_SIZE // 2
        y0 = QUAD_Y - QUAD_SIZE // 2
        for y in range(y0, y0 + QUAD_SIZE):
            if 0 <= y < h:
                for x in range(x0, x0 + QUAD_SIZE):
                    if 0 <= x < w:
                        px[y * w + x] = c
    return px


def rgb(v: int) -> tuple:
    """XRGB8888 word -> RGB tuple."""
    return ((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF)


def rgb_bytes(w: int, h: int, pixels) -> bytes:
    out = bytearray()
    for v in pixels[:w * h]:
        r, g, b = rgb(v)
        out += bytes((r, g, b))
    return bytes(out)


def write_png(path: Path, w: int, h: int, pixels) -> None:
    data = rgb_bytes(w, h, pixels)
    try:
        from PIL import Image  # optional
    except ImportError:
        Image = None
    if Image is not None:
        Image.frombytes("RGB", (w, h), data).save(path)
        return
    # stdlib: one filter byte per row, zlib, the three PNG chunks.
    raw = b"".join(b"\x00" + data[y * w * 3:(y + 1) * w * 3]
                   for y in range(h))

    def chunk(tag: bytes, body: bytes) -> bytes:
        return (struct.pack(">I", len(body)) + tag + body +
                struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    path.write_bytes(png)


def centres(w: int, h: int, pixels) -> None:
    for i, (name, c) in enumerate(QUADS):
        x = QUAD_X0 + i * QUAD_STEP
        y = QUAD_Y
        if 0 <= x < w and 0 <= y < h:
            v = pixels[y * w + x]
            print(f"quad {name:5} at {x:4},{y:3}: 0x{v:08x} "
                  f"(x=0x{v >> 24:02x}) -> "
                  f"rgb{''.join('%02x' % b for b in rgb(v))} "
                  f"{'ok' if rgb24(v) == c else 'expected 0x%06x' % c}")
        else:
            print(f"quad {name:5} at {x:4},{y:3}: outside the dump")


def areas(w: int, h: int, pixels) -> int:
    """Every pixel of each 64x64 quad must be its colour, not just the
    centre: the lower-right triangle was right while the upper-left kept
    the fragment shader's varying colour."""
    bad = 0
    for i, (name, c) in enumerate(QUADS):
        x0 = QUAD_X0 + i * QUAD_STEP - QUAD_SIZE // 2
        y0 = QUAD_Y - QUAD_SIZE // 2
        if x0 < 0 or y0 < 0 or x0 + QUAD_SIZE > w or y0 + QUAD_SIZE > h:
            print(f"quad {name:5} area: outside the dump")
            continue
        wrong = 0
        for y in range(y0, y0 + QUAD_SIZE):
            row = y * w
            for x in range(x0, x0 + QUAD_SIZE):
                if rgb24(pixels[row + x]) != c:
                    wrong += 1
        print(f"quad {name:5} area: {wrong}/{QUAD_SIZE * QUAD_SIZE} wrong")
        bad += wrong
    return bad


def rgb24(v: int) -> int:
    """The compared part of a pixel: X is not meaningful."""
    return v & 0xFFFFFF


def diff_image(w: int, h: int, a, b):
    if len(a) != len(b):
        return None
    out = []
    ndiff = 0
    for i in range(w * h):
        if rgb24(a[i]) == rgb24(b[i]):
            out.append(0x00000000)
        else:
            out.append(0x00FF00FF)   # magenta
            ndiff += 1
    return out, ndiff


def render(log: Path, base: Path) -> int:
    w, h, stride, pixels, truncated, rows = parse(log)
    print(f"fbdump2png: {log}: {w}x{h} stride {stride}, "
          f"{rows}/{h} rows, {len(pixels)} pixels"
          + (", TRUNCATED" if truncated else ""))
    write_png(base.with_name(base.name + "-raw.png"), w, h, pixels)
    exp = expected(w, h)
    write_png(base.with_name(base.name + "-expected.png"), w, h, exp)
    d = diff_image(w, h, pixels, exp)
    if d is not None:
        dpx, ndiff = d
        write_png(base.with_name(base.name + "-diff.png"), w, h, dpx)
        print(f"fbdump2png: {ndiff} pixels differ from the expected screen")
    centres(w, h, pixels)
    return 1 if areas(w, h, pixels) else 0


def self_test() -> int:
    """Generate a log from the expected screen, parse it back, compare."""
    w, h = QUAD_X0 + 3 * QUAD_STEP + QUAD_SIZE, 240
    exp = expected(w, h)
    lines = ["HARVEY-ARM64 RC START", "% echo quadtest > /mnt/gpu/ctl",
             "gpufs: ctl quadtest", f"FBD {w} {h} {w * 4}"]
    for y in range(h):
        x = 0
        while x < w:
            v = exp[y * w + x]
            n = 1
            while x + n < w and exp[y * w + x + n] == v:
                n += 1
            # sprinkle console noise and CR into the stream
            noise = "touchfs: no /srv/lkl\r" if (y + x) % 97 == 0 else ""
            lines.append(f"{noise}FBR {y} {x} {n} 0x{v:08x}\r")
            x += n
    lines += ["FBD END", "% "]
    log = Path("/tmp/opencode/fbdump-selftest.log")
    log.write_text("\n".join(lines) + "\n")
    gw, gh, _stride, got, truncated, rows = parse(log)
    if (gw, gh, rows, truncated) != (w, h, h, False):
        print(f"SELFTEST FAIL header {gw}x{gh} rows {rows} trunc {truncated}")
        return 1
    if got != exp:
        bad = [i for i in range(w * h) if got[i] != exp[i]]
        print(f"SELFTEST FAIL {len(bad)} pixels, first {bad[0]}")
        return 1
    base = Path("/tmp/opencode/fbdump-selftest")
    render(log, base)
    print("SELFTEST PASS")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, help="output base name")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("log", nargs="?", type=Path)
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if args.log is None:
        ap.error("a log is needed")
    base = args.out or args.log.with_suffix("")
    return render(args.log, base)


if __name__ == "__main__":
    sys.exit(main())
