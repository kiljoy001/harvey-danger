#!/usr/bin/env python3
"""Prove that an interrupt cannot change the EL0 entry address.

`arm64enteruser` is the one-shot EL0 entry used by the boot processes.  It
programs ELR_EL1 with the user entry and then eret's.  `initprocess` calls
it with interrupts enabled (`spllo`), so a timer interrupt taken between the
two is handled at EL1: the IRQ vector saves/restores ELR_EL1 around the
handler and leaves ELR_EL1 pointing at the interrupted kernel instruction.
The final eret then enters EL0 at a kernel address, and the boot process
dies with an instruction abort ("no segment", pc inside `arm64enteruser`).

This test builds a kernel with a `wfi` in that window
(`ARM64_TEST_USERENTRY_WINDOW`), which makes the interrupt deterministic,
and requires the machine to reach `HARVEY-ARM64 RC START`.  Before the mask
was added the boot panicked at `FILE-EXEC START`; after it the same wfi is
harmless because interrupts are masked at EL1 and the user PSTATE still
enables them at EL0.

    util/arm64/test_userentry_irq.py [--userland-dir build/arm64-kernel]
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from test_virt import boot_until


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--userland-dir", type=Path,
                    default=ROOT / "build/arm64-kernel",
                    help="directory holding the generated userland.h and "
                         "userprobe.h")
    ap.add_argument("--out", type=Path,
                    default=ROOT / "build/arm64-userentry-window")
    args = ap.parse_args()

    if shutil.which("qemu-system-aarch64") is None:
        raise SystemExit("qemu-system-aarch64 is required")
    args.out.mkdir(parents=True, exist_ok=True)
    # build_kernel.py includes these; reuse the ones the image was built
    # with rather than regenerating a 190 MB header.
    for name in ("userland.h", "userprobe.h"):
        src = args.userland_dir / name
        if not src.is_file():
            raise SystemExit(f"missing {src}; build the userland first")
        dst = args.out / name
        if (not dst.is_file() or dst.stat().st_size != src.stat().st_size
                or dst.stat().st_mtime < src.stat().st_mtime):
            shutil.copyfile(src, dst)

    env = dict(os.environ,
               ARM64_KERNEL_OUT=str(args.out),
               ARM64_REUSE_USERLAND="1",
               ARM64_TEST_USERENTRY_WINDOW="1")
    subprocess.run([sys.executable, str(HERE / "build_kernel.py")],
                   env=env, check=True)
    image = args.out / "harvey.img"

    command = ["qemu-system-aarch64", "-machine", "virt", "-cpu",
               "cortex-a55", "-m", "512M", "-nographic", "-monitor",
               "none", "-kernel", str(image)]
    transcript = boot_until(command, "HARVEY-ARM64 RC START",
                            idle=30, total=240, limit=4 * 1024 * 1024)
    (args.out / "boot.log").write_text(transcript)

    fails = []
    if "HARVEY-ARM64 RC START" not in transcript:
        fails.append("the machine did not reach RC START")
    for bad in ("user fault pid 4", "boot process died", "panic:"):
        if bad in transcript:
            fails.append(f"boot panicked ({bad})")
    if fails:
        print("user-entry interrupt test FAILED:\n  " + "\n  ".join(fails))
        print(f"log: {args.out / 'boot.log'}")
        raise SystemExit(1)
    print(f"user-entry interrupt test PASS: {args.out / 'boot.log'}")


if __name__ == "__main__":
    main()
