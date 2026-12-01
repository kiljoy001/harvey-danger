#!/usr/bin/env python3
"""Build the ARMv7-A Harvey kernel for QEMU's 32-bit "virt" board.

Harvey has no 32-bit ARM kernel yet: this is the board-independent core
first (entry, MMU, PL011 console, GIC-400 and the ARM generic timer).
The shared port layer is expected to link against it next; for now the
image proves the arch layer boots with caches and interrupts enabled.

Usage:
    python3 util/arm/build_kernel.py [--out DIR]
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def mksys() -> Path:
    """mksys.py lives in the sibling 9vm repo; allow an override so this
    works from a git worktree outside ~/Repo."""
    explicit = os.environ.get("MKSYS")
    candidates = [
        Path(explicit) if explicit else None,
        ROOT.parent / "9vm/mksys.py",
        Path.home() / "Repo/9vm/mksys.py",
    ]
    for candidate in candidates:
        if candidate is not None and candidate.is_file():
            return candidate
    raise SystemExit("mksys.py not found; set MKSYS=/path/to/9vm/mksys.py")
ARCH = ROOT / "sys/src/9/arm"
DEFAULT_OUT = ROOT / "build/arm32-kernel"

CC = os.environ.get("ARM32_CC") or shutil.which("clang-23") or "clang"
LD = os.environ.get("ARM32_LD", "ld.lld")
OBJCOPY = os.environ.get("ARM32_OBJCOPY", "llvm-objcopy")
AR = os.environ.get("ARM32_AR", "llvm-ar")

CFLAGS = [
    "--target=armv7a-none-eabi",
    "-march=armv7-a",
    "-mfloat-abi=softfp",
    "-mfpu=vfpv3-d16",
    "-mno-unaligned-access",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-stack-protector",
    "-fno-pic",
    "-fno-pie",
    # Kernel code has no SIMD state of its own: a vector operation in an
    # interrupt handler would clobber the interrupted process's VFP
    # registers.  These match the flags libc and userland are built with.
    "-fno-vectorize",
    "-fno-slp-vectorize",
    "-fcommon",
    "-nostdlib",
    "-D__HARVEY__",
    "-O2",
    "-g",
    "-Wall",
    "-Wno-unused-parameter",
    "-I", str(ARCH),
    "-I", str(ROOT / "sys/src/9/port"),
    "-I", str(ROOT / "sys/src/9/ip"),
    "-I", str(ROOT / "sys/include"),
]

SOURCES = [
    "l.S", "context.S",
    "main.c", "start.c", "mmu.c", "arch.c", "div.c", "lock.c", "console.c",
    "mach.c", "platform.c", "qmalloc.c", "phys.c", "config.c", "procarch.c",
    "timer.c", "syscall.c", "elf32.c", "touch.c", "touchfs.c", "hwguard.c",
    "fdt.c", "devpnp.c", "rebootdl.c", "rebootdl_pure.c",
    "touchirq_pure.c", "usbpower_pure.c", "usbbringup_pure.c", "usbinit_pure.c",
    "usbgadget_pure.c", "usbenum_pure.c", "usbep0_pure.c", "usbgrx_pure.c", "usbgadget_hw.c",
]

# The touch diagnostic and the USB probe are not part of the default kernel:
# they are built only for the switch that runs them, so a plain image has no
# dead diag/probe text at all (not merely an unreferenced one).
PROBE_SOURCES = {
    "touchhw.c": ("ARM32TOUCHDIAG", "ARM32TESTTOUCHPOLL", "ARM32TESTTOUCHIRQ",
                  "ARM32TOUCH"),
    "touchhw_pure.c": ("ARM32TOUCHDIAG", "ARM32TESTTOUCHPOLL", "ARM32TESTTOUCHIRQ",
                       "ARM32TOUCH"),
    "usbprobe.c": ("ARM32USBPROBE",),
    "usbprobe_pure.c": ("ARM32USBPROBE",),
}
LIBC = ROOT / "sys/src/libc"


def run(cmd: list[str]) -> None:
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)


def build_klibc(out: Path) -> Path:
    """Kernel libc: the arch-neutral subset in libc/klibc.json."""
    objdir = out / "klibc"
    objdir.mkdir(parents=True, exist_ok=True)
    archive = out / "klibc.a"
    entries = json.loads((LIBC / "klibc.json").read_text())[0]["SourceFiles"]
    # port/lock.c is the userspace lock (it sleeps through semacquire);
    # the kernel provides lock/unlock in sys/src/9/arm/lock.c instead.
    entries = [name for name in entries if name != "port/lock.c"]

    def compile_one(name: str) -> Path:
        obj = objdir / (name.replace("/", "_") + ".o")
        cmd = [CC, *CFLAGS, "-I", str(LIBC), "-I", str(ROOT / "sys/include"),
               "-c", str(LIBC / name), "-o", str(obj)]
        subprocess.run(cmd, check=True, capture_output=True)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objects = list(pool.map(compile_one, entries))
    archive.unlink(missing_ok=True)
    subprocess.run([AR, "rcs", str(archive), *map(str, objects)], check=True)
    return archive


# Every port source that compiles for ARMv7, except the three that are
# architecture- or header-specific (devkprof, devregress, ethermii) and
# taslock.c, whose lock() is replaced by the simpler one in lock.c.
PORT_EXCLUDE = {
    "../port/devkprof.c",
    "../port/devregress.c",
    "../port/ethermii.c",
    "../port/taslock.c",
    # need crypto libraries or the embedded boot archive
    "../port/devcap.c",
    "../port/devssl.c",
    "../port/devtls.c",
}


def port_sources() -> list[str]:
    manifest = ROOT / "sys/src/9/port/port.json"
    entries = json.loads(manifest.read_text())[0]["SourceFiles"]
    return [name for name in entries if name not in PORT_EXCLUDE]


def build_port(out: Path) -> list[Path]:
    """The first slice of the shared kernel that the bring-up exercises."""
    objdir = out / "port"
    objdir.mkdir(parents=True, exist_ok=True)

    def compile_one(name: str) -> Path:
        source = ARCH / name
        obj = objdir / (name.replace("/", "_").replace("..", "") + ".o")
        subprocess.run([CC, *CFLAGS,
                        "-I", str(ROOT / "sys/src/9/port"),
                        "-I", str(ROOT / "sys/src/9/ip"),
                        "-I", str(ROOT / "sys/include"),
                        "-c", str(source), "-o", str(obj)],
                       check=True, capture_output=True)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        return list(pool.map(compile_one, port_sources()))


def build_userelf(out: Path, source: str, base: int, tag: str) -> Path:
    """Assemble, link and wrap one user ELF with .incbin."""
    obj = out / f"{tag}.o"
    subprocess.run([CC, *CFLAGS, "-c", str(ARCH / source),
                    "-o", str(obj)], check=True, capture_output=True)
    elf = out / f"{tag}.elf"
    subprocess.run([LD, "-nostdlib", "-static", "--no-pie",
                    "-z", "max-page-size=0x1000",
                    f"-Ttext={base:#x}", "-e", "_start",
                    "-o", str(elf), str(obj)], check=True)
    blob = out / f"{tag}_blob.S"
    blob.write_text(
        '\t.section .rodata.userinit, "a"\n'
        '\t.balign 4\n'
        f'\t.global arm32{tag}elf_start\n'
        f'\t.global arm32{tag}elf_end\n'
        f'arm32{tag}elf_start:\n'
        f'\t.incbin "{elf}"\n'
        f'arm32{tag}elf_end:\n')
    return blob


def cident(name: str) -> str:
    """Make a file name safe to use inside a generated C symbol."""
    return "".join(c if c.isalnum() else "_" for c in name)


def embed_userland(out: Path, directory: Path, enabled: bool | None) -> list[Path]:
    """Embed every program in directory into .rodata.userinit.

    Returns the assembly blob and the generated C registration file, or an
    empty list when embedding is off or the directory does not exist.  The
    generated C file defines the strong arm32registerbootfiles() that
    start.c calls (it is a weak symbol, so a kernel without userland keeps
    the built-in probe).
    """
    if enabled is False or os.environ.get("ARM32_NO_EMBED_USERLAND") == "1":
        print("ARM32 userland: embedding disabled")
        return []
    if not directory.is_dir():
        if enabled:
            raise SystemExit(f"ARM32 userland: {directory} does not exist")
        print(f"ARM32 userland: {directory} not present; using the built-in probe")
        return []

    programs = sorted(p for p in directory.iterdir()
                      if p.is_file() and not p.name.startswith("."))
    if not any(p.name == "init" for p in programs):
        raise SystemExit(f"ARM32 userland: {directory} has no 'init' program")
    # devroot's boot directory has room for Nbootfiles entries, one of
    # which is the directory entry itself.
    if len(programs) + 1 > 64:
        raise SystemExit(f"ARM32 userland: {len(programs)} programs exceed "
                         "devroot's boot-file table")

    asm = [
        "/* generated by util/arm/build_kernel.py -- do not edit */",
        '\t.section .rodata.userinit, "a"',
        "\t.balign 4",
    ]
    c = [
        "/* generated by util/arm/build_kernel.py -- do not edit */",
        '#include "u.h"',
        '#include "../port/lib.h"',
        '#include "mem.h"',
        '#include "dat.h"',
        '#include "fns.h"',
        "",
    ]
    for i, program in enumerate(programs):
        symbol = f"arm32usr{i}_{cident(program.name)}"
        path = str(program.resolve()).replace("\\", "\\\\").replace('"', '\\"')
        asm.extend([
            "\t.balign 4",
            f"\t.global {symbol}_start",
            f"\t.global {symbol}_end",
            f"{symbol}_start:",
            f'\t.incbin "{path}"',
            f"{symbol}_end:",
        ])
        c.append(f"extern u8 {symbol}_start[], {symbol}_end[];")
    c.append("")
    c.append("void")
    c.append("arm32registerbootfiles(void)")
    c.append("{")
    for i, program in enumerate(programs):
        symbol = f"arm32usr{i}_{cident(program.name)}"
        c.append(f'\taddbootfile("{program.name}", {symbol}_start,')
        c.append(f"\t\t{symbol}_end - {symbol}_start);")
    c.append("}")

    blob = out / "userland_blob.S"
    blob.write_text("\n".join(asm) + "\n")
    register = out / "userland_register.c"
    register.write_text("\n".join(c) + "\n")
    total = sum(p.stat().st_size for p in programs)
    print(f"ARM32 userland: embedding {len(programs)} programs "
          f"({total} bytes) from {directory}")
    return [blob, register]


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--board", default="virt", choices=["virt", "goyave"],
                        help="virt (QEMU) or goyave (SM-T113)")
    parser.add_argument("--userland-dir", type=Path,
                        default=ROOT / "build/arm32-user/bin",
                        help="userland programs to embed in the kernel")
    parser.add_argument("--embed-userland", dest="embed_userland",
                        action="store_true", default=None,
                        help="require and embed --userland-dir")
    parser.add_argument("--no-embed-userland", dest="embed_userland",
                        action="store_false",
                        help="do not embed userland programs")
    args = parser.parse_args()
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    for mode, name in (("errstr.h", "errstr.h"), ("sys.h", "sys.h"),
                       ("systab.c", "systab.c")):
        subprocess.run([sys.executable, str(mksys()),
                        f"-mode={mode}", "-o", str(out / name),
                        str(ROOT / "sys/src/sysconf.json")],
                       check=True, stdout=subprocess.DEVNULL)
    CFLAGS.extend(["-I", str(out)])
    if os.environ.get("ARM32DIAG") == "1":
        CFLAGS.append("-DARM32DIAG=1")
    if os.environ.get("ARM32DIAGSPIN") == "1":
        CFLAGS.append("-DARM32_DIAGSPIN=1")
    if os.environ.get("ARM32TESTINPUT") == "1":
        CFLAGS.append("-DARM32TESTINPUT=1")
    if os.environ.get("ARM32TOUCHDIAG") == "1":
        CFLAGS.append("-DARM32TOUCHDIAG=1")
    if os.environ.get("ARM32TESTPROF") == "1":
        CFLAGS.append("-DARM32TESTPROF=1")
    if os.environ.get("ARM32USBPROBE") == "1":
        CFLAGS.append("-DARM32USBPROBE=1")
    if os.environ.get("ARM32TESTGPIO") == "1":
        CFLAGS.append("-DARM32TESTGPIO=1")
    if os.environ.get("ARM32TESTPNPPKT") == "1":
        CFLAGS.append("-DARM32TESTPNPPKT=1")
    if os.environ.get("ARM32DEBUG") == "1":
        CFLAGS[:] = [f for f in CFLAGS if f != "-fno-stack-protector"]
        CFLAGS.extend(["-fstack-protector-strong", "-fsanitize=undefined", "-fno-sanitize=function",
                       "-fsanitize-recover=all", "-DARM32DEBUG=1"])
    if os.environ.get("ARM32TESTUBSAN") == "1":
        CFLAGS.append("-DARM32TESTUBSAN=1")
    if os.environ.get("ARM32TESTSTACK") == "1":
        CFLAGS.append("-DARM32TESTSTACK=1")
    if os.environ.get("ARM32TESTPOOL") == "1":
        CFLAGS.append("-DARM32TESTPOOL=1")
    if os.environ.get("ARM32TESTKSTACK") == "1":
        CFLAGS.append("-DARM32TESTKSTACK=1")
    if os.environ.get("ARM32KSTACKOFF"):
        CFLAGS.append("-DARM32KSTACKOFF=" + os.environ["ARM32KSTACKOFF"])
    if os.environ.get("ARM32FAULTDIAG") == "1":
        CFLAGS.append("-DARM32FAULTDIAG=1")
    if os.environ.get("ARM32TESTTODJUMP") == "1":
        CFLAGS.append("-DARM32TESTTODJUMP=1")
    if os.environ.get("ARM32TESTTOUCHIRQ") == "1":
        CFLAGS.append("-DARM32TESTTOUCHIRQ=1")
    if os.environ.get("ARM32TESTCONS") == "1":
        CFLAGS.append("-DARM32TESTCONS=1")
    if os.environ.get("ARM32TESTTOUCHPOLL") == "1":
        CFLAGS.append("-DARM32TESTTOUCHPOLL=1")
    if os.environ.get("ARM32TOUCH") == "1":
        CFLAGS.append("-DARM32TOUCH=1")
    if os.environ.get("ARM32TESTREBOOTDL") == "1" or \
       os.environ.get("ARM32REBOOTDLTEST") == "1":
        CFLAGS.append("-DARM32TESTREBOOTDL=1")
    if os.environ.get("ARM32NODOWNLOAD") == "1":
        CFLAGS.append("-DARM32NODOWNLOAD=1")
    if os.environ.get("ARM32TOUCHPOLL") == "1":
        CFLAGS.append("-DARM32TOUCHPOLL=1")
    if os.environ.get("ARM32WATCHDOG") == "1":
        CFLAGS.append("-DARM32WATCHDOG=1")
    if os.environ.get("ARM32TESTHANG") == "1":
        CFLAGS.append("-DARM32TESTHANG=1")
    if os.environ.get("ARM32USBNUM") == "1":
        CFLAGS.append("-DARM32USBNUM=1")
    if os.environ.get("ARM32USBGADGET") == "1":
        CFLAGS.append("-DARM32USBGADGET=1")
    guard = os.environ.get("ARM32TESTGUARD")
    if guard in ("1", "2"):
        CFLAGS.append(f"-DARM32TESTGUARD={guard}")

    # Board selection: the goyave parts live behind -DBOARD_GOYAVE and
    # the kernel links at the bootloader's load address.
    ldscript = ARCH / "kernel.ld"
    sources = list(SOURCES)
    if os.environ.get("ARM32DEBUG") == "1":
        sources.extend(["ubsan.c", "stackprot.c"])
    for name, switches in PROBE_SOURCES.items():
        if any(os.environ.get(s) == "1" for s in switches):
            sources.append(name)
    if args.board == "goyave":
        CFLAGS.append("-DBOARD_GOYAVE")
        sources.append("goyave.c")
        ldscript = out / "kernel-goyave.ld"
        ldscript.write_text(
            (ARCH / "kernel.ld").read_text().replace("0x40010000", "0x80008000"))

    blobs = [build_userelf(out, "userboot.S", 0x10000, "boot"),
             build_userelf(out, "userinit.S", 0x20000, "init")]
    generated = blobs + embed_userland(out, args.userland_dir,
                                       args.embed_userland)
    objects = []
    for name in sources + ["systab.c"]:
        source = out / name if name == "systab.c" else ARCH / name
        obj = out / (name.replace("/", "_") + ".o")
        run([CC, *CFLAGS, "-c", str(source), "-o", str(obj)])
        objects.append(obj)
    for path in generated:
        obj = out / (path.name.replace(".", "_") + ".o")
        run([CC, *CFLAGS, "-c", str(path), "-o", str(obj)])
        objects.append(obj)

    klibc = build_klibc(out)
    portobjs = build_port(out)
    elf = out / "harvey-arm32"
    run([LD, "-nostdlib", "-static", "-T", str(ldscript),
         "-z", "max-page-size=0x1000", "-o", str(elf),
         *map(str, objects), *map(str, portobjs), str(klibc)])

    # A flat binary is handy for boards whose loaders do not parse ELF.
    binfile = out / "harvey-arm32.bin"
    run([OBJCOPY, "-O", "binary", str(elf), str(binfile)])
    print(f"ARMv7 kernel: {elf}")


if __name__ == "__main__":
    main()
