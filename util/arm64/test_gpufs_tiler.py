#!/usr/bin/env python3
"""Decode the tiler/stuck-slot diagnostics gpufs prints for mode 9.

After the tiler job completes and before the fragment job starts, gpufs
prints what the tiler wrote:

    gpufs: tiler ctx pl=0x3000808000 mask=0xff fb=1920x1080 heap=0x8009480
    gpufs: tiler heap base=0x8000000 bottom=0x8008100 top=0x8400000
    gpufs: tiler pl 0x0 0x0 ...
    gpufs: tiler ts 32 tile 5,5 hdr 0x... 0x... body 0x... ...
    gpufs: tiler ts 64 tile 2,2 hdr 0x... 0x... body 0x... ...

and, if the fragment job does not complete, the slot it is stuck in:

    gpufs: stuck slot 0 irq=0x0 head=0xa009580 tail=0xa0095c0 next=... st=0x8
    gpufs: stuck as0 fault=0x0 addr=0x0 mmu=0x0 gpu=0x0 0x0

The decoder answers the question a timeout cannot: did the tiler produce a
polygon list at all (pl != 0, heap bottom advanced), and does the quad's
tile have any primitives (a zero 8-byte header means none, which is a
fragment job waiting for geometry that is not there)?  The stuck line says
whether the head moved past the fragment job header (job running) and
whether any MMU fault fired (fault 0 = no page fault).

    test_gpufs_tiler.py quad.log
    test_gpufs_tiler.py --self-test
"""
import re
import sys
import tempfile
from pathlib import Path

CTX = re.compile(
    r"tiler ctx pl=(0x[0-9a-f]+) mask=(0x[0-9a-f]+) fb=(\d+)x(\d+) "
    r"heap=(0x[0-9a-f]+)")
HEAP = re.compile(
    r"tiler heap base=(0x[0-9a-f]+) bottom=(0x[0-9a-f]+) top=(0x[0-9a-f]+)")
PL = re.compile(r"tiler pl ((?:0x[0-9a-f]+ ?){4,16})")
HEAPNZ = re.compile(
    r"tiler heap nz=(\d+) of (\d+)((?: 0x[0-9a-f]+:0x[0-9a-f]+)*)")
HEAPAT = re.compile(r"tiler heap at 0 (0x[0-9a-f]+) (0x[0-9a-f]+) "
                    r"0x8000 (0x[0-9a-f]+) (0x[0-9a-f]+) "
                    r"\.40 (0x[0-9a-f]+) (0x[0-9a-f]+) "
                    r"\.d200 (0x[0-9a-f]+) (0x[0-9a-f]+)")
LEVEL = re.compile(
    r"tiler ts (\d+) tile (\d+),(\d+) hdr (0x[0-9a-f]+) (0x[0-9a-f]+) "
    r"body (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+)")
STUCK = re.compile(
    r"stuck slot (\d+) irq=(0x[0-9a-f]+) head=(0x[0-9a-f]+) "
    r"tail=(0x[0-9a-f]+) next=(0x[0-9a-f]+) st=(0x[0-9a-f]+)")
STUCKA = re.compile(
    r"stuck as0 fault=(0x[0-9a-f]+) addr=(0x[0-9a-f]+) mmu=(0x[0-9a-f]+) "
    r"gpu=(0x[0-9a-f]+) (0x[0-9a-f]+)")


