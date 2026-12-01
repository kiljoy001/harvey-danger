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
VARBASE = re.compile(r"fbd varbase drawbuf=(0x[0-9a-f]+) dbase=(0x[0-9a-f]+)")
FRAGRSD = re.compile(
    r"fbd fragrsd 0=(0x[0-9a-f]+) 3=(0x[0-9a-f]+) 4=(0x[0-9a-f]+) "
    r"blend (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+)")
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
    for line in log.splitlines():
        m = BLENDSMPL.search(line)
        if m:
            samples.append({
                "src": int(m.group(1), 16), "dst": int(m.group(2), 16),
                "x": int(m.group(3)), "y": int(m.group(4)),
                "v": [int(m.group(k), 16) for k in (5, 6, 7)],
                "expect": int(m.group(8), 16), "verdict": m.group(9)})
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
            quads[-1]["fr"] = [int(g, 16) for g in m.groups()]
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
        m = VARY.search(line)
        if m:
            quads[-1]["vary"] = [int(w, 16) for w in m.group(1).split()]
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
    return quads, samples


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

    # Framebuffer parameters: size, and the bound in pixels.
    if (p.get(8, 0) & 0xFFFF) + 1 != FRAME_W or (p.get(8, 0) >> 16) + 1 != FRAME_H:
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
    if (tw, th) == FRAME_TILES:
        bad("job bound is the whole frame")
    if tw * th > 64 or tw > 16 or th > 16:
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
        if fr[0] != 0xA003200:
            bad(f"frag RSD shader {fr[0]:#x} is not 0xa003200")
        if (fr[1] & 0xFFFF) != 0 or ((fr[1] >> 16) & 0xFFFF) != 1:
            bad(f"frag RSD counts {fr[1]:#x} are not 0 attributes / 1 varying")
        bl = tuple(fr[3:7])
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
    pt = q.get("pt", {})
    if "pos" in pt:
        x1q, y1q = x + w, y + w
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
        if tc[3] != 0x0437077F:
            bad(f"tiler ctx fb {tc[3]:#x} is not 1920x1080")
        if tc[4] != 0xA009480 or tc[5] != 0:
            bad(f"tiler ctx heap {tc[4]:#x}/{tc[5]:#x} is not 0xa009480")
        notes.append(f"quad {i}: tiler ctx mask {mask:#x}")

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


def run(log, expect_pass=True):
    quads, samples = parse(log)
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
    for n in notes:
        print(n)
    for f in fails:
        print(("FAIL " if expect_pass else "expected: ") + f)
    ok = bool(not fails) == expect_pass
    print(("PASS" if ok else "FAIL") +
          f": {len(quads)} quad(s), {len(fails)} problem(s)" +
          ("" if expect_pass else " (rejection expected)"))
    return ok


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
        # The real board logs: run 19 (the first all-six-vertex pass) and run
        # 20 (the blended quad over blue).
        for hw in sorted(base.glob("quad-fbd-hw*.log")):
            ok = run(hw.read_text(errors="replace")) and ok
        return 0 if ok else 1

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
    with tempfile.TemporaryDirectory() as d:
        Path(d, "good.log").write_text(good)
        Path(d, "bad.log").write_text(bad)
        Path(d, "old.log").write_text(old)
        Path(d, "nosrc.log").write_text(nosrc)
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
    print("SELFTEST PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
