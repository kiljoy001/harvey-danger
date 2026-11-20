#!/usr/bin/env python3
"""Re-derive the builtin table for this host from the canonic one.

`sysmod.h` describes the argument frame of a `$Sys` builtin.  Limbo
writes that table (`limbo -t Sys module/runt.m`) using the sizes of the
host limbo runs on: `F_Sys_read` holds `WORD` arguments *and* host
pointers (`WORD *ret`, `Array *buf`), so it is 48 bytes with 4-byte
pointers and 72 with 8-byte ones, and the pointer slots move with them.
The committed copy under `util/arm64/emu/gen` came from a 32-bit limbo
and is the canonic description of what a 32-bit module passes.

purgatorio's interpreter copies `t->size` bytes of the caller's frame in
newmp(), so on a 64-bit host the 32-bit table makes it read and write
past every frame.  This script keeps the entry list (names, signatures,
functions, order) from the canonic table and replaces each size and map
with what the F_* struct really is when compiled for this target, read
back from the debug info of a probe object.

It does not change the module ABI: Dis frames stay 32-bit words.  It
describes the *destination* of the call, which is a C struct on the
host.  Running a module built by a 32-bit limbo still needs the frame
translation at the builtin boundary; this table is the target side of
it.

SYSMOD_SRC selects the canonic table (default: the committed one),
SYSMOD_OUT where to write the result (default: the build directory).
"""
from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PURG = Path(os.environ.get("PURGATORIO", ROOT.parent / "purgatorio"))
OBJ = ROOT / "build/arm64-emu/sysmod_probe.o"
SRC = Path(os.environ.get("SYSMOD_SRC",
                          ROOT / "util/arm64/emu/gen/sysmod.h"))
OUT = Path(os.environ.get("SYSMOD_OUT",
                          ROOT / "build/arm64-emu/gen/sysmod.h"))

TAG = re.compile(r"^0x([0-9a-f]+):(\s+)DW_TAG_(\w+)\s*$")
ATTR = re.compile(r"^\s{2,}DW_AT_(\w+)\s+(.*)$")
QUOTED = re.compile(r'"([^"]*)"')


def parse(structs: dict[str, dict]) -> None:
    text = subprocess.run(["llvm-dwarfdump", "--debug-info", str(OBJ)],
                          capture_output=True, text=True, check=True).stdout
    stack: list[dict] = []
    for line in text.splitlines():
        m = TAG.match(line)
        if m:
            depth = len(m.group(2)) // 2
            while stack and stack[-1]["depth"] >= depth:
                done = stack.pop()
                if done["tag"] == "member" and stack:
                    parent = next((s for s in reversed(stack)
                                   if s["tag"] == "structure_type"), None)
                    if parent is not None:
                        parent["members"].append(done)
                elif done["tag"] == "structure_type" and done.get("name"):
                    if done.get("size") is not None:
                        structs[done["name"]] = done
            stack.append({"depth": depth, "tag": m.group(3),
                          "name": None, "size": None, "type": None,
                          "offset": None, "members": []})
            continue
        a = ATTR.match(line)
        if not a or not stack:
            continue
        key, val = a.group(1), a.group(2)
        top = stack[-1]
        if key == "name":
            q = QUOTED.search(val)
            top["name"] = q.group(1) if q else val.strip()
        elif key == "byte_size":
            top["size"] = int(val.strip().strip("()"), 0)
        elif key == "type":
            q = QUOTED.search(val)
            top["type"] = q.group(1) if q else val.strip()
        elif key == "data_member_location":
            top["offset"] = int(val.strip().strip("()"), 0)
    while stack:
        done = stack.pop()
        if done["tag"] == "structure_type" and done.get("name") \
                and done.get("size") is not None:
            structs[done["name"]] = done


def emit(structs: dict[str, dict], entries) -> str:
    out = ["typedef struct{char *name; long sig; void (*fn)(void*); "
           "int size; int np; uchar map[16];} Runtab;",
           "Runtab Sysmodtab[]={"]
    for fname, sig, cname in entries:
        st = structs.get(f"F_{cname}")
        if st is None:
            raise SystemExit(f"no debug info for F_{cname}")
        size = st["size"]
        slots = (size + 7) // 8
        nbytes = max((slots + 7) // 8, 1)
        bits = [0] * nbytes
        for mem in st["members"]:
            if mem["offset"] is None or "*" not in (mem["type"] or ""):
                continue
            slot = mem["offset"] // 8
            if slot // 8 < nbytes:
                bits[slot // 8] |= 0x80 >> (slot % 8)
        maps = ", ".join(f"0x{b:02x}" for b in bits)
        out.append(f'\t"{fname}",{sig},{cname},{size},{nbytes},{{{maps}}},')
    out.append("};")
    out.append(f"#define Sysmodlen\t{len(entries)}")
    return "\n".join(out) + "\n"


def build_probe(entries) -> None:
    """Force debug info for every F_* struct, including unused ones."""
    import sys as _sys
    _sys.path.insert(0, str(ROOT / "util/arm64"))
    import build_emu

    probe = ROOT / "build/arm64-emu/sysmod_probe.c"
    lines = ['#include "dat.h"', '#include "fns.h"', '#include "error.h"',
             '#include "isa.h"\n#include "interp.h"', '#include "runt.h"']
    for i, (_n, _s, c) in enumerate(entries):
        # a variable of the type forces the full definition into DWARF
        lines.append(f"F_{c} probe_{i};")
    probe.parent.mkdir(parents=True, exist_ok=True)
    probe.write_text("\n".join(lines) + "\n")
    obj = ROOT / "build/arm64-emu/sysmod_probe.o"
    subprocess.run([build_emu.CC, *build_emu.cflags(), "-c", str(probe),
                    "-o", str(obj)], check=True)


def main() -> None:
    src = SRC.read_text()
    entries = [(m.group(1), m.group(2), m.group(3))
               for m in re.finditer(
                   r'\t"([^"]+)",(0x[0-9a-f]+),(\w+),\d+,\d+,\{[^}]*\},', src)]
    if not entries:
        raise SystemExit("no entries parsed from sysmod.h")
    build_probe(entries)
    structs: dict[str, dict] = {}
    parse(structs)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(emit(structs, entries))
    print(f"{OUT}: {len(entries)} entries from {SRC}")


if __name__ == "__main__":
    main()
