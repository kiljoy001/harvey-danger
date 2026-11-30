#!/usr/bin/env python3
"""Copy the infernode libinterp the Harvey disvm builds, plus its headers,
into util/arm64/emu/inferno.  Run once per infernode import; the copy is
committed so a build needs no infernode tree.

    ./import_infernode.py /home/scott/Repo/infernode-amd64
"""
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

# Generated from module/*.m by limbo; gen/ owns them, so a quoted include
# in the imported sources must fall through to -I gen.
GENERATED = {"runt.h", "sysmod.h", "keyring.h", "mathmod.h", "loadermod.h"}
DST = HERE / "inferno"

# The interpreter proper, minus the JIT back ends and the dynamic-loading
# stubs (same set the purgatorio build used).
LIBINTERP = """
alt conv dec gc geom heap link load loader math raise readmod runt stack
string validstk xec
""".split()

# The parts of emu/port that are not the OS: allocation, errors, the
# scheduler, the VM glue and printing.
EMUPORT = """
alloc cache discall dis env error errstr exception exptab inferno latin1
print proc qio random uqid
""".split()


def main() -> int:
    if len(sys.argv) != 2:
        return 1
    src = Path(sys.argv[1])
    inc, li, ep = src / "include", src / "libinterp", src / "emu/port"
    for d in (inc, li, ep):
        if not d.is_dir():
            sys.exit(f"import_infernode: no {d}")
    if DST.exists():
        shutil.rmtree(DST)
    (DST / "include").mkdir(parents=True)
    (DST / "libinterp").mkdir()
    (DST / "emu/port").mkdir(parents=True)

    # Headers: the whole include tree, it is small and interlinked.
    for p in inc.iterdir():
        if p.is_file():
            shutil.copy2(p, DST / "include" / p.name)
    # Sources we compile, and the headers beside them -- except the tables
    # limbo derives from the module definitions, which gen/ rebuilds.
    for p in li.iterdir():
        if p.name in GENERATED:
            continue
        if p.suffix == ".h" or (p.suffix == ".c" and p.stem in LIBINTERP):
            shutil.copy2(p, DST / "libinterp" / p.name)
    for p in ep.iterdir():
        if p.suffix == ".h" or (p.suffix == ".c" and p.stem in EMUPORT):
            shutil.copy2(p, DST / "emu/port" / p.name)
    n = sum(1 for _ in DST.rglob("*") if _.is_file())
    print(f"import_infernode: {n} files in {DST}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