def parse(log):
    out = {"levels": [], "pl": None, "stuck": None, "stucka": None}
    for line in log.splitlines():
        m = CTX.search(line)
        if m:
            out.update(pl=int(m.group(1), 16), mask=int(m.group(2), 16),
                       fb=(int(m.group(3)), int(m.group(4))),
                       heap=int(m.group(5), 16))
            continue
        m = HEAP.search(line)
        if m:
            out.update(base=int(m.group(1), 16),
                       bottom=int(m.group(2), 16),
                       top=int(m.group(3), 16))
            continue
        m = PL.search(line)
        if m:
            out["plwords"] = [int(w, 16) for w in m.group(1).split()]
            continue
        m = HEAPNZ.search(line)
        if m:
            pairs = re.findall(r"0x([0-9a-f]+):0x([0-9a-f]+)", m.group(3))
            out["heapnz"] = {
                "nz": int(m.group(1)), "of": int(m.group(2)),
                "first": [(int(a, 16), int(b, 16)) for a, b in pairs]}
            continue
        m = HEAPAT.search(line)
        if m:
            out["heapatt"] = [int(g, 16) for g in m.groups()]
            continue
        m = LEVEL.search(line)
        if m:
            out["levels"].append({
                "ts": int(m.group(1)), "tile": (int(m.group(2)),
                                                int(m.group(3))),
                "hdr": (int(m.group(4), 16), int(m.group(5), 16)),
                "body": tuple(int(m.group(i), 16) for i in (6, 7, 8, 9)),
            })
            continue
        m = STUCK.search(line)
        if m:
            out["stuck"] = {
                "slot": int(m.group(1)), "irq": int(m.group(2), 16),
                "head": int(m.group(3), 16), "tail": int(m.group(4), 16),
                "next": int(m.group(5), 16), "st": int(m.group(6), 16),
            }
            continue
        m = STUCKA.search(line)
        if m:
            out["stucka"] = {
                "fault": int(m.group(1), 16), "addr": int(m.group(2), 16),
                "mmu": int(m.group(3), 16), "gpu": int(m.group(4), 16),
            }
    return out


def decode(d, label=""):
    """Print what the dump means; return a list of consistency failures."""
    fails = []
    if "pl" not in d:
        print("FAIL: no tiler ctx line")
        return ["no ctx"]

    pl, mask, fb = d["pl"], d["mask"], d["fb"]
    levels = [i for i in range(13) if mask & (1 << i)]
    print(f"{label}tiler: pl {pl:#x} mask {mask:#x} "
          f"({', '.join(f'{16 << i}px' for i in levels) or 'no levels'}) "
          f"fb {fb[0]}x{fb[1]}")

    if "base" in d:
        used = d["bottom"] - d["base"]
        print(f"{label}tiler: heap {d['base']:#x}..{d['top']:#x}, "
              f"bottom {d['bottom']:#x} ({used:#x} used)")
        if used == 0:
            print(f"{label}tiler: NO heap allocation: the tiler wrote nothing")

    h = d.get("heapnz")
    if h:
        print(f"{label}tiler: heap scan {h['nz']} non-zero words of {h['of']}")
        if h["nz"] == 0:
            print(f"{label}tiler: the tiler wrote NOTHING in [base,bottom)")
        else:
            print(f"{label}tiler: first " +
                  " ".join(f"{o:#x}:{v:#x}" for o, v in h["first"]))
        if h["nz"] > h["of"]:
            fails.append(f"heap scan count {h['nz']} > {h['of']}")
        for o, v in h["first"]:
            if o >= h["of"] * 4:
                fails.append(f"heap scan offset {o:#x} outside the range")

    if pl == 0:
        print(f"{label}tiler: NO polygon list: the fragment job waits for one")
    else:
        addr = pl & 0xFFFFFFFF
        if "base" in d and not (d["base"] <= addr < d["top"]):
            fails.append(f"polygon list {pl:#x} is outside the heap")
        else:
            print(f"{label}tiler: polygon list at {pl:#x} (address {addr:#x})")

    for lv in d["levels"]:
        ts, (x, y) = lv["ts"], lv["tile"]
        nx = (fb[0] + ts - 1) // ts
        ny = (fb[1] + ts - 1) // ts
        if ts < 16 or ts & (ts - 1):
            fails.append(f"tile size {ts} is not a power of two >= 16")
        if x >= nx or y >= ny:
            fails.append(f"tile {x},{y} outside {nx}x{ny} at {ts}px")
        h = lv["hdr"]
        if h == (0, 0):
            print(f"{label}tiler: {ts}px tile {x},{y} header is ZERO: "
                  "no primitives in that bin")
        else:
            print(f"{label}tiler: {ts}px tile {x},{y} hdr {h[0]:#x} "
                  f"{h[1]:#x} body {lv['body'][0]:#x}")

    s = d.get("stuck")
    if s:
        print(f"{label}slot {s['slot']}: head {s['head']:#x} "
              f"tail {s['tail']:#x} next {s['next']:#x} "
              f"st {s['st']:#x} irq {s['irq']:#x}")
        if s["head"] == s["tail"]:
            print(f"{label}slot: head == tail (the job was not taken)")
        else:
            print(f"{label}slot: head moved past the header (a job ran)")
        if s["st"] & 0xFF == 0x08:
            print(f"{label}slot: status 0x8 = active (not completed)")
    a = d.get("stucka")
    if a:
        print(f"{label}as0 fault {a['fault']:#x} addr {a['addr']:#x} "
              f"mmu {a['mmu']:#x} gpu {a['gpu']:#x}")
        if a["fault"] == 0 and a["mmu"] == 0:
            print(f"{label}as0: no MMU fault")
    return fails


