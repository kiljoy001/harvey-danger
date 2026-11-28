#!/usr/bin/env python3
"""Build vp98: V8 behind a 9P server.

The binary is an APEX program for 9front/amd64.  It links the V8 static
library (v8_monolith, built by util/v8/build-v8.py), libc++ and the APEX
runtime, using the same compile flags GN gives d8 so the public headers
see the same configuration.

    python3 util/v8/vp98/build.py
    python3 util/v8/vp98/build.py --v8 ~/Repo/v8 --out ~/Repo/v8/out/harvey-x64

The result is build/vp98/vp98.elf.
"""
import argparse
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
HARVEY = HERE.parents[2]
DEFAULT_V8 = Path(os.environ.get("V8", str(HARVEY.parent / "v8")))


def d8_compile_flags(out_dir: Path) -> list[str]:
    """Take the flags GN uses for d8.o, minus dependency/output options."""
    ninja = shutil.which("ninja")
    if ninja is None:
        sys.exit("ninja not found (depot_tools on PATH?)")
    line = subprocess.check_output(
        [ninja, "-C", str(out_dir), "-t", "commands", "obj/d8/d8.o"],
        text=True).strip().splitlines()[-1]
    args = shlex.split(line)

    i = 0
    while i < len(args) and "clang" not in Path(args[i]).name:
        i += 1
    if i == len(args):
        sys.exit("could not find the compiler in the d8 compile command")
    i += 1

    flags = []
    while i < len(args):
        a = args[i]
        if a == "-c":
            break
        if a in ("-o", "-MF"):
            i += 2
            continue
        if a in ("-MD", "-MMD"):
            i += 1
            continue
        if a.endswith(".cc") or a.endswith(".o") or a.endswith(".d"):
            i += 1
            continue
        flags.append(a)
        i += 1
    return flags


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--v8", default=str(DEFAULT_V8))
    ap.add_argument("--out", default=None, help="V8 out directory")
    ap.add_argument("--cc", default=None, help="x86_64-clang++ driver")
    ap.add_argument("--platform", default="plan9front",
                    choices=("plan9front", "harvey"),
                    help="runtime to link (default plan9front)")
    ap.add_argument("-o", "--output", default=None,
                    help="ELF path (default build/vp98/vp98.elf)")
    args = ap.parse_args()

    v8 = Path(args.v8).resolve()
    out_dir = Path(args.out).resolve() if args.out else v8 / "out/harvey-x64"
    cc = Path(args.cc) if args.cc else HARVEY / "util/amd64/x86_64-clang++"
    monolith = out_dir / "obj/libv8_monolith.a"
    if not monolith.is_file():
        sys.exit(f"{monolith} missing; build the target 'v8_monolith' first")

    build = HARVEY / "build/vp98"
    build.mkdir(parents=True, exist_ok=True)
    if args.output:
        elf = Path(args.output)
    elif args.platform == "harvey":
        elf = build / "vp98-harvey.elf"
    else:
        elf = build / "vp98.elf"
    elf.parent.mkdir(parents=True, exist_ok=True)

    flags = d8_compile_flags(out_dir)

    if args.platform == "harvey":
        # Harvey/9vm: clang-built libc and APEX runtime, Harvey crt, and
        # the Harvey libc++ archive (no PLAN9FRONT pthread shim).
        vp98obj = build / "vp98-harvey.o"
        subprocess.run([str(cc), *flags, "-c", str(HERE / "vp98.cc"),
                        "-o", str(vp98obj)], cwd=out_dir, check=True)

        apex = HARVEY / "apex"
        libdir = HARVEY / "build/libcxx/lib"
        cxx = os.environ.get("VP98_CXX", "/usr/local/bin/clang++")

        # The prebuilt Harvey libap predates the current src/ap C sources.
        # Build the missing C pieces from the same tree; a full fresh
        # Harvey libap build would make this unnecessary.
        sup = build / "hsupp"
        sup.mkdir(parents=True, exist_ok=True)

        # libap.a's POSIX bind() shadows the Plan 9 bind() in libc.a.
        # Take the kernel syscall stub from the archive and rename it, so
        # the namespace setup calls the kernel entry point.
        bindobj = sup / "p9bind.o"
        ar = os.environ.get("VP98_AR", "/usr/local/bin/llvm-ar")
        objcopy = os.environ.get("VP98_OBJCOPY",
                                 "/usr/local/bin/llvm-objcopy")
        subprocess.run([ar, "x", str(HARVEY / "build/libc.a"),
                        "9syscall_bind.o"], cwd=sup, check=True)
        subprocess.run([objcopy, "--redefine-sym", "bind=p9bind",
                        str(sup / "9syscall_bind.o"), str(bindobj)],
                       check=True)
        cflags = [
            "--target=x86_64-unknown-linux-elf", "-ffreestanding",
            "-fno-builtin", "-fno-stack-protector", "-fcommon",
            "-nostdlibinc", "-O2", "-g", "-funwind-tables",
            "-D_SUSV2_SOURCE", "-D_POSIX_SOURCE", "-D_LIMITS_EXTENSION",
            "-D_GNU_SOURCE", "-DHARVEY", "-D_PLAN9_SOURCE",
            "-D_BSD_EXTENSION", "-DIEEE_8087", "-mno-red-zone",
            f"-I{HARVEY / 'apex' / 'include'}",
            f"-I{HARVEY / 'apex' / 'amd64' / 'include'}",
            f"-I{HARVEY / 'apex' / 'src' / 'ap' / 'internal'}",
        ]
        support = []
        hsources = {
            "harveysupp": HERE / "harvey" / "harveysupp.c",
            "mathsupp": HERE / "harvey" / "mathsupp.c",
            "ncpu": HARVEY / "apex/src/ap/plan9/ncpu.c",
            "malloc": HARVEY / "apex/src/ap/plan9/malloc.c",
            "linuxcompat": HARVEY / "apex/src/ap/posix/linuxcompat.c",
            "sysconf": HARVEY / "apex/src/ap/posix/sysconf.c",
            "nextafter": HARVEY / "apex/src/ap/math/nextafter.c",
        }
        for name, src in hsources.items():
            hobj = sup / f"{name}.o"
            subprocess.run([os.environ.get("VP98_CLANG",
                            "/usr/local/bin/clang"), *cflags, "-c",
                            str(src), "-o", str(hobj)], check=True)
            support.append(hobj)

        cmd = [
            cxx, "-target", "x86_64-unknown-linux-elf",
            "-fuse-ld=lld", "-static", "-nostdlib",
            "-Wl,-z,max-page-size=0x200000",
            str(apex / "amd64/lib/crt0.o"),
            str(apex / "amd64/lib/crti.o"),
            str(vp98obj),
            str(bindobj),
            *map(str, support),
            str(monolith),
            str(libdir / "libc++.a"),
            str(libdir / "libunwind.a"),
            str(apex / "amd64/lib/libcxxabi.a"),
            str(apex / "amd64/lib/libap.a"),
            str(HARVEY / "build/libc.a"),
            str(apex / "amd64/lib/crtn.o"),
            "-o", str(elf),
        ]
        print("+", " ".join(shlex.quote(c) for c in cmd[:8]), "...", elf)
        subprocess.run(cmd, cwd=out_dir, check=True)
        print(f"built {elf} ({elf.stat().st_size} bytes)")
        return

    # 9front: the libc is 6c-built, so vp98.cc keeps the native syscall
    # path and the driver links the 9front APEX runtime.
    cmd = [str(cc), "-DPLAN9FRONT", *flags, str(HERE / "vp98.cc"),
           str(monolith), "-o", str(elf)]
    print("+", " ".join(shlex.quote(c) for c in cmd[:6]), "...", elf)
    subprocess.run(cmd, cwd=out_dir, check=True)
    print(f"built {elf} ({elf.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
