#!/usr/bin/env python3
"""Run the Dis runner on the infernode 64-bit VM under QEMU.

The runner is `/boot/disvm`; `/boot/hello.dis` and `/boot/spawn.dis`
are embedded in the boot image.  `hello.dis` proves a module loads and
prints.  `spawn.dis` starts two Dis threads that sleep different
periods: on the threaded runner both start during the main thread's
sleep and both finish, which is what makes a blocking syscall release
the interpreter to another VM thread.  A runner whose kproc is a no-op
prints the two "start" lines and "done" but never the "end" lines,
because the sleeps block the only VM and the process exits first.

    python3 util/arm64/test_dis.py
"""
from pathlib import Path
import argparse
import sys
import time

import pexpect

ROOT = Path(__file__).resolve().parents[2]
IMAGE = ROOT / "build/arm64-kernel/harvey.img"


def type_line(child: pexpect.spawn, line: str, delay: float = 0.02) -> None:
    for ch in line:
        child.send(ch)
        time.sleep(delay)
    child.send("\r\n")


def shell(child: pexpect.spawn, line: str, timeout: float = 120) -> str:
    child.timeout = timeout
    type_line(child, line)
    child.expect("\r\n% ", timeout=timeout)
    return child.before


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", type=Path, default=IMAGE)
    ap.add_argument("--log", type=Path,
                    default=Path("/tmp/opencode/dis-qemu.log"))
    ap.add_argument("--timeout", type=float, default=180)
    args = ap.parse_args()

    if not args.kernel.is_file():
        sys.exit(f"no kernel at {args.kernel}; run build_kernel.py first")

    command = (
        "qemu-system-aarch64 -machine virt -cpu cortex-a57 -m 512M "
        f"-smp 1 -nographic -monitor none -kernel {args.kernel}")
    args.log.parent.mkdir(parents=True, exist_ok=True)
    log = open(args.log, "w")
    child = pexpect.spawn(command, encoding="utf-8",
                          timeout=args.timeout, logfile=log)
    try:
        child.expect("HARVEY-ARM64 RC START", timeout=args.timeout)
        child.expect("% ", timeout=args.timeout)

        out = shell(child, "/boot/disvm /boot/hello.dis", args.timeout)
        sys.stdout.write(out)
        if "hello from Dis on Harvey" not in out:
            raise RuntimeError("hello.dis did not print its line")
        print("PASS: hello.dis")

        out = shell(child, "/boot/disvm /boot/spawn.dis", args.timeout)
        sys.stdout.write(out)
        for want in ("spawn: done", "spawn: worker 1 end",
                     "spawn: worker 2 end"):
            if want not in out:
                raise RuntimeError(f"spawn.dis did not print {want!r}")
        i1 = out.find("spawn: worker 1 start")
        i2 = out.find("spawn: worker 2 end")
        if i1 < 0 or i2 < 0 or i1 > i2:
            raise RuntimeError("spawn.dis did not run the threads "
                               "concurrently")
        print("PASS: spawn.dis (two VM threads)")
    except (pexpect.EOF, pexpect.TIMEOUT, RuntimeError) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        if child.before:
            sys.stderr.write(child.before)
        sys.exit(1)
    finally:
        try:
            child.sendcontrol("a")
            child.send("x")
        except (pexpect.EOF, OSError):
            pass


if __name__ == "__main__":
    main()
