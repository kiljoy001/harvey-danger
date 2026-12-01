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


# The two places the import diverges from infernode, applied after copying so
# a re-import reproduces them.  Both are because EMU here is a hosted Harvey
# user process, not infernode's native arm64 kernel, and has no mmap.
PATCHES = [
    (
        "include/interp.h",
        """#if defined(__aarch64__) && !__STDC_HOSTED__\t/* the native kernel: -ffreestanding */""",
        """/*
 * Harvey: EMU is a hosted user process even though it is built
 * -ffreestanding, so R is the global vm0's registers.  The native arm64
 * kernel's per-core model is only for os/arm64, which this is not.
 */
#ifdef HARVEY_EMU_NATIVE_VMREG
#error "the native arm64 VM register model is not used on Harvey"
#endif
#if 0\t/* the native kernel's x28 model, not for EMU on Harvey */""",
    ),
    (
        "emu/port/alloc.c",
        """#elif defined(__APPLE__)
\t/* macOS ARM64 hardened runtime doesn't allow PROT_EXEC without entitlements */
\tt = (Bhdr *) mmap(0, alloc, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0);
\tif(t == (void*)-1) {""",
        """#elif defined(__APPLE__)
\t/* macOS ARM64 hardened runtime doesn't allow PROT_EXEC without entitlements */
\tt = (Bhdr *) mmap(0, alloc, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0);
\tif(t == (void*)-1) {
#elif defined(HARVEY)
\t/* A Harvey user process has no mmap; libc's sbrk grows the heap. */
\tt = (Bhdr *)sbrk((u32)alloc);
\tif(t == (void*)-1) {""",
    ),
]


def patch() -> None:
    for name, old, new in PATCHES:
        p = DST / name
        s = p.read_text()
        if new in s:
            continue
        if old not in s:
            sys.exit(f"import_infernode: {name}: patch site not found")
        p.write_text(s.replace(old, new, 1))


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
    patch()
    n = sum(1 for _ in DST.rglob("*") if _.is_file())
    print(f"import_infernode: {n} files in {DST}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
