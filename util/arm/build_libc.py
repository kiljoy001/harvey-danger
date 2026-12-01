#!/usr/bin/env python3
"""Cross-build Harvey libc for 32-bit ARMv7-A."""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
LIBC = ROOT / "sys/src/libc"
OUT = Path(os.environ.get("ARM32_LIBC_OUT", ROOT / "build/arm32-libc"))
CC = os.environ.get("ARM32_CC") or shutil.which("clang-23") or "clang"
AR = os.environ.get("ARM32_AR") or shutil.which("llvm-ar-23") or "llvm-ar"


def mksys() -> Path:
    explicit = os.environ.get("MKSYS")
    for cand in (Path(explicit) if explicit else None,
                 ROOT.parent / "9vm/mksys.py",
                 Path.home() / "Repo/9vm/mksys.py"):
        if cand is not None and cand.is_file():
            return cand
    raise SystemExit("mksys.py not found; set MKSYS=/path/to/9vm/mksys.py")


def configured_sources() -> list[Path]:
    common = json.loads((LIBC / "libc.json").read_text())[0]["SourceFiles"]
    arch = json.loads((LIBC / "arm/build.json").read_text())[0]["SourceFiles"]
    sources = [LIBC / name for name in common if not name.startswith("9syscall/")]
    sources.extend(LIBC / name.replace("$ARCH", "arm") for name in arch)
    missing = [s for s in sources if not s.exists()]
    if missing:
        raise RuntimeError(f"missing libc sources: {', '.join(map(str, missing))}")
    return sources


def main() -> None:
    objects = OUT / "objects"
    wrappers = OUT / "9syscall"
    objects.mkdir(parents=True, exist_ok=True)
    wrappers.mkdir(parents=True, exist_ok=True)

    subprocess.run([
        sys.executable, str(mksys()),
        "-mode=syscallfiles", "-arch=arm", "-o", str(wrappers),
        str(ROOT / "sys/src/sysconf.json"),
    ], check=True, stdout=subprocess.DEVNULL)

    sources = configured_sources() + sorted(wrappers.glob("*.s"))
    flags = [
        "--target=armv7a-none-eabi",
        "-march=armv7-a",
        "-mfloat-abi=softfp",
        "-mfpu=vfpv3-d16",
        "-mno-unaligned-access",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-stack-protector",
        "-fno-unwind-tables",
        "-fno-asynchronous-unwind-tables",
        "-fno-vectorize",
        "-fno-slp-vectorize",
        "-fcommon",
        "-O2",
        "-g",
        "-D__HARVEY__",
        "-Wall",
        "-Wno-parentheses",
        "-Wno-missing-braces",
        "-Wno-unknown-pragmas",
        "-Wno-unused-function",
        "-Wno-unused-variable",
    ]
    for include in (ROOT / "arm/include", ROOT / "sys/include", LIBC, wrappers):
        flags.extend(("-I", str(include)))

    def compile_one(item: tuple[int, Path]) -> tuple[Path, str | None]:
        idx, src = item
        obj = objects / f"{idx:03d}-{src.parent.name}-{src.stem}.o"
        proc = subprocess.run([CC, *flags, "-c", str(src), "-o", str(obj)],
                              capture_output=True, text=True)
        if proc.returncode != 0:
            return obj, f"{src.relative_to(ROOT)}:\n{proc.stderr}"
        return obj, None

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(compile_one, enumerate(sources)))

    failures = [err for _, err in results if err is not None]
    if failures:
        print(f"ARM32 libc compile: {len(results) - len(failures)} passed, {len(failures)} failed")
        for err in failures[:10]:
            print(err)
        raise SystemExit(1)

    built = [obj for obj, _ in results]
    archive = OUT / "libc.a"
    archive.unlink(missing_ok=True)
    subprocess.run([AR, "rcs", str(archive), *map(str, built)], check=True)
    print(f"ARM32 libc: {len(built)} objects PASS -> {archive}")


if __name__ == "__main__":
    main()
