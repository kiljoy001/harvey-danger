#!/usr/bin/env python3
"""Check the framebuffer descriptor gpufs writes for a quad (mode 9).

This is the hardware-free half of the quad test.  gpufs prints the words the
fragment job will read, at the offsets Mesa's genxml gives them:

    gpufs: draw quad target 0x20000000 pa 0x49400000 stride 7680 rect 168,168 64x64
    gpufs: draw quad bound px 168,168..231,231 tiles 10,10..14,14
    gpufs: fbd params 0=0x0 4=0xa000000 8=0x437077f 9=0xa800a8 10=0xe700e7 ...
    gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0x20000000 9=0x0 10=0x1e00 ...
    gpufs: fbd fragjob 0=0xa000a 1=0xe000e 2=0xa009001 3=0x0
    gpufs: fbd ivj 4=0x10015 8=0x5 9=0x28000000 10=0x18070008 13=0x5 18=0xa0094c0
    gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 13=0x6000 14=0xa003090 15=0x0
    gpufs: fbd fragdraw 0=0x1000003 4=0xd000000 20=0xa0092a0 22=0xa002080
    gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 frag 0xa003200+160
    gpufs: fbd vertdraw 4=0x0 16=0xa009140 18=0xa009160 20=0xa0092a0 22=0xa002040
    gpufs: fbd attrib 0xbf533333 0xbf533333 0x0 0x3f800000 0x0 0x0 0x3f800000 0x0
    gpufs: fbd attrdesc abuf 0xa008001 0x20 0xc0 attr 0x2fc00000 0x0 0x2fc00000 0x10
    gpufs: fbd mem pool=0x8100000 heap=0x8140000 var=0x8600000 pos=0x8700000
    gpufs: fbd tilerctx 0=0x0 1=0x0 2=0xff 3=0x437077f 6=0xa009480 7=0x0
    gpufs: fbd vartab gen=0xc000001 pos=0xd000001 v0=0x2fc00001 v1=0x17c39c00 v2=0x37c00000 f0=0x37c00000
    gpufs: fbd vary 0x0 0x0 0x3f800000 0x0 ...

The full-frame bound is what repainted the scanout with the render target's
clear colour and timed out on the board: the fragment job clears and writes
back every tile in its payload bound, so a 120x68 tile bound is 8160 tiles
of clear, while the quad is 5x5.  The checks below decode the words and
require the frame and job bounds to be the quad's rect, in pixels and in
tiles, not the frame.

The X/clear byte, the tile clear colour and the no-frame-shader bits are
reported rather than failed: the tiles a quad covers are cleared to the
target clear colour first, so up to 15 pixels of that colour survive around
the quad at tile granularity.

A textured quad (mode 10) prints `draw quad tex target ... src ...` and
`fbd texdraw tex=... samp=...`, with the texture, surface and sampler
descriptors.  Its fragment RSD carries word 2 (one sampler and one texture)
and word 15 (the compiler's VAR_TEX message preload), and `quadtest tex`
reports TL/TR/BL/BR, which must be the blit's red/blue/green/white.

    test_gpufs_fbd.py quad.log
    test_gpufs_fbd.py --self-test
"""
import re
import struct
import sys
import tempfile
from pathlib import Path

