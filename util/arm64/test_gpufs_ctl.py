#!/usr/bin/env python3
"""Check gpufs's ctl dispatch without a GPU.

The ctl handler used to match "quad" as a prefix, so `echo quadtest > ctl`
ran the quad handler and the self-check never started.  This boots the
arm64 image under QEMU, starts `gpufs -f` (no GPU claimed), and sends both
commands: the transcript must show quadtest's own banner or its "no
scanout buffer" line, must not show the quad handler's "ctl quad" line,
and must show fbdump's line.

Supply the kernel image with --kernel.
"""
import argparse
import re
from pathlib import Path
import shutil
import subprocess
import sys

import build_userland
from test_virt import boot_until


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kernel", type=Path, required=True)
    ap.add_argument("--out", type=Path,
                    default=build_userland.ROOT / "build/arm64-gpufs-ctl")
    args = ap.parse_args()
    if shutil.which("qemu-system-aarch64") is None:
        raise SystemExit("qemu-system-aarch64 is required")
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    command = ["qemu-system-aarch64", "-machine", "virt", "-cpu",
               "cortex-a55", "-m", "512M", "-nographic", "-monitor",
               "none", "-kernel", str(args.kernel)]
    send = [(50.0,
             "/boot/gpufs -f & sleep 2; mkdir /mnt/fb; "
             "mount /srv/gpu /mnt/fb; "
             "echo quadtest > /mnt/fb/ctl; "
             "echo fbdump > /mnt/fb/ctl; "
             # the marker must not appear in the line rc echoes back, or the
             # transcript is complete before the command has run
             "echo 'GPUFS-CTL''-DONE'\n")]
    transcript = boot_until(command, "GPUFS-CTL-DONE", idle=45, total=180,
                            limit=4 * 1024 * 1024, send=send)
    log = out / "boot.log"
    log.write_text(transcript)

    fails = []
    if "gpufs: quadtest" not in transcript:
        fails.append("quadtest did not run (no 'gpufs: quadtest' line)")
    # "gpufs: ctl quad" is a prefix of "gpufs: ctl quadtest": the swallowed
    # case prints the handler's coordinates after it.
    if re.search(r"gpufs: ctl quad \d", transcript):
        fails.append("the quad handler swallowed quadtest ('ctl quad <x>')")
    if "gpufs: fbdump" not in transcript:
        fails.append("fbdump did not run")
    if fails:
        raise SystemExit("gpufs ctl dispatch failed:\n  " +
                         "\n  ".join(fails) + f"\nsee {log}")
    print(f"gpufs ctl dispatch PASS: {log}")


if __name__ == "__main__":
    sys.exit(main())
