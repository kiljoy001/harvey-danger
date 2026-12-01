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
    # Start the service first, then send one short line per command.  The
    # merged userland has no `sleep`, and a single ~400-character line
    # overflows the console input buffer: everything after `present` was
    # lost.  The pacing is also what the board needs.
    send = [(50.0, "/boot/gpufs -f &\n"),
            (54.0, "mkdir /mnt/fb\n"),
            (55.0, "mount /srv/gpu /mnt/fb\n"),
            (56.0, "echo quadtest > /mnt/fb/ctl\n"),
            # The blended quad's ctl syntax parses without a GPU: the
            # handler prints the request before it fails to power on.
            (58.0, "echo quad 10 10 64 64 0x80ff0000 blend 0xff0000ff "
                   "> /mnt/fb/ctl\n"),
            (59.0, "echo quadtex 20 30 128 128 27 11 37 21 "
                   "> /mnt/fb/ctl\n"),
            (60.0, "echo surface 128 128 > /mnt/fb/ctl\n"),
            (61.0, "echo present > /mnt/fb/ctl\n"),
            (62.0, "echo dmatest > /mnt/fb/ctl\n"),
            (63.0, "echo fbdump > /mnt/fb/ctl\n"),
            # the marker must not appear in the line rc echoes back, or the
            # transcript is complete before the command has run
            (64.0, "echo 'GPUFS-CTL''-DONE'\n")]
    transcript = boot_until(command, "GPUFS-CTL-DONE", idle=120, total=300,
                            limit=4 * 1024 * 1024, send=send)
    log = out / "boot.log"
    log.write_text(transcript)

    fails = []
    if "gpufs: quadtest" not in transcript:
        fails.append("quadtest did not run (no 'gpufs: quadtest' line)")
    # A swallowed quadtest runs the quad handler with strtoul("test") = 0 and
    # prints the default coordinates; a real quad command must not look like
    # that.
    if "gpufs: ctl quad 0,0 64 x 64 0xff0000ff" in transcript:
        fails.append("the quad handler swallowed quadtest ('ctl quad 0,0')")
    if ("gpufs: ctl quad 10,10 64 x 64 0x80ff0000 -> 0x80ff0000 "
            "blend over 0xff0000ff") not in transcript:
        fails.append("the blended quad's ctl syntax did not parse")
    if ("gpufs: ctl quadtex 20,30 128 x 128 src 27,11 10x10"
            not in transcript):
        fails.append("the textured quad's ctl syntax did not parse")
    if "gpufs: ctl surface 128x128" not in transcript:
        fails.append("the off-screen surface's ctl syntax did not parse")
    if "gpufs: ctl present" not in transcript:
        fails.append("the display handoff's ctl syntax did not parse")
    if "gpufs: dmatest PASS after 24 draws" not in transcript:
        fails.append("the draw path's mappings did not survive 24 draws")
    if "gpufs: fbdump" not in transcript:
        fails.append("fbdump did not run")
    if fails:
        raise SystemExit("gpufs ctl dispatch failed:\n  " +
                         "\n  ".join(fails) + f"\nsee {log}")
    print(f"gpufs ctl dispatch PASS: {log}")


if __name__ == "__main__":
    sys.exit(main())