def fixture(good=True):
    hdr = "gpufs: draw quad target 0x20000000 pa 0x49400000 stride 7680 " \
          "rect 168,168 64x64\n"
    tagged = (3 << 36) | (0x8000000 + 0x8000)   # tag | polygon list address
    lines = [hdr,
             f"gpufs: tiler ctx pl={tagged:#x} mask=0xff fb=1920x1080 "
             "heap=0x8009480",
             "gpufs: tiler heap base=0x8000000 bottom=0x8008100 "
             "top=0x8400000",
             "gpufs: tiler heap nz=3 of 8256 0x8000:0x8008020 "
             "0x8004:0x1 0x40:0x0",
             "gpufs: tiler heap at 0 0x0 0x0 0x8000 0x8008020 0x1 "
             "0x40 0x0 0x0 0xd1f8 0x0 0x0",
             "gpufs: tiler pl 0x0 0x0 0x0 0x0 0x0 0x0 0x0 0x0"]
    # level 1 (32px): tile (5,5); level 2 (64px): tile (2,2)
    h1 = "0x8008010 0x1" if good else "0x0 0x0"
    h2 = "0x8009010 0x1" if good else "0x0 0x0"
    lines += [
        f"gpufs: tiler ts 32 tile 5,5 hdr {h1} body 0x0 0x0 0x0 0x0",
        f"gpufs: tiler ts 64 tile 2,2 hdr {h2} body 0x0 0x0 0x0 0x0",
        "gpufs: stuck slot 0 irq=0x0 head=0xa009580 tail=0xa0095c0 "
        "next=0x0 st=0x8",
        "gpufs: stuck as0 fault=0x0 addr=0x0 mmu=0x0 gpu=0x0 0x0",
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    if len(sys.argv) > 2:
        print(f"usage: {sys.argv[0]} [log] [--self-test]", file=sys.stderr)
        return 2
    if len(sys.argv) == 2 and sys.argv[1] != "--self-test":
        d = parse(Path(sys.argv[1]).read_text(errors="replace"))
        return 1 if decode(d) else 0
    if len(sys.argv) == 1:
        fixture_path = Path(__file__).with_name("testdata") / "quad-tiler.log"
        d = parse(fixture_path.read_text(errors="replace"))
        return 1 if decode(d) else 0

    good = fixture(True)
    zero = fixture(False)
    no_pl = good.replace(f"tiler ctx pl={(3 << 36) | 0x8008000:#x}",
                         "tiler ctx pl=0x0")
    with tempfile.TemporaryDirectory() as t:
        for name, text in (("good", good), ("zero", zero), ("nopl", no_pl)):
            Path(t, name + ".log").write_text(text)
        print("== expected: polygons present")
        if decode(parse(good)):
            print("SELFTEST FAIL: good dump rejected")
            return 1
        print("== expected: zero headers reported")
        out = decode(parse(zero))
        if out:
            print("SELFTEST FAIL: zero dump rejected")
            return 1
        print("== expected: no polygon list reported")
        if decode(parse(no_pl)):
            print("SELFTEST FAIL: no-list dump rejected")
            return 1
    print("SELFTEST PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