TILE = 16
FRAME_W, FRAME_H = 1920, 1080
FRAME_TILES = (FRAME_W // TILE, FRAME_H // TILE)   # 120 x 68

TARGET = re.compile(
    r"draw quad target (0x[0-9a-f]+) pa (0x[0-9a-f]+) stride (\d+) "
    r"rect (-?\d+),(-?\d+) (\d+)x(\d+)")
TEXTARGET = re.compile(
    r"draw quad tex target (0x[0-9a-f]+) pa (0x[0-9a-f]+) stride (\d+) "
    r"rect (-?\d+),(-?\d+) (\d+)x(\d+) src (0x[0-9a-f]+)"
    r"(?: tex (\d+),(\d+) (\d+)x(\d+))?")
SURFTARGET = re.compile(
    r"draw surf target (0x[0-9a-f]+) pa (0x[0-9a-f]+) stride (\d+) "
    r"rect (-?\d+),(-?\d+) (\d+)x(\d+) src (0x[0-9a-f]+)")
BOUND = re.compile(
    r"draw quad bound px (-?\d+),(-?\d+)\.\.(-?\d+),(-?\d+) "
    r"tiles (-?\d+),(-?\d+)\.\.(-?\d+),(-?\d+)")
WORDS = re.compile(r"(?:^|\s)([0-9]+)=(0x[0-9a-f]+)")


def words(line, name):
    """The k=value pairs on a '... fbd <name> ...' line, or None."""
    if f"fbd {name} " not in line:
        return None
    return {int(k): int(v, 16) for k, v in WORDS.findall(line)}


VERTDRAW = re.compile(
    r"fbd vertdraw 4=(0x[0-9a-f]+) 16=(0x[0-9a-f]+) 18=(0x[0-9a-f]+) "
    r"20=(0x[0-9a-f]+) 22=(0x[0-9a-f]+)")
FRAGDRAW = re.compile(
    r"fbd fragdraw 0=(0x[0-9a-f]+) 4=(0x[0-9a-f]+) 20=(0x[0-9a-f]+) "
    r"22=(0x[0-9a-f]+)")
ATTR = re.compile(r"fbd attrib ((?:0x[0-9a-f]+ ?){8,64})")
ATTRDESC = re.compile(
    r"fbd attrdesc abuf (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) "
    r"attr (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+)")
VARY = re.compile(r"fbd vary ((?:0x[0-9a-f]+ ?){4,24})")
MEM = re.compile(r"fbd mem pool=(0x[0-9a-f]+) heap=(0x[0-9a-f]+) "
                 r"var=(0x[0-9a-f]+)")
DMA = re.compile(r"fbd dma clean pool=(0x[0-9a-f]+) heap=(0x[0-9a-f]+) "
                 r"var=(0x[0-9a-f]+) pos=(0x[0-9a-f]+)"
                 r"(?: surface=(0x[0-9a-f]+)\+((?:0x[0-9a-f]+)|[0-9]+))?")
VARBASE = re.compile(r"fbd varbase drawbuf=(0x[0-9a-f]+) dbase=(0x[0-9a-f]+)")
FRAGRSD = re.compile(
    r"fbd fragrsd 0=(0x[0-9a-f]+)(?: 2=(0x[0-9a-f]+))? "
    r"3=(0x[0-9a-f]+) 4=(0x[0-9a-f]+) "
    r"blend (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+)"
    r"(?: 15=(0x[0-9a-f]+))?")
TEXDRAW = re.compile(
    r"fbd texdraw tex=(0x[0-9a-f]+) samp=(0x[0-9a-f]+)")
TEXDESC = re.compile(
    r"fbd texdesc tex ((?:0x[0-9a-f]+ ?){8}) "
    r"surf ((?:0x[0-9a-f]+ ?){4}) samp ((?:0x[0-9a-f]+ ?){8})")
TEXSMPL = re.compile(
    r"quadtest tex (-?\d+),(-?\d+) (\d+)x(\d+) -> TL (0x[0-9a-f]+) "
    r"TR (0x[0-9a-f]+) BL (0x[0-9a-f]+) BR (0x[0-9a-f]+) (ok|WRONG)")
SURFSMPL = re.compile(
    r"quadtest surf (\d+)x(\d+) -> TL (0x[0-9a-f]+) TR (0x[0-9a-f]+) "
    r"BL (0x[0-9a-f]+) BR (0x[0-9a-f]+) (ok|WRONG)")
DMAINVAL = re.compile(
    r"fbd dma inval surface=(0x[0-9a-f]+)\+((?:0x[0-9a-f]+)|[0-9]+)")
PRESENT = re.compile(
    r"present pa=(0x[0-9a-f]+) frame=(-?\d+)->(-?\d+) "
    r"sync=(ok|timeout) (ok|WRONG)")
QUADBLEND = re.compile(
    r"draw quad blend (alpha|opaque) src (0x[0-9a-f]+)"
    r"(?: dst (0x[0-9a-f]+))?")
BLENDSMPL = re.compile(
    r"quadtest blend (0x[0-9a-f]+) over (0x[0-9a-f]+) at (-?\d+),(-?\d+) "
    r"-> (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) expect (0x[0-9a-f]+) "
    r"(ok|WRONG)")

# The BLEND descriptor (v7.xml:590-599), packed with pan_pack from
# v7.xml:497-534 and 574-582.  The opaque one is the capture's; the alpha
# one is src_alpha/one_minus_src_alpha as pan_blend.c packs it
# (A=Dest, B=Src-Minus-Dest, C=Src-Alpha):
#   D + (S - D)*Sa = S*Sa + D*(1 - Sa).
# Word 0: load destination, enable.  Word 1: RGB and alpha functions and the
# 15 colour mask.  Word 2: fixed-function mode, 4 components, alpha-one
# store.  Word 3: conversion, R8G8B8A8 memory at F16 register format.
OPAQUE_BLEND = (0x200, 0xF0122122, 0x19, 0xED000)
ALPHA_BLEND = (0x201, 0xF0503503, 0x5A, 0xED000)
POSTT = re.compile(r"fbd posttiler (pos|var) ((?:0x[0-9a-f]+ ?){4,24})")
VARTAB = re.compile(
    r"fbd vartab gen=(0x[0-9a-f]+) pos=(0x[0-9a-f]+) v0=(0x[0-9a-f]+) "
    r"v1=(0x[0-9a-f]+) v2=(0x[0-9a-f]+) f0=(0x[0-9a-f]+)")
TCTX = re.compile(
    r"fbd tilerctx 0=(0x[0-9a-f]+) 1=(0x[0-9a-f]+) 2=(0x[0-9a-f]+) "
    r"3=(0x[0-9a-f]+) 6=(0x[0-9a-f]+) 7=(0x[0-9a-f]+)")
SHADERS = re.compile(
    r"fbd shaders vs (0x[0-9a-f]+)\+(\d+) sec (0x[0-9a-f]+) "
    r"frag (0x[0-9a-f]+)\+(\d+)")


def fbits(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


def f16(f):
    """An IEEE half, as the vertex shader's F2F16 stores a varying."""
    return struct.unpack("<H", struct.pack("<e", f))[0]


def parse(log):
    quads = []
    samples = []
    texsamples = []
    surfsamples = []
    for line in log.splitlines():
        m = BLENDSMPL.search(line)
        if m:
            samples.append({
                "src": int(m.group(1), 16), "dst": int(m.group(2), 16),
                "x": int(m.group(3)), "y": int(m.group(4)),
                "v": [int(m.group(k), 16) for k in (5, 6, 7)],
                "expect": int(m.group(8), 16), "verdict": m.group(9)})
            continue
        m = TEXSMPL.search(line)
        if m:
            texsamples.append({
                "rect": tuple(int(m.group(k)) for k in (1, 2, 3, 4)),
                "v": [int(m.group(k), 16) for k in (5, 6, 7, 8)],
                "verdict": m.group(9)})
            continue
        m = SURFSMPL.search(line)
        if m:
            surfsamples.append({
                "size": (int(m.group(1)), int(m.group(2))),
                "v": [int(m.group(k), 16) for k in (3, 4, 5, 6)],
                "verdict": m.group(7)})
            continue
        m = SURFTARGET.search(line)
        if m:
            va, pa, stride, x, y, w, h = (
                int(m.group(1), 16), int(m.group(2), 16), int(m.group(3)),
                int(m.group(4)), int(m.group(5)), int(m.group(6)),
                int(m.group(7)))
            quads.append({"va": va, "pa": pa, "stride": stride,
                          "rect": (x, y, w, h), "tex": True, "surf": True,
                          "src": int(m.group(8), 16),
                          "texrect": (0, 0, 64, 64)})
            continue
        m = TEXTARGET.search(line)
        if m:
            va, pa, stride, x, y, w, h, src = (
                int(m.group(1), 16), int(m.group(2), 16), int(m.group(3)),
                int(m.group(4)), int(m.group(5)), int(m.group(6)),
                int(m.group(7)), int(m.group(8), 16))
            # Logs from before the source-rectangle step name no rect and
            # mean the whole 64x64 texture.
            if m.group(9) is None:
                texrect = (0, 0, 64, 64)
            else:
                texrect = tuple(int(m.group(k)) for k in (9, 10, 11, 12))
            quads.append({"va": va, "pa": pa, "stride": stride,
                          "rect": (x, y, w, h), "tex": True, "src": src,
                          "texrect": texrect})
            continue
        m = TARGET.search(line)
        if m:
            va, pa, stride, x, y, w, h = (
                int(m.group(1), 16), int(m.group(2), 16), int(m.group(3)),
                int(m.group(4)), int(m.group(5)), int(m.group(6)),
                int(m.group(7)))
            quads.append({"va": va, "pa": pa, "stride": stride,
                          "rect": (x, y, w, h)})
            continue
        if not quads:
            continue
        m = QUADBLEND.search(line)
        if m:
            quads[-1]["blend"] = m.group(1)
            quads[-1]["bsrc"] = int(m.group(2), 16)
            if m.group(3) is not None:
                quads[-1]["bdst"] = int(m.group(3), 16)
            continue
        m = BOUND.search(line)
        if m:
            quads[-1]["bound"] = tuple(int(g) for g in m.groups())
            continue
        m = FRAGDRAW.search(line)
        if m:
            vals = [int(g, 16) for g in m.groups()]
            quads[-1]["fd0"] = vals
            quads[-1]["fd"] = {0: vals[0], 4: vals[1],
                               20: vals[2], 22: vals[3]}
            continue
        m = VERTDRAW.search(line)
        if m:
            quads[-1]["vd"] = [int(g, 16) for g in m.groups()]
            continue
        m = ATTR.search(line)
        if m:
            quads[-1]["attr"] = [int(w, 16) for w in m.group(1).split()]
            continue
        m = ATTRDESC.search(line)
        if m:
            quads[-1]["ad"] = [int(g, 16) for g in m.groups()]
            continue
        m = VARBASE.search(line)
        if m:
            quads[-1]["vb"] = [int(g, 16) for g in m.groups()]
            continue
        m = FRAGRSD.search(line)
        if m:
            g = m.groups()
            quads[-1]["fr"] = {
                "0": int(g[0], 16),
                "2": int(g[1], 16) if g[1] is not None else None,
                "3": int(g[2], 16), "4": int(g[3], 16),
                "blend": [int(v, 16) for v in g[4:8]],
                "15": int(g[8], 16) if g[8] is not None else None}
            continue
        m = POSTT.search(line)
        if m:
            quads[-1].setdefault("pt", {})[m.group(1)] = [
                int(w, 16) for w in m.group(2).split()]
            continue
        m = VARTAB.search(line)
        if m:
            quads[-1]["vt"] = [int(g, 16) for g in m.groups()]
            continue
        m = TCTX.search(line)
        if m:
            quads[-1]["tctx"] = [int(g, 16) for g in m.groups()]
            continue
        m = MEM.search(line)
        if m:
            quads[-1]["mem"] = [int(g, 16) for g in m.groups()]
            continue
        m = DMA.search(line)
        if m:
            # The surface length is printed with %llud (decimal); accept
            # both forms so the fixture and a real log decode alike.
            vals = []
            for k, g in enumerate(m.groups()):
                if g is None:
                    vals.append(None)
                elif k == 5:
                    vals.append(int(g, 0))
                else:
                    vals.append(int(g, 16))
            quads[-1]["dma"] = vals
            continue
        m = DMAINVAL.search(line)
        if m:
            quads[-1]["dmainval"] = (int(m.group(1), 16),
                                     int(m.group(2), 0))
            continue
        m = PRESENT.search(line)
        if m:
            quads[-1]["present"] = {
                "pa": int(m.group(1), 16),
                "before": int(m.group(2)), "after": int(m.group(3)),
                "sync": m.group(4), "verdict": m.group(5)}
            continue
        m = VARY.search(line)
        if m:
            quads[-1]["vary"] = [int(w, 16) for w in m.group(1).split()]
            continue
        m = TEXDRAW.search(line)
        if m:
            quads[-1]["texdraw"] = (int(m.group(1), 16),
                                    int(m.group(2), 16))
            continue
        m = TEXDESC.search(line)
        if m:
            quads[-1]["texdesc"] = [
                [int(w, 16) for w in m.group(k).split()] for k in (1, 2, 3)]
            continue
        m = SHADERS.search(line)
        if m:
            quads[-1]["sh"] = {
                "vs": int(m.group(1), 16), "vsize": int(m.group(2)),
                "sec": int(m.group(3), 16), "frag": int(m.group(4), 16),
                "fsize": int(m.group(5))}
            continue
        for name, key in (("params", "params"), ("rt", "rt"),
                          ("fragjob", "job"), ("ivj", "ivj"),
                          ("vsrsd", "vs"), ("fragdraw", "fd"),
                          ("shaders", "sh")):
            w = words(line, name)
            if w is not None:
                quads[-1][key] = w
    return quads, samples, texsamples, surfsamples


def check(q, i):
    fails, notes = [], []
    va, stride = q["va"], q["stride"]
    x, y, w, h = q["rect"]
    x1, y1 = x + w - 1, y + h - 1
    tx, ty = x // TILE, y // TILE
    mx, my = x1 // TILE, y1 // TILE
    tw, th = mx - tx + 1, my - ty + 1

    def bad(msg):
        fails.append(f"quad {i}: {msg}")

    p = q.get("params", {})
    rt = q.get("rt", {})
    jp = q.get("job", {})
    if not p or not rt or not jp:
        bad("missing fbd params/rt/fragjob lines")
        return fails, notes
    b = q.get("bound")
    if b is None:
        bad("missing bound line")
        return fails, notes

    # Framebuffer parameters: size, and the bound in pixels.  An
    # off-screen draw's framebuffer is the surface, not the scanout.
    if q.get("surf"):
        want = (w - 1) | ((h - 1) << 16)
        if p.get(8, 0) != want:
            bad(f"surface fbd size {p.get(8, 0):#x} is not {w}x{h}")
    elif (p.get(8, 0) & 0xFFFF) + 1 != FRAME_W or (p.get(8, 0) >> 16) + 1 != FRAME_H:
        bad(f"fbd size {p.get(8, 0):#x} is not {FRAME_W}x{FRAME_H}")
    if p.get(9) != (x | (y << 16)) or p.get(10) != (x1 | (y1 << 16)):
        bad(f"fbd bound {p.get(9, 0):#x}..{p.get(10, 0):#x} != "
            f"rect {x},{y}..{x1},{y1}")
    pre = p.get(0, 0) & 7
    if pre != 0:
        notes.append(f"quad {i}: pre_frame {pre} is not Never")
    if p.get(0, 0) & 0xFFFF != 0:
        notes.append(f"quad {i}: fbd word 0 {p.get(0, 0):#x} is not zero")

    # Render target: base, stride, write enable, internal format, clear.
    if (rt.get(8, 0) | (rt.get(9, 0) << 32)) != va:
        bad(f"rt base {rt.get(9, 0):#x}{rt.get(8, 0):08x} != target {va:#x}")
    if rt.get(10) != stride:
        bad(f"rt stride {rt.get(10, 0)} != {stride}")
    if q.get("surf") and stride != w * 4:
        bad(f"surface stride {stride} is not {w * 4}")
    if not rt.get(1, 0) & 1:
        bad("render target write enable is clear")
    if (rt.get(0, 0) >> 26) & 0x3F != 1:
        bad(f"rt internal format {(rt.get(0, 0) >> 26) & 0x3F} is not 1 "
            "(R8G8B8A8)")
    clear = [rt.get(k, 0) for k in (12, 13, 14, 15)]
    if len(set(clear)) != 1:
        bad(f"rt clear colour words differ: {clear}")
    # Mode 9 clears to black and the shader writes the quad colour, so a
    # shaded pixel differs from the clear.  A blended quad instead starts
    # from the destination it blends over, which the draw names and sets as
    # the per-draw clear (the tilebuffer's initial contents): the shader
    # writes src*Sa and the tile supplies dst*(1-Sa).
    if q.get("blend") == "alpha":
        dst = q.get("bdst")
        if dst is None:
            bad("alpha-blended quad does not print its destination")
        elif (clear[0] & 0xFFFFFF) != (dst & 0xFFFFFF):
            bad(f"rt clear {clear[0]:#010x} is not the blend destination "
                f"{dst:#010x}")
    elif (clear[0] & 0xFFFFFF) != 0:
        bad(f"rt clear {clear[0]:#010x} is not black")
    notes.append(f"quad {i}: tile clear colour {clear[0]:#010x}")

    # Fragment job payload: the tile bound is the quad's tiles.
    if jp.get(0) != (tx | (ty << 16)) or jp.get(1) != (mx | (my << 16)):
        bad(f"job tile bound {jp.get(0, 0):#x}..{jp.get(1, 0):#x} != "
            f"tiles {tx},{ty}..{mx},{my}")
    if jp.get(2, 0) & ~0xFFF != 0xA009000:
        bad(f"job framebuffer {jp.get(2, 0):#x} is not the FBD at 0xa009000")
    if q.get("surf") and (w, h) == (FRAME_W, FRAME_H):
        pass	# a presented surface is the whole display
    elif (tw, th) == FRAME_TILES:
        bad("job bound is the whole frame")
    elif tw * th > 256 or tw > 16 or th > 16:
        bad(f"job bound {tw}x{th} tiles is much more than the quad")

    # The printed bound line must agree with the decoded words.
    if b != (x, y, x1, y1, tx, ty, mx, my):
        bad(f"bound line {b} != rect {x},{y},{x1},{y1} tiles "
            f"{tx},{ty},{mx},{my}")

    # The tiler job must shade every vertex of the quad: Invocations and
    # Index count are both stored minus one (six vertices = 5), and the
    # header is a 64-bit INDEXED_VERTEX (type 10).  Leaving Invocations at
    # the captured triangle's 2 shades three vertices against six indices;
    # the polygon list then refers to positions that were never written.
    iv = q.get("ivj", {})
    if not iv:
        bad("missing fbd ivj line")
        return fails, notes
    if (iv.get(4, 0) & 1) != 1 or ((iv.get(4, 0) >> 1) & 0xF) != 10:
        bad(f"ivj header {iv.get(4, 0):#x} is not 64-bit INDEXED_VERTEX")
    nvert = iv.get(8, 0) + 1
    nindex = iv.get(13, 0) + 1
    if nvert != 6 or nindex != 6:
        bad(f"ivj shades {nvert} vertices for {nindex} indices, not 6/6")
    if iv.get(0x12) != 0xA0094C0:
        bad(f"ivj tiler context {iv.get(0x12, 0):#x} != 0xa0094c0")
    if iv.get(9) != 0x28000000 or (iv.get(10, 0) & 0x7FF) != 0x0008:
        bad(f"ivj shifts/primitive {iv.get(9, 0):#x}/{iv.get(10, 0):#x} "
            "changed")
    if not (iv.get(10, 0) & (1 << 18)):
        bad(f"ivj primitive {iv.get(10, 0):#x} does not enable the "
            "IDVS secondary shader (bit 18, v7.xml:642)")
    notes.append(f"quad {i}: ivj {nvert} vertices, {nindex} indices")

    # The vertex RSD carries the primary and the IDVS secondary (varying)
    # shader addresses.  gpucc writes both as 0xdeadb0xx placeholders and
    # gpufs must rebase both: an unpatched secondary makes the fragment
    # job's varying pass jump to 0xdeadb090 and never complete.
    vs = q.get("vs", {})
    if not vs:
        bad("missing fbd vsrsd line")
        return fails, notes
    if vs.get(0) != 0xA003000:
        bad(f"vertex shader {vs.get(0, 0):#x} is not 0xa003000")
    if vs.get(3) != 0x00030002:
        bad(f"vertex RSD counts {vs.get(3, 0):#x} are not 2 attrs / 3 varyings")
    if vs.get(0x0D) != 0x00006000:
        bad(f"secondary preload {vs.get(0x0D, 0):#x} is not 0x6000")
    sec = vs.get(0x0E, 0)
    if (sec & 0xFFFFF000) == 0xDEADB000 or sec == 0:
        bad(f"secondary shader {sec:#x} is the dead placeholder")
    elif sec != 0xA003090:
        bad(f"secondary shader {sec:#x} is not the primary + 0x90")
    if vs.get(0x0F) != 0:
        bad(f"secondary shader high word {vs.get(0x0F, 0):#x} is not 0")
    notes.append(f"quad {i}: vs 0x{vs.get(0, 0):x} secondary 0x{sec:x}")

    # The fragment draw carries the tables for the varying it reads.  Both
    # were zero, so the fragment preloaded its varying from descriptor
    # address 0: AS0 0x1002c2 = translation fault 2, read, shader core.
    fd = q.get("fd", {})
    if not fd:
        bad("missing fbd fragdraw line")
        return fails, notes
    if fd.get(4) != 0xD000000:
        bad(f"tiler position {fd.get(4, 0):#x} is not 0xd000000 (PosVa, "
            "panvk_vX_cmd_draw.c:1006)")
    fd0 = q.get("fd0")
    if fd0 is not None:
        if fd0[0] & ((1 << 6) | (1 << 7)):
            bad(f"frag draw word 0 {fd0[0]:#x} still culls")
        if ((fd0[0] >> 24) & 0xFF) != 1:
            bad(f"frag draw word 0 {fd0[0]:#x} does not say 2 primitives "
                "(Instance Primitive Size stored 1)")
    if fd.get(20) != 0xA0092A0:
        bad(f"frag varying buffers {fd.get(20, 0):#x} is not 0xa0092a0")
    if fd.get(22) != 0xA002080:
        bad(f"frag varyings {fd.get(22, 0):#x} is not 0xa002080")
    notes.append(f"quad {i}: frag varbufs 0x{fd.get(20, 0):x} "
                 f"varyings 0x{fd.get(22, 0):x}")

    # The fragment binary used to be copied to 0xa003100, inside the
    # 304-byte vertex binary at 0xa003000, overwriting the tail of the
    # IDVS secondary at 0xa003090.  The shader ranges must not overlap.
    sh = q.get("sh", {})
    if not sh:
        bad("missing fbd shaders line")
        return fails, notes
    vs, vsize = sh.get("vs", 0), sh.get("vsize", 0)
    sec, frag, fsize = sh.get("sec", 0), sh.get("frag", 0), sh.get("fsize", 0)
    if vs != 0xA003000 or vsize == 0:
        bad(f"vertex binary {vs:#x}+{vsize} is not 0xa003000")
    if sec != 0xA003090:
        bad(f"secondary shader {sec:#x} is not 0xa003090")
    if frag != 0xA003200:
        bad(f"fragment binary {frag:#x} is not 0xa003200")
    if sec + (vsize - (sec - vs)) > frag:
        bad(f"secondary {sec:#x}+{vsize - (sec - vs)} overlaps the "
            f"fragment binary at {frag:#x}")
    if frag < vs + vsize:
        bad(f"fragment binary {frag:#x} overlaps the vertex binary "
            f"{vs:#x}+{vsize}")
    if frag + fsize > 0xA01A000:
        bad(f"fragment binary {frag:#x}+{fsize} leaves the mapped pool")
    notes.append(f"quad {i}: shaders vs {vs:#x}+{vsize} sec {sec:#x} "
                 f"frag {frag:#x}+{fsize}")

    # The tiler's vertex draw must fetch from the quad's tables, and the
    # first vertex must be the quad corner in NDC (quadverts wrote it).
    vd = q.get("vd")
    if vd is None:
        bad("missing fbd vertdraw line")
        return fails, notes
    if vd != [0, 0xA009140, 0xA009160, 0xA0092A0, 0xA002040]:
        bad(f"vertex draw {[hex(v) for v in vd]} is not the quad's tables")
    at = q.get("attr")
    if at is None:
        bad("missing fbd attrib line")
    else:
        # quadverts puts the corners at (quadx+quadw)/W, not the
        # inclusive rect edge the scissor uses.
        x1v, y1v = x + w, y + h
        verts = [(x, y), (x1v, y), (x, y1v),
                 (x1v, y), (x1v, y1v), (x, y1v)]
        for k, (vx, vy) in enumerate(verts):
            if len(at) < (k + 1) * 8:
                bad(f"attribute data has no vertex {k}")
                break
            p0 = at[k * 8:(k + 1) * 8]
            fx, fy = struct.unpack("<ff", struct.pack("<II", p0[0], p0[1]))
            wx = 2.0 * vx / FRAME_W - 1.0
            wy = 2.0 * vy / FRAME_H - 1.0
            if abs(fx - wx) > 1e-5 or abs(fy - wy) > 1e-5:
                bad(f"vertex {k} is ({fx:.5f},{fy:.5f}), not "
                    f"({wx:.5f},{wy:.5f})")
            if p0[2] != 0 or p0[3] != 0x3F800000:
                bad(f"vertex {k} z/w {p0[2]:#x}/{p0[3]:#x} is not 0/1")
            if q.get("tex"):
                u0, v0, uw, vh = q["texrect"]
                eu = (u0 + (vx - x) / w * uw) / 64.0
                ev = (v0 + (vy - y) / h * vh) / 64.0
                au, av = struct.unpack("<ff", struct.pack("<II", p0[4], p0[5]))
                if (abs(au - eu) > 1e-6 or abs(av - ev) > 1e-6
                        or p0[6] != 0 or p0[7] != 0x3F800000):
                    bad(f"vertex {k} uv ({au:.6f},{av:.6f}) is not "
                        f"({eu:.6f},{ev:.6f}) 0 1")
    ad = q.get("ad")
    if ad is not None:
        if ad[0] != 0xA008001 or ad[1] != 0x20 or ad[2] != 0xC0:
            bad(f"attribute buffer {[hex(v) for v in ad[:3]]} is not "
                "0xa008001/32/192")
        if ad[3] != 0x2FC00000 or ad[5] != 0x2FC00000 or ad[6] != 0x10:
            bad(f"attribute descriptors {[hex(v) for v in ad[3:]]} are not "
                "RGBA32F at 0 and 16")
    # The pool, tiler heap and varying buffer are separate DMA chunks.  The
    # varying buffer used to live at pool+0x19000, inside the descriptor
    # pool, while panvk allocates PANVK_VARY_BUF_POSITION/GENERAL on their
    # own (panvk_vX_cmd_draw.c:440-492).
    mem = q.get("mem")
    dma = q.get("dma")
    if dma is not None:
        # The draw cleans the CPU-written chunks before the device reads
        # them.  Cached chunks (drvdma allocates cached) otherwise let a
        # dirty line be written back over the GPU's IDVS output after the
        # job, which is what run 21's zeroed position/varying buffers were.
        if mem is None:
            bad("dma-clean line without an fbd mem line")
        elif dma[:3] != mem:
            bad(f"dma-clean chunks {[hex(v) for v in dma[:3]]} do not "
                f"match the pool/heap/var {[hex(v) for v in mem]}")
        if dma[3] == 0 or dma[3] == dma[2]:
            bad(f"dma-clean position chunk {dma[3]:#x} is not its own chunk")
        if q.get("surf"):
            if dma[4] is None:
                bad("dma-clean line does not name the surface")
            elif (dma[4], dma[5]) != (q["pa"], w * h * 4):
                bad(f"surface clean {dma[4]:#x}+{dma[5]:#x} is not the "
                    f"surface {q['pa']:#x}+{w*h*4:#x}")
        elif dma[4] is not None:
            bad("surface clean named on a scanout draw")
        notes.append(f"quad {i}: dma clean pool/heap/var/pos "
                     f"{[hex(v) for v in dma[:4]]}")
        if q.get("surf"):
            if q.get("dmainval") != (q["pa"], w * h * 4):
                bad(f"surface invalidate {q.get('dmainval')} is not "
                    f"{q['pa']:#x}+{w*h*4:#x}")
        pr = q.get("present")
        if pr is not None:
            if (w, h) != (FRAME_W, FRAME_H):
                bad(f"presented surface is {w}x{h}, not the display")
            if pr["pa"] != q["pa"]:
                bad(f"presented pa {pr['pa']:#x} is not the surface "
                    f"{q['pa']:#x}")
            if pr["sync"] != "ok":
                bad(f"display handoff did not see the frame sync "
                    f"({pr['sync']})")
            if pr["after"] <= pr["before"]:
                bad(f"display frame did not advance "
                    f"({pr['before']}->{pr['after']})")
            if pr["verdict"] != "ok":
                bad(f"display handoff reported {pr['verdict']}")
    if mem is None:
        bad("missing fbd mem line")
    else:
        pool, heap, var = mem
        ranges = [("pool", pool, 0x40000), ("heap", heap, 0x400000),
                  ("var", var, 0x1000)]
        for a in range(len(ranges)):
            for b in range(a + 1, len(ranges)):
                na, sa, la = ranges[a]
                nb_, sb, lb = ranges[b]
                if sa < sb + lb and sb < sa + la:
                    bad(f"{na} {sa:#x}+{la:#x} overlaps {nb_} {sb:#x}+{lb:#x}")
        notes.append(f"quad {i}: mem pool {pool:#x} heap {heap:#x} var {var:#x}")

    # Tiler context offsets (v7.xml:1306-1316): Polygon List word 0/1,
    # Hierarchy Mask word 2, FB size word 3, Heap descriptor word 6/7.
    vb = q.get("vb")
    if vb is None:
        bad("missing fbd varbase line")
    elif vb[0] != vb[1]:
        bad(f"varbase drawbuf {vb[0]:#x} != dbase {vb[1]:#x}: the vartab "
            "dump read a different pool")
    fr = q.get("fr")
    if fr is not None:
        if fr["0"] != 0xA003200:
            bad(f"frag RSD shader {fr['0']:#x} is not 0xa003200")
        if (fr["3"] & 0xFFFF) != 0 or ((fr["3"] >> 16) & 0xFFFF) != 1:
            bad(f"frag RSD counts {fr['3']:#x} are not 0 attributes / 1 varying")
        bl = tuple(fr["blend"])
        mode = q.get("blend", "opaque")
        if mode == "alpha":
            if bl != ALPHA_BLEND:
                bad(f"blend {[hex(v) for v in bl]} is not the "
                    f"src-alpha descriptor {[hex(v) for v in ALPHA_BLEND]}")
            if not bl[0] & 1:
                bad(f"blend {bl[0]:#x} does not load the destination")
            if (bl[1] >> 28) & 0xF != 0xF:
                bad(f"blend equation {bl[1]:#x} does not write all four "
                    "channels")
        else:
            if bl != OPAQUE_BLEND:
                bad(f"blend {[hex(v) for v in bl]} is not the opaque "
                    f"descriptor {[hex(v) for v in OPAQUE_BLEND]}")
        notes.append(f"quad {i}: blend {mode} "
                     f"{[hex(v) for v in bl]}")
        if q.get("tex"):
            # The textured fragment reads no varying in the shader: the
            # compiler folded the fetch into a VAR_TEX message preload.
            # Word 2 is the sampler/texture count the draw's pointers
            # feed, 0x00010001 for one of each; word 15 is the preload
            # (VAR_TEX, varying 0, texture 0, zero LOD, F32).
            if fr.get("2") != 0x00010001:
                bad(f"frag RSD word 2 {fr.get('2')} is not 0x10001 "
                    "(one sampler, one texture)")
            if fr.get("15") != 0x8002:
                bad(f"frag RSD preload {fr.get('15')} is not 0x8002 "
                    "(VAR_TEX varying 0 texture 0, zero LOD, F32)")
            notes.append(f"quad {i}: tex preload {fr.get('15')}")
    pt = q.get("pt", {})
    if "pos" in pt:
        x1q, y1q = x + w, y + h
        verts = [(x, y), (x1q, y), (x, y1q),
                 (x1q, y), (x1q, y1q), (x, y1q)]
        want = []
        for vx, vy in verts:
            want += [fbits(float(vx)), fbits(float(vy)),
                     fbits(0.5), fbits(1.0)]
        if pt["pos"][:24] != want:
            bad(f"post-tiler position {[hex(v) for v in pt['pos'][:24]]} "
                f"is not the six vertices {[hex(v) for v in want]}")
    vt = q.get("vt")
    if vt is None:
        bad("missing fbd vartab line")
    else:
        want = [0x0C000001, 0x0D000001, 0x2FC00001, 0x17C39C00,
                0x37C00000, 0x37C00000]
        if vt != want:
            bad(f"varying tables {[hex(v) for v in vt]} are not "
                f"{[hex(v) for v in want]} "
                "(general/position buffers, position/hole/colour descriptors)")

    tc = q.get("tctx")
    if tc is None:
        bad("missing fbd tilerctx line")
    else:
        if tc[0] != 0 or tc[1] != 0:
            bad(f"tiler ctx polygon list {tc[0]:#x}/{tc[1]:#x} is not 0 "
                "(the tiler writes it; word 1 is not the mask)")
        mask = tc[2] & 0x1FFF
        if mask == 0 or not (mask & 0x80):
            bad(f"tiler ctx mask {mask:#x} does not enable the 2048px level")
        if q.get("surf"):
            if tc[3] != ((w - 1) | ((h - 1) << 16)):
                bad(f"surface tiler ctx fb {tc[3]:#x} is not {w}x{h}")
        elif tc[3] != 0x0437077F:
            bad(f"tiler ctx fb {tc[3]:#x} is not 1920x1080")
        if tc[4] != 0xA009480 or tc[5] != 0:
            bad(f"tiler ctx heap {tc[4]:#x}/{tc[5]:#x} is not 0xa009480")
        notes.append(f"quad {i}: tiler ctx mask {mask:#x}")

    if q.get("tex"):
        # The second attribute is (u, v, 0, 1); the fragment descriptor
        # is the same RGBA16F varying, so the buffer holds
        # [u | v<<16, 0 | 1<<16] per vertex.  The UVs come from the draw's
        # source-texel rectangle, not just the full 0..1 box.
        u0, v0, uw, vh = q["texrect"]
        verts = [(x, y), (x + w, y), (x, y + h),
                 (x + w, y), (x + w, y + h), (x, y + h)]
        vw = []
        for vx, vy in verts:
            u = f16(((u0 + (vx - x) / w * uw) / 64.0))
            v = f16(((v0 + (vy - y) / h * vh) / 64.0))
            vw += [u | (v << 16), f16(1.0) << 16]
        vr = q.get("vary")
        if vr is not None:
            if vr[:12] != vw:
                bad(f"textured varying {[hex(v) for v in vr[:6]]} is not "
                    f"the UVs {[hex(v) for v in vw[:6]]}")
            else:
                notes.append(f"quad {i}: varying is the quad UVs")
        # The texture, its surface and the sampler, as the blit packed
        # them; only the surface pointer and the texture's surfaces
        # field change at submit time.
        td = q.get("texdesc")
        if td is None:
            bad("missing fbd texdesc line")
        else:
            t, sf, sm = td
            wantt = [0x2EC00022, 0x003F003F, 0x00002688, 0x00000000]
            if t[:4] != wantt:
                bad(f"texture descriptor {[hex(v) for v in t[:4]]} is not "
                    f"{[hex(v) for v in wantt]} (2D RGBA8 linear 64x64)")
            if t[4] != 0xA004000 or t[5] != 0:
                bad(f"texture surfaces {t[5]:#x}{t[4]:08x} is not the "
                    "surface descriptor at 0xa004000")
            if t[6] != 0 or t[7] != 0:
                bad(f"texture array/depth {[hex(v) for v in t[6:]]} is not "
                    "1/1")
            if sf[0] != q.get("src") or sf[1] != 0:
                bad(f"surface pointer {sf[1]:#x}{sf[0]:08x} is not the "
                    f"source {q.get('src'):#x}")
            if sf[2] != 256 or sf[3] != 16384:
                bad(f"surface strides {[hex(v) for v in sf[2:]]} are not "
                    "256/16384")
            wants = [0x5EA99901, 0x1FFF0000, 0, 0, 0, 0, 0, 0]
            if sm != wants:
                bad(f"sampler {[hex(v) for v in sm]} is not "
                    f"{[hex(v) for v in wants]} (clamp, nearest, LOD 0)")
            notes.append(f"quad {i}: texture 64x64 RGBA8 linear, "
                         f"surface {sf[0]:#x}")
        tw = q.get("texdraw")
        if tw != (0xA004100, 0xA004200):
            bad(f"fragment texture/sampler {tw} is not "
                "(0xa004100, 0xa004200)")
    else:
        qcol = q.get("bsrc")
        if qcol is None:
            qcol = [0x00FF0000, 0x0000FF00, 0x000000FF, 0x00FFFFFF][i % 4]
        # quadverts' attribute colour is (c & 0xff, c>>8, c>>16, c>>24) =
        # (B, G, R, A); the fp16 varying words are [B | G<<16, R | A<<16].
        r = (qcol >> 16) & 0xFF
        g = (qcol >> 8) & 0xFF
        b = qcol & 0xFF
        a = (qcol >> 24) & 0xFF
        vw0 = f16(b / 255.0) | (f16(g / 255.0) << 16)
        vw1 = f16(r / 255.0) | (f16(a / 255.0) << 16)
        vr = q.get("vary")
        if vr is not None:
            want = [vw0, vw1] * 6
            if vr[:12] != want:
                bad(f"varying buffer {[hex(x) for x in vr[:4]]} is not the "
                    f"fp16 quad colour {[hex(x) for x in want]} "
                    "(position data would be 0x...4328)")
            else:
                notes.append(f"quad {i}: varying is the quad colour "
                             f"{[hex(x) for x in want]}")

    notes.append(f"quad {i}: va {va:#x} pa {q['pa']:#x} stride {stride} "
                 f"rect {x},{y} {w}x{h} bound {tw}x{th} tiles")
    return fails, notes


def check_blend(samples, quads):
    """The blended quad's readback: src*Sa + dst*(1-Sa), per channel.

    quadtest samples three points of the blended quad and prints them.  The
    arithmetic is done in integers the same way the hardware's 8-bit
    conversion rounds, and the samples are allowed two counts of rounding
    either way (the varying carries alpha as fp16).
    """
    fails, notes = [], []
    alpha = [q for q in quads if q.get("blend") == "alpha"]
    if len(alpha) != len(samples):
        fails.append(f"{len(alpha)} alpha-blended quad(s) but "
                     f"{len(samples)} blend sample line(s)")
    for s in samples:
        src, dst = s["src"], s["dst"]
        sa = (src >> 24) & 0xFF
        want = 0
        for sh in (16, 8, 0):
            sc = (src >> sh) & 0xFF
            dc = (dst >> sh) & 0xFF
            want |= ((sc * sa + dc * (255 - sa) + 127) // 255) << sh
        if want & 0xFFFFFF != s["expect"] & 0xFFFFFF:
            fails.append(f"blend expect {s['expect']:#08x} is not "
                         f"{want:#08x} for src {src:#010x} over "
                         f"{dst:#010x}")
        for v in s["v"]:
            for sh in (16, 8, 0):
                if abs(((v >> sh) & 0xFF) -
                       ((want >> sh) & 0xFF)) > 2:
                    fails.append(f"blend sample {v:#010x} is not "
                                 f"{want:#08x}")
                    break
            if (v & 0xFFFFFF) in (src & 0xFFFFFF, dst & 0xFFFFFF):
                fails.append(f"blend sample {v:#010x} is the source or "
                             "the destination, not a blend of them")
        if s["verdict"] != "ok":
            fails.append(f"blend sample {s['src']:#010x} over "
                         f"{s['dst']:#010x} reported {s['verdict']}")
        for q in alpha:
            x, y, w, h = q["rect"]
            if not (x <= s["x"] < x + w and y <= s["y"] < y + h):
                fails.append(f"blend sample at {s['x']},{s['y']} is outside "
                             f"the blended quad {x},{y} {w}x{h}")
            if q.get("bsrc") != src or q.get("bdst") != dst:
                fails.append(f"blend sample {src:#010x}/{dst:#010x} does "
                             "not match the draw's")
        notes.append(f"blend {src:#010x} over {dst:#010x} -> "
                     f"{want:#08x} (samples "
                     f"{', '.join(f'{v:#08x}' for v in s['v'])})")
    return fails, notes


def check_tex(samples, quads):
    """The textured quad's quadrant readback.

    The quad maps the blit's 64x64 four-quadrant source 0..1 across its
    rect, so the same edges the blit has always shown must appear inside
    it: TL red, TR blue, BL green, BR white.  A flipped v or a sampler
    index off by one swaps or repeats them.
    """
    fails, notes = [], []
    texq = [q for q in quads if q.get("tex") and not q.get("surf")]
    if len(texq) != len(samples):
        fails.append(f"{len(texq)} textured quad(s) but {len(samples)} "
                     "texture sample line(s)")
    names = ("TL", "TR", "BL", "BR")
    for s in samples:
        quads_here = [q for q in texq if q["rect"] == s["rect"]]
        if not quads_here:
            fails.append(f"texture sample rect {s['rect']} is not a "
                         "textured quad")
            continue
        u0, v0, uw, vh = quads_here[0]["texrect"]
        # The four destination quarters sample the source rectangle at
        # its own quarters; the nearest texel is floor(u * 64) clamped to
        # the 64x64 texture.  The source is the blit's four quadrants:
        # x < 32 and y < 32 red, y < 32 blue, y >= 32 green/white.
        want = []
        for fx, fy in ((0.25, 0.25), (0.75, 0.25),
                       (0.25, 0.75), (0.75, 0.75)):
            tx = min(63, max(0, int(u0 + fx * uw)))
            ty = min(63, max(0, int(v0 + fy * vh)))
            if ty < 32:
                want.append(0x00FF0000 if tx < 32 else 0x000000FF)
            else:
                want.append(0x0000FF00 if tx < 32 else 0x00FFFFFF)
        for name, v, wv in zip(names, s["v"], want):
            if (v & 0xFFFFFF) != wv:
                fails.append(f"texture {name} {v:#010x} is not {wv:#08x} "
                             f"for source rect {u0},{v0} {uw}x{vh}")
        if s["verdict"] != "ok":
            fails.append(f"texture sample {s['rect']} reported "
                         f"{s['verdict']}")
        notes.append(f"tex quad {s['rect'][0]},{s['rect'][1]} "
                     f"{s['rect'][2]}x{s['rect'][3]} src {u0},{v0} "
                     f"{uw}x{vh}: "
                     + ", ".join(f"{n} {v:#08x}"
                                 for n, v in zip(names, s["v"])))
    return fails, notes


def check_surf(samples, quads):
    """The off-screen surface readback.

    The surface is the whole draw rect, so its four quarter centres sample
    the same source quadrants the scanout textured quad shows: red, blue,
    green, white.
    """
    fails, notes = [], []
    surfq = [q for q in quads if q.get("surf")]
    if len(surfq) != len(samples):
        fails.append(f"{len(surfq)} surface draw(s) but {len(samples)} "
                     "surface sample line(s)")
    want = [0x00FF0000, 0x000000FF, 0x0000FF00, 0x00FFFFFF]
    names = ("TL", "TR", "BL", "BR")
    for s in samples:
        match = [q for q in surfq
                 if q["rect"][:2] == (0, 0) and q["rect"][2:] == s["size"]]
        if not match:
            fails.append(f"surface sample {s['size']} is not a surface draw")
        for name, v, wv in zip(names, s["v"], want):
            if (v & 0xFFFFFF) != wv:
                fails.append(f"surface {name} {v:#010x} is not {wv:#08x}")
        if s["verdict"] != "ok":
            fails.append(f"surface sample {s['size']} reported "
                         f"{s['verdict']}")
        notes.append(f"surface {s['size'][0]}x{s['size'][1]}: "
                     + ", ".join(f"{n} {v:#08x}"
                                 for n, v in zip(names, s["v"])))
    return fails, notes


def run(log, expect_pass=True):
    quads, samples, texsamples, surfsamples = parse(log)
    if not quads:
        print("FAIL: no quad target lines")
        return False
    fails, notes = [], []
    for i, q in enumerate(quads):
        f, n = check(q, i)
        fails += f
        notes += n
    f, n = check_blend(samples, quads)
    fails += f
    notes += n
    f, n = check_tex(texsamples, quads)
    fails += f
    notes += n
    f, n = check_surf(surfsamples, quads)
    fails += f
    notes += n
    for n in notes:
        print(n)
    for f in fails:
        print(("FAIL " if expect_pass else "expected: ") + f)
    ok = bool(not fails) == expect_pass
    print(("PASS" if ok else "FAIL") +
          f": {len(quads)} quad(s), {len(fails)} problem(s)" +
          ("" if expect_pass else " (rejection expected)"))
    return ok


def tex_quad(x, y, w, srcx=0, srcy=0, srcw=64, srch=64):
    """One textured quad: dest rect, source texel rect, its words."""
    x1, y1 = x + w - 1, y + w - 1
    tx, ty = x // TILE, y // TILE
    mx, my = x1 // TILE, y1 // TILE
    px0, px1 = x | (y << 16), x1 | (y1 << 16)
    t0, t1 = tx | (ty << 16), mx | (my << 16)
    verts = [(x, y), (x + w, y), (x, y + w),
             (x + w, y), (x + w, y + w), (x, y + w)]
    fbits = lambda f: struct.unpack("<I", struct.pack("<f", f))[0]
    one = 0x3F800000
    attr = []
    uv = []
    pos = []
    for vx, vy in verts:
        u = (srcx + (vx - x) / w * srcw) / 64.0
        v = (srcy + (vy - y) / w * srch) / 64.0
        attr += [fbits(2.0 * vx / FRAME_W - 1.0),
                 fbits(2.0 * vy / FRAME_H - 1.0), 0, one,
                 fbits(u), fbits(v), 0, one]
        uv += [f16(u) | (f16(v) << 16), f16(1.0) << 16]
        pos += [fbits(float(vx)), fbits(float(vy)),
                fbits(0.5), fbits(1.0)]
    col = []
    for fx, fy in ((0.25, 0.25), (0.75, 0.25),
                   (0.25, 0.75), (0.75, 0.75)):
        txel = min(63, max(0, int(srcx + fx * srcw)))
        tyel = min(63, max(0, int(srcy + fy * srch)))
        if tyel < 32:
            col.append(0xFF0000 if txel < 32 else 0x0000FF)
        else:
            col.append(0x00FF00 if txel < 32 else 0xFFFFFF)
    return [
        f"gpufs: draw quad tex target 0x20000000 pa 0x49400000 stride 7680 "
        f"rect {x},{y} {w}x{w} src 0xb000000 "
        f"tex {srcx},{srcy} {srcw}x{srch}",
        "gpufs: draw quad tex blend opaque",
        f"gpufs: draw quad bound px {x},{y}..{x1},{y1} "
        f"tiles {tx},{ty}..{mx},{my}",
        f"gpufs: fbd params 0=0x0 4=0xa000000 8=0x437077f 9=0x{px0:x} "
        f"10=0x{px1:x} 11=0x1001080 12=0x10000",
        "gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0x20000000 9=0x0 "
        "10=0x1e00 12=0x0 13=0x0 14=0x0 15=0x0",
        f"gpufs: fbd fragjob 0=0x{t0:x} 1=0x{t1:x} 2=0xa009001 3=0x0",
        "gpufs: fbd ivj 4=0x10015 8=0x5 9=0x28000000 10=0x18070008 "
        "13=0x5 18=0xa0094c0",
        "gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 "
        "13=0x6000 14=0xa003090 15=0x0",
        "gpufs: fbd fragdraw 0=0x1000003 4=0xd000000 20=0xa0092a0 22=0xa002080",
        "gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 "
        "frag 0xa003200+144",
        "gpufs: fbd vertdraw 4=0x0 16=0xa009140 18=0xa009160 "
        "20=0xa0092a0 22=0xa002040",
        "gpufs: fbd attrib " + " ".join(f"0x{b:x}" for b in attr),
        "gpufs: fbd attrdesc abuf 0xa008001 0x20 0xc0 "
        "attr 0x2fc00000 0x0 0x2fc00000 0x10",
        "gpufs: fbd mem pool=0x8100000 heap=0x8140000 var=0x8600000 pos=0x8700000",
        "gpufs: fbd dma clean pool=0x8100000 heap=0x8140000 "
        "var=0x8600000 pos=0x8700000",
        "gpufs: fbd tilerctx 0=0x0 1=0x0 2=0xff 3=0x437077f "
        "6=0xa009480 7=0x0",
        "gpufs: fbd varbase drawbuf=0x8100000 dbase=0x8100000",
        "gpufs: fbd vartab gen=0xc000001 pos=0xd000001 v0=0x2fc00001 "
        "v1=0x17c39c00 v2=0x37c00000 f0=0x37c00000",
        "gpufs: fbd fragrsd 0=0xa003200 2=0x10001 3=0x10000 4=0x40102200 "
        "blend 0x200 0xf0122122 0x19 0xed000 15=0x8002",
        "gpufs: fbd posttiler pos " + " ".join(f"0x{b:x}" for b in pos),
        "gpufs: fbd posttiler var " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd vary " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd texdesc tex 0x2ec00022 0x3f003f 0x2688 0x0 "
        "0xa004000 0x0 0x0 0x0 surf 0xb000000 0x0 0x100 0x4000 "
        "samp 0x5ea99901 0x1fff0000 0x0 0x0 0x0 0x0 0x0 0x0",
        "gpufs: fbd texdraw tex=0xa004100 samp=0xa004200",
        f"gpufs: quadtest tex {x},{y} {w}x{w} -> "
        f"TL 0x{col[0]:x} TR 0x{col[1]:x} "
        f"BL 0x{col[2]:x} BR 0x{col[3]:x} ok",
    ]


def surf_quad():
    """The off-screen surface draw: the whole 128x128 surface is the quad."""
    w = 128
    x = y = 0
    x1, y1 = w - 1, w - 1
    mx, my = x1 // TILE, y1 // TILE
    fbits = lambda f: struct.unpack("<I", struct.pack("<f", f))[0]
    one = 0x3F800000
    verts = [(x, y), (w, y), (x, w), (w, y), (w, w), (x, w)]
    attr = []
    uv = []
    pos = []
    for vx, vy in verts:
        u, v = vx / w, vy / w
        attr += [fbits(2.0 * vx / FRAME_W - 1.0),
                 fbits(2.0 * vy / FRAME_H - 1.0), 0, one,
                 fbits(u), fbits(v), 0, one]
        uv += [f16(u) | (f16(v) << 16), f16(1.0) << 16]
        pos += [fbits(float(vx)), fbits(float(vy)),
                fbits(0.5), fbits(1.0)]
    return [
        "gpufs: draw surf target 0xe000000 pa 0xeb340000 stride 512 "
        "rect 0,0 128x128 src 0xb000000",
        "gpufs: draw surf tex blend opaque",
        f"gpufs: draw quad bound px {x},{y}..{x1},{y1} "
        f"tiles 0,0..{mx},{my}",
        "gpufs: fbd params 0=0x0 4=0xa000000 8=0x7f007f 9=0x0 "
        "10=0x7f007f 11=0x1001080 12=0x10000",
        "gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0xe000000 9=0x0 "
        "10=0x200 12=0x0 13=0x0 14=0x0 15=0x0",
        f"gpufs: fbd fragjob 0=0x0 1=0x{mx | (my << 16):x} "
        "2=0xa009001 3=0x0",
        "gpufs: fbd ivj 4=0x10015 8=0x5 9=0x28000000 10=0x18070008 "
        "13=0x5 18=0xa0094c0",
        "gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 "
        "13=0x6000 14=0xa003090 15=0x0",
        "gpufs: fbd fragdraw 0=0x1000003 4=0xd000000 20=0xa0092a0 22=0xa002080",
        "gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 "
        "frag 0xa003200+144",
        "gpufs: fbd vertdraw 4=0x0 16=0xa009140 18=0xa009160 "
        "20=0xa0092a0 22=0xa002040",
        "gpufs: fbd attrib " + " ".join(f"0x{b:x}" for b in attr),
        "gpufs: fbd attrdesc abuf 0xa008001 0x20 0xc0 "
        "attr 0x2fc00000 0x0 0x2fc00000 0x10",
        "gpufs: fbd mem pool=0x8100000 heap=0x8140000 var=0x8600000 pos=0x8700000",
        "gpufs: fbd dma clean pool=0x8100000 heap=0x8140000 "
        "var=0x8600000 pos=0x8700000 surface=0xeb340000+0x10000",
        "gpufs: fbd tilerctx 0=0x0 1=0x0 2=0x82 3=0x7f007f "
        "6=0xa009480 7=0x0",
        "gpufs: fbd varbase drawbuf=0x8100000 dbase=0x8100000",
        "gpufs: fbd vartab gen=0xc000001 pos=0xd000001 v0=0x2fc00001 "
        "v1=0x17c39c00 v2=0x37c00000 f0=0x37c00000",
        "gpufs: fbd fragrsd 0=0xa003200 2=0x10001 3=0x10000 4=0x40102200 "
        "blend 0x200 0xf0122122 0x19 0xed000 15=0x8002",
        "gpufs: fbd posttiler pos " + " ".join(f"0x{b:x}" for b in pos),
        "gpufs: fbd posttiler var " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd vary " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd texdesc tex 0x2ec00022 0x3f003f 0x2688 0x0 "
        "0xa004000 0x0 0x0 0x0 surf 0xb000000 0x0 0x100 0x4000 "
        "samp 0x5ea99901 0x1fff0000 0x0 0x0 0x0 0x0 0x0 0x0",
        "gpufs: fbd texdraw tex=0xa004100 samp=0xa004200",
        "gpufs: fbd dma inval surface=0xeb340000+0x10000",
        "gpufs: quadtest surf 128x128 -> TL 0xffff0000 TR 0xff0000ff "
        "BL 0xff00ff00 BR 0xffffffff ok",
    ]


def present_quad():
    """The display handoff: a scanout-sized surface presented to the VOP."""
    w, h = FRAME_W, FRAME_H
    x = y = 0
    x1, y1 = w - 1, h - 1
    mx, my = x1 // TILE, y1 // TILE
    fbits = lambda f: struct.unpack("<I", struct.pack("<f", f))[0]
    one = 0x3F800000
    verts = [(x, y), (w, y), (x, h), (w, y), (w, h), (x, h)]
    attr = []
    uv = []
    pos = []
    for vx, vy in verts:
        u, v = vx / w, vy / h
        attr += [fbits(2.0 * vx / FRAME_W - 1.0),
                 fbits(2.0 * vy / FRAME_H - 1.0), 0, one,
                 fbits(u), fbits(v), 0, one]
        uv += [f16(u) | (f16(v) << 16), f16(1.0) << 16]
        pos += [fbits(float(vx)), fbits(float(vy)),
                fbits(0.5), fbits(1.0)]
    surfpa = 0x7E9000
    return [
        "gpufs: draw surf target 0xe000000 pa 0xeb400000 stride 7680 "
        "rect 0,0 1920x1080 src 0xb000000",
        "gpufs: draw surf tex blend opaque",
        f"gpufs: draw quad bound px {x},{y}..{x1},{y1} "
        f"tiles 0,0..{mx},{my}",
        "gpufs: fbd params 0=0x0 4=0xa000000 8=0x437077f 9=0x0 "
        "10=0x437077f 11=0x1001080 12=0x10000",
        "gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0xe000000 9=0x0 "
        "10=0x1e00 12=0x0 13=0x0 14=0x0 15=0x0",
        f"gpufs: fbd fragjob 0=0x0 1=0x{mx | (my << 16):x} "
        "2=0xa009001 3=0x0",
        "gpufs: fbd ivj 4=0x10015 8=0x5 9=0x28000000 10=0x18070008 "
        "13=0x5 18=0xa0094c0",
        "gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 "
        "13=0x6000 14=0xa003090 15=0x0",
        "gpufs: fbd fragdraw 0=0x1000003 4=0xd000000 20=0xa0092a0 22=0xa002080",
        "gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 "
        "frag 0xa003200+144",
        "gpufs: fbd vertdraw 4=0x0 16=0xa009140 18=0xa009160 "
        "20=0xa0092a0 22=0xa002040",
        "gpufs: fbd attrib " + " ".join(f"0x{b:x}" for b in attr),
        "gpufs: fbd attrdesc abuf 0xa008001 0x20 0xc0 "
        "attr 0x2fc00000 0x0 0x2fc00000 0x10",
        "gpufs: fbd mem pool=0x8100000 heap=0x8140000 var=0x8600000 pos=0x8700000",
        "gpufs: fbd dma clean pool=0x8100000 heap=0x8140000 "
        "var=0x8600000 pos=0x8700000 surface=0xeb400000+8294400",
        "gpufs: fbd tilerctx 0=0x0 1=0x0 2=0x82 3=0x437077f "
        "6=0xa009480 7=0x0",
        "gpufs: fbd varbase drawbuf=0x8100000 dbase=0x8100000",
        "gpufs: fbd vartab gen=0xc000001 pos=0xd000001 v0=0x2fc00001 "
        "v1=0x17c39c00 v2=0x37c00000 f0=0x37c00000",
        "gpufs: fbd fragrsd 0=0xa003200 2=0x10001 3=0x10000 4=0x40102200 "
        "blend 0x200 0xf0122122 0x19 0xed000 15=0x8002",
        "gpufs: fbd posttiler pos " + " ".join(f"0x{b:x}" for b in pos),
        "gpufs: fbd posttiler var " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd vary " + " ".join(f"0x{b:x}" for b in uv),
        "gpufs: fbd texdesc tex 0x2ec00022 0x3f003f 0x2688 0x0 "
        "0xa004000 0x0 0x0 0x0 surf 0xb000000 0x0 0x100 0x4000 "
        "samp 0x5ea99901 0x1fff0000 0x0 0x0 0x0 0x0 0x0 0x0",
        "gpufs: fbd texdraw tex=0xa004100 samp=0xa004200",
        "gpufs: fbd dma inval surface=0xeb400000+8294400",
        "gpufs: quadtest surf 1920x1080 -> TL 0xffff0000 TR 0xff0000ff "
        "BL 0xff00ff00 BR 0xffffffff ok",
        "gpufs: present pa=0xeb400000 frame=7->8 sync=ok ok",
    ]


def good_log():
    """quadtest's draws, in its order: the blended quad, then four opaque."""
    lines = []
    fbdva = 0xA009000
    y, w = 168, 64
    # name, centre x, colour word (XRGB with the alpha byte), blend, dest
    quads = [
        ("blend", 1800, 0x80FF0000, "alpha", 0xFF0000FF),
        ("red", 200, 0x00FF0000, "opaque", 0),
        ("green", 600, 0x0000FF00, "opaque", 0),
        ("blue", 1000, 0x000000FF, "opaque", 0),
        ("white", 1400, 0x00FFFFFF, "opaque", 0),
    ]
    for name, cx, qcol, blend, dst in quads:
        x = cx - 32
        x1, y1 = x + w - 1, y + w - 1
        x1q, y1q = x + w, y + w
        tx, ty = x // TILE, y // TILE
        mx, my = x1 // TILE, y1 // TILE
        px0, px1 = x | (y << 16), x1 | (y1 << 16)
        t0, t1 = tx | (ty << 16), mx | (my << 16)
        fx = 2.0 * x / FRAME_W - 1.0
        fy = 2.0 * y / FRAME_H - 1.0
        fbits = lambda f: struct.unpack("<I", struct.pack("<f", f))[0]
        one = 0x3F800000
        r = (qcol >> 16) & 0xFF
        g = (qcol >> 8) & 0xFF
        b = qcol & 0xFF
        a = (qcol >> 24) & 0xFF
        attrcol = [fbits(b / 255.0), fbits(g / 255.0),
                   fbits(r / 255.0), fbits(a / 255.0)]
        vw0 = f16(b / 255.0) | (f16(g / 255.0) << 16)
        vw1 = f16(r / 255.0) | (f16(a / 255.0) << 16)
        vary = [vw0, vw1] * 6
        clearw = dst if blend == "alpha" else 0
        bl = ALPHA_BLEND if blend == "alpha" else OPAQUE_BLEND
        lines += [
            f"gpufs: draw quad target 0x20000000 pa 0x49400000 stride 7680 "
            f"rect {x},{y} {w}x{w}",
            f"gpufs: draw quad blend {blend} src 0x{qcol:x}"
            + (f" dst 0x{dst:x}" if blend == "alpha" else ""),
            f"gpufs: draw quad bound px {x},{y}..{x1},{y1} "
            f"tiles {tx},{ty}..{mx},{my}",
            f"gpufs: fbd params 0=0x0 4=0xa000000 8=0x437077f 9=0x{px0:x} "
            f"10=0x{px1:x} 11=0x1001080 12=0x10000",
            f"gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0x20000000 9=0x0 "
            f"10=0x1e00 12=0x{clearw:x} 13=0x{clearw:x} "
            f"14=0x{clearw:x} 15=0x{clearw:x}",
            f"gpufs: fbd fragjob 0=0x{t0:x} 1=0x{t1:x} 2=0x{fbdva | 1:x} 3=0x0",
            "gpufs: fbd ivj 4=0x10015 8=0x5 9=0x28000000 10=0x18070008 "
            "13=0x5 18=0xa0094c0",
            "gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 "
            "13=0x6000 14=0xa003090 15=0x0",
            "gpufs: fbd fragdraw 0=0x1000003 4=0xd000000 20=0xa0092a0 22=0xa002080",
            "gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 "
            "frag 0xa003200+160",
            "gpufs: fbd vertdraw 4=0x0 16=0xa009140 18=0xa009160 "
            "20=0xa0092a0 22=0xa002040",
            "gpufs: fbd attrib " + " ".join(
                f"0x{b:x}" for b in
                [z for vx, vy in ((x, y), (x1q, y), (x, y1q),
                                  (x1q, y), (x1q, y1q), (x, y1q))
                 for z in (fbits(2.0 * vx / FRAME_W - 1.0),
                           fbits(2.0 * vy / FRAME_H - 1.0), 0, one,
                           *attrcol)]),
            "gpufs: fbd attrdesc abuf 0xa008001 0x20 0xc0 "
            "attr 0x2fc00000 0x0 0x2fc00000 0x10",
            "gpufs: fbd mem pool=0x8100000 heap=0x8140000 var=0x8600000 pos=0x8700000",
        "gpufs: fbd dma clean pool=0x8100000 heap=0x8140000 "
        "var=0x8600000 pos=0x8700000",
            "gpufs: fbd tilerctx 0=0x0 1=0x0 2=0xff 3=0x437077f "
            "6=0xa009480 7=0x0",
            "gpufs: fbd varbase drawbuf=0x8100000 dbase=0x8100000",
            "gpufs: fbd vartab gen=0xc000001 pos=0xd000001 v0=0x2fc00001 "
            "v1=0x17c39c00 v2=0x37c00000 f0=0x37c00000",
            "gpufs: fbd fragrsd 0=0xa003200 3=0x10000 4=0x40102200 "
            "blend " + " ".join(f"0x{v:x}" for v in bl),
            "gpufs: fbd posttiler pos " +
            " ".join(f"0x{b:x}" for b in
                     [z for vx, vy in ((x, y), (x1q, y), (x, y1q),
                                       (x1q, y), (x1q, y1q), (x, y1q))
                      for z in (fbits(float(vx)), fbits(float(vy)),
                                fbits(0.5), fbits(1.0))]),
            "gpufs: fbd posttiler var " + " ".join(f"0x{b:x}" for b in vary),
            "gpufs: fbd vary " + " ".join(f"0x{b:x}" for b in vary),
            f"gpufs: quadtest {name} 0x{qcol:x} at {x + 32},200 "
            f"-> 0x{qcol & 0xffffff:x} 0x{qcol & 0xffffff:x} "
            f"0x{qcol & 0xffffff:x} ok",
        ]
        if blend == "alpha":
            sa = a
            want = 0
            for sh in (16, 8, 0):
                sc = (qcol >> sh) & 0xFF
                dc = (dst >> sh) & 0xFF
                want |= ((sc * sa + dc * (255 - sa) + 127) // 255) << sh
            lines.append(
                f"gpufs: quadtest blend 0x{qcol:x} over 0x{dst:x} at "
                f"{x + 32},200 -> 0x{want:x} 0x{want:x} 0x{want:x} "
                f"expect 0x{want:x} ok")
            lines += tex_quad(900, 500, 128)
            lines += tex_quad(300, 600, 128, 27, 11, 10, 10)
    lines += surf_quad()
    lines += present_quad()
    return "\n".join(lines) + "\n"


def full_frame(log):
    """The board's broken case: the job and FBD bound to the whole frame."""
    lines = []
    for line in log.splitlines():
        if "draw quad bound" in line:
            line = ("gpufs: draw quad bound px 0,0..1919,1079 "
                    "tiles 0,0..119,67")
        elif "fbd params" in line:
            line = ("gpufs: fbd params 0=0x0 4=0xa000000 8=0x437077f "
                    "9=0x0 10=0x437077f 11=0x1001080 12=0x10000")
        elif "fbd fragjob" in line:
            line = ("gpufs: fbd fragjob 0=0x0 1=0x430077 2=0xa009001 3=0x0")
        elif "fbd ivj" in line:
            line = ("gpufs: fbd ivj 4=0x10015 8=0x2 9=0x28000000 "
                    "10=0x18070008 13=0x5 18=0xa0094c0")
        elif "fbd vsrsd" in line:
            line = ("gpufs: fbd vsrsd 0=0xa003000 3=0x30002 12=0x6c00 "
                    "13=0x6000 14=0xdeadb090 15=0x0")
        elif "fbd fragdraw" in line:
            line = "gpufs: fbd fragdraw 0=0x3 4=0xc000000 20=0x0 22=0x0"
        elif "fbd shaders" in line:
            line = ("gpufs: fbd shaders vs 0xa003000+304 sec 0xa003090 "
                    "frag 0xa003100+160")
        elif "fbd vertdraw" in line:
            line = ("gpufs: fbd vertdraw 4=0x0 16=0x0 18=0x0 "
                    "20=0x0 22=0x0")
        elif "fbd mem" in line:
            line = "gpufs: fbd mem pool=0x8100000 heap=0x8119000 var=0x8600000"
        elif "fbd tilerctx" in line:
            line = ("gpufs: fbd tilerctx 0=0x0 1=0xff 2=0xff 3=0x437077f "
                    "6=0xa009480 7=0x0")
        lines.append(line)
    return "\n".join(lines) + "\n"


def main() -> int:
    if len(sys.argv) > 2:
        print(f"usage: {sys.argv[0]} [log] [--self-test]", file=sys.stderr)
        return 2
    if len(sys.argv) == 2 and sys.argv[1] != "--self-test":
        ok = run(Path(sys.argv[1]).read_text(errors="replace"))
        return 0 if ok else 1
    if len(sys.argv) == 1:
        base = Path(__file__).with_name("testdata")
        ok = run((base / "quad-fbd.log").read_text(errors="replace"))
        # The real board logs: run 19 (the first all-six-vertex pass), run 20
        # (the blended quad over blue) and the fixed variants.  The run-21
        # log is the negative fixture the self-test uses.
        for hw in sorted(base.glob("quad-fbd-hw*.log")):
            if "bad" in hw.name:
                continue
            ok = run(hw.read_text(errors="replace")) and ok
        return 0 if ok else 1

    # Run 21's hardware log: the textured draws pass, but the green quad's
    # post-tiler positions stop after four vertices and the blue quad's
    # varying buffer is all zero, while every descriptor dump is correct.
    # The checker must name both; this is the host-side reproduction of the
    # cached-DMA write-back.
    hw = (Path(__file__).with_name("testdata") /
          "quad-fbd-hw21-bad.log").read_text(errors="replace")
    hwquads, _, _, _ = parse(hw)
    hwfails = []
    for i, q in enumerate(hwquads):
        hwfails += check(q, i)[0]
    if not any("post-tiler position" in m for m in hwfails):
        print("SELFTEST FAIL: run 21's truncated position buffer was not "
              "detected")
        return 1
    if not any("varying buffer" in m for m in hwfails):
        print("SELFTEST FAIL: run 21's zeroed varying buffer was not detected")
        return 1

    good = good_log()
    bad = full_frame(good)
    # The old shape: the blended quad drawn with the opaque descriptor (the
    # source written straight to memory) and a black clear, so half of the
    # quad's pixels are the destination and the other half is the source.
    old = good.replace("blend 0x201 0xf0503503 0x5a 0xed000",
                       "blend 0x200 0xf0122122 0x19 0xed000")
    old = old.replace(
        "12=0xff0000ff 13=0xff0000ff 14=0xff0000ff 15=0xff0000ff",
        "12=0x0 13=0x0 14=0x0 15=0x0")
    # A run where the blend did nothing: the sample is the source itself.
    nosrc = good.replace("-> 0x80007f 0x80007f 0x80007f expect 0x80007f ok",
                         "-> 0x80ff0000 0x80ff0000 0x80ff0000 "
                         "expect 0x80007f ok")
    # The untextured fragment state has no sampler or texture; drawing the
    # textured quad with it must be rejected.
    notex = good.replace("2=0x10001", "2=0x0").replace("15=0x8002", "15=0x0")
    # The surface draw must use the surface as the render target and must
    # invalidate it before the readback.
    badsurf = good.replace("8=0xe000000 9=0x0 10=0x200",
                           "8=0x20000000 9=0x0 10=0x200")
    noinval = good.replace("gpufs: fbd dma inval surface=0xeb340000+0x10000\n",
                           "")
    # The display handoff must advance the display sequence.
    badpresent = good.replace("present pa=0xeb400000 frame=7->8 sync=ok ok",
                              "present pa=0xeb400000 frame=8->8 sync=ok ok")
    badsync = good.replace("present pa=0xeb400000 frame=7->8 sync=ok ok",
                           "present pa=0xeb400000 frame=7->7 sync=timeout "
                           "WRONG")
    # A flipped texture: the quadrant colours are swapped.
    flip = good.replace("TL 0xff0000 TR 0xff BL 0xff00 BR 0xffffff ok",
                        "TL 0xff00 TR 0xff BL 0xff0000 BR 0xffffff ok")
    # The sub-rect draw claims the full source while its vertices and
    # samples are still the 10x10 patch: the UVs and the readback both
    # disagree with the named source rectangle.
    badsrc = good.replace("tex 27,11 10x10", "tex 0,0 64x64")
    with tempfile.TemporaryDirectory() as d:
        Path(d, "good.log").write_text(good)
        Path(d, "bad.log").write_text(bad)
        Path(d, "old.log").write_text(old)
        Path(d, "nosrc.log").write_text(nosrc)
        Path(d, "notex.log").write_text(notex)
        Path(d, "flip.log").write_text(flip)
        Path(d, "badsrc.log").write_text(badsrc)
        Path(d, "badsurf.log").write_text(badsurf)
        Path(d, "noinval.log").write_text(noinval)
        Path(d, "badpresent.log").write_text(badpresent)
        Path(d, "badsync.log").write_text(badsync)
        if not run(good, expect_pass=True):
            print("SELFTEST FAIL: the quad-bounded log was rejected")
            return 1
        if not run(bad, expect_pass=False):
            print("SELFTEST FAIL: the full-frame log was accepted")
            return 1
        if not run(old, expect_pass=False):
            print("SELFTEST FAIL: the opaque descriptor was accepted for "
                  "the blended quad")
            return 1
        if not run(nosrc, expect_pass=False):
            print("SELFTEST FAIL: an unblended sample was accepted")
            return 1
        if not run(notex, expect_pass=False):
            print("SELFTEST FAIL: the textured quad was accepted without "
                  "a sampler or texture")
            return 1
        if not run(flip, expect_pass=False):
            print("SELFTEST FAIL: a flipped texture was accepted")
            return 1
        if not run(badsrc, expect_pass=False):
            print("SELFTEST FAIL: a source rectangle that disagrees with "
                  "the UVs was accepted")
            return 1
        if not run(badsurf, expect_pass=False):
            print("SELFTEST FAIL: a surface draw targeting the scanout was "
                  "accepted")
            return 1
        if not run(noinval, expect_pass=False):
            print("SELFTEST FAIL: a surface readback without its invalidate "
                  "was accepted")
            return 1
        if not run(badpresent, expect_pass=False):
            print("SELFTEST FAIL: a handoff that did not advance the display "
                  "was accepted")
            return 1
        if not run(badsync, expect_pass=False):
            print("SELFTEST FAIL: a handoff without the frame sync was "
                  "accepted")
            return 1
    print("SELFTEST PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
