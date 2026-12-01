#!/usr/bin/env python3
"""Assemble the SDK tree the 9front boot loader unpacks.

Builds a directory tree from the Harvey/APEX and LLVM checkouts:

    lib/clang/22/include   clang's builtin headers
    include                APEX's include/
    aarch64                APEX's aarch64/include
    internal               APEX's src/ap/internal
    ap/                    the APEX libc sources (plus src.list)
    compat/                the 9front compat layer
    here/                  crt_arch.h, the two .S files, the link script,
                           the boundary test
    rt/                    compiler-rt builtins (plus rt.list)
    apex-clang.c           the driver wrapper source
    hello.ld               link script + GROUP of the on-9front archives

The companion pack.py turns the tree into the flat archive.  Usage:

    python3 util/clang-harvey/mksdk.py /tmp/sdk
    python3 util/clang-harvey/pack.py /tmp/sdk /tmp/sdk.pack
"""
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
HARVEY = HERE.parents[1]
APEX = HARVEY / "apex"
LLVM = HARVEY.parent / "llvm-project"

# Same source selection as apex/src/9front/build.py.
AP_DIRS = ["bsd", "crt", "dirent", "gen", "locale", "math", "multibyte",
           "plan9", "posix", "stdio", "stdlib", "string"]
SKIP = {"nan.c"}

BUILTINS = ["addtf3.c", "subtf3.c", "multf3.c", "divtf3.c", "comparetf2.c",
            "extenddftf2.c", "extendsftf2.c", "trunctfdf2.c",
            "trunctfsf2.c", "fixtfsi.c", "fixunstfsi.c", "floatsitf.c",
            "floatunsitf.c", "floatditf.c", "floatunditf.c", "fixtfdi.c",
            "fixunstfdi.c", "fixdfti.c", "fixunsdfti.c", "aarch64/fp_mode.c"]


def copy_tree(src: Path, dst: Path, skip_suffixes=()) -> None:
    for p in src.rglob("*"):
        if not p.is_file() or p.suffix in skip_suffixes:
            continue
        q = dst / p.relative_to(src)
        q.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(p, q)


def add_prebuilt(out: Path) -> None:
    """Copy the host-built artifacts so the guest can skip the build."""
    ob = APEX / "src/9front/out"
    lib = out / "lib"
    lib.mkdir(parents=True, exist_ok=True)
    pairs = [("libap.a", "libap-local.a"),
             ("libbuiltins.a", "libbuiltins-local.a"),
             ("libcompat.a", "libcompat.a"),
             ("obj/plan9syscall6.o", "plan9syscall6.o"),
             ("obj/noteentry.o", "noteentry.o"),
             ("obj/compat-test.o", "compat-test.o")]
    for src, dst in pairs:
        shutil.copy(ob / src, lib / dst)
    print("prebuilt artifacts staged under lib/")


def main(out: Path, prebuilt: bool = False) -> None:
    shutil.rmtree(out, ignore_errors=True)
    for d in ("lib/clang/22/include", "include", "aarch64", "internal",
              "compat", "here", "ap", "rt"):
        (out / d).mkdir(parents=True, exist_ok=True)

    # clang's builtin headers (stddef.h, stdint.h, ...).
    hdr = LLVM / "clang/lib/Headers"
    for p in sorted(hdr.glob("*.h")):
        shutil.copy(p, out / "lib/clang/22/include" / p.name)

    # APEX headers and platform layer.
    copy_tree(APEX / "include", out / "include")
    copy_tree(APEX / "aarch64/include", out / "aarch64")
    copy_tree(APEX / "src/ap/internal", out / "internal")
    copy_tree(APEX / "src/9front/compat", out / "compat")

    # Build inputs that live next to the 9front port.
    for name in ("compat-test.c", "plan9syscall6.S", "noteentry.S",
                 "apex9front.ld", "crt_arch.h"):
        shutil.copy(APEX / "src/9front" / name, out / "here" / name)

    # APEX libc sources, with the object-name manifest.
    lines = []
    src = APEX / "src/ap"
    n = 0
    for d in AP_DIRS:
        (out / "ap" / d).mkdir(parents=True, exist_ok=True)
        for p in sorted((src / d).glob("*")):
            if not p.is_file() or p.suffix == ".o" or p.name in SKIP:
                continue
            shutil.copy(p, out / "ap" / d / p.name)
            if p.suffix == ".c":
                lines.append(f"{n:03d}-{p.stem} ap/{d}/{p.name}")
                n += 1
    (out / "ap" / "aarch64").mkdir(exist_ok=True)
    for p in sorted((src / "aarch64").glob("*.c")):
        shutil.copy(p, out / "ap" / "aarch64" / p.name)
        lines.append(f"{n:03d}-{p.stem} ap/aarch64/{p.name}")
        n += 1
    (out / "src.list").write_text("\n".join(lines) + "\n")

    # compiler-rt builtins, with their headers and .inc implementations.
    rt = LLVM / "compiler-rt/lib/builtins"
    rlines = []
    for i, name in enumerate(BUILTINS):
        p = rt / name
        q = out / "rt" / name
        q.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(p, q)
        rlines.append(f"rt-{i:03d}-{p.stem} rt/{name}")
    for pat in ("*.h", "*.inc"):
        for p in rt.glob(pat):
            shutil.copy(p, out / "rt" / p.name)
    for pat in ("*.h", "*.inc"):
        for p in (rt / "aarch64").glob(pat):
            shutil.copy(p, out / "rt/aarch64" / p.name)
    (out / "rt.list").write_text("\n".join(rlines) + "\n")

    # The wrapper source and the hosted-program link script.
    shutil.copy(HERE / "apex-clang.c", out / "apex-clang.c")
    script = (APEX / "src/9front/apex9front.ld").read_text()
    script += """
/* Libraries for a hosted APEX program, all built on 9front. */
GROUP(/shr/libap-local.a
      /shr/libcompat.a
      /shr/plan9syscall6.o
      /shr/noteentry.o
      /shr/libbuiltins-local.a)
"""
    (out / "hello.ld").write_text(script)

    if prebuilt:
        add_prebuilt(out)

    files = sum(1 for p in out.rglob("*") if p.is_file())
    print(f"{out}: {files} files, {n} libc sources, {len(BUILTINS)} builtins")
    print("load address for the second import: 0x79f9f000 "
          "(0x74000000 + 100265984)")


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--prebuilt"]
    if len(args) != 1:
        raise SystemExit(f"usage: {sys.argv[0]} [--prebuilt] <out-dir>")
    main(Path(args[0]), "--prebuilt" in sys.argv[1:])
