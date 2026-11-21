#!/usr/bin/env python3
"""Run a canonical 32-bit Dis module with /dis mounted over virtio-9p.

QEMU exports a host directory to the guest's virtio-9p device; the
kernel's #9 client (dev9p.c) turns it into a 9P channel, and `mount -M
9` puts it at /dis.  The stock purgatorio modules then load each other
by their absolute /dis/... paths, unchanged.

    python3 util/arm64/test_dis.py --prog /boot/test20.dis \\
        --expect "t20 done"

The tree served at /dis is staged from the .dis files committed under
util/arm64/emu (cmd for the commands, dis/lib for the libraries), so
this needs no purgatorio checkout.
"""

from pathlib import Path
import argparse
import shutil
import sys
import time

import pexpect

ROOT = Path(__file__).resolve().parents[2]
IMAGE = ROOT / "build/arm64-kernel/harvey.img"
TAG = "host9p"
TREE = ROOT / "build/arm64-dis/dis"

COMMANDS = ("ls", "echo", "cat", "wc", "date")
LIBS = ("bufio", "readdir", "string", "arg", "daytime")


def stage_tree() -> Path:
    """A /dis tree: commands at the root, libraries under lib/."""
    if TREE.exists():
        shutil.rmtree(TREE)
    (TREE / "lib").mkdir(parents=True)
    for name in COMMANDS:
        src = ROOT / "util/arm64/emu/cmd" / (name + ".dis")
        if not src.is_file():
            sys.exit(f"missing {src}")
        shutil.copy(src, TREE / (name + ".dis"))
    for name in LIBS:
        src = ROOT / "util/arm64/emu/dis/lib" / (name + ".dis")
        if not src.is_file():
            sys.exit(f"missing {src}")
        shutil.copy(src, TREE / "lib" / (name + ".dis"))
    return TREE


def qemu_command(kernel: Path, tree: Path, mount: bool) -> list[str]:
    command = ["qemu-system-aarch64", "-machine", "virt",
               "-cpu", "cortex-a57", "-m", "512M", "-smp", "1",
               "-nographic", "-monitor", "none"]
    if mount:
        command += ["-fsdev",
                    f"local,id=fs0,path={tree},security_model=none,readonly=on",
                    "-device", f"virtio-9p-device,fsdev=fs0,mount_tag={TAG}"]
    command += ["-kernel", str(kernel)]
    return command


def type_line(child: pexpect.spawn, line: str, delay: float = 0.02) -> None:
    for ch in line:
        child.send(ch)
        time.sleep(delay)
    child.send("\r\n")


def shell(child: pexpect.spawn, line: str, timeout: float = 120) -> str:
    """Run a line at the rc prompt and return what it printed."""
    child.timeout = timeout
    type_line(child, line)
    child.expect("% ", timeout=timeout)
    return child.before


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", type=Path, default=IMAGE)
    ap.add_argument("--prog", default="/dis/ls.dis",
                    help="module for /boot/disvm to run")
    ap.add_argument("--expect", default="done",
                    help="text the module must print")
    ap.add_argument("--no-mount", action="store_true",
                    help="boot without the 9P device (staged /boot modules)")
    ap.add_argument("--timeout", type=float, default=180)
    ap.add_argument("--log", type=Path, default=Path("/tmp/opencode/dis-qemu.log"))
    args = ap.parse_args()

    if not args.kernel.is_file():
        sys.exit(f"no kernel at {args.kernel}; run build_kernel.py first")

    tree = stage_tree()
    command = qemu_command(args.kernel, tree, not args.no_mount)
    args.log.parent.mkdir(parents=True, exist_ok=True)
    log = open(args.log, "w")
    child = pexpect.spawn(" ".join(command), encoding="utf-8",
                          timeout=args.timeout, logfile=log)
    ok = False
    try:
        child.expect("HARVEY-ARM64 RC START", timeout=args.timeout)
        child.expect("% ", timeout=args.timeout)
        if not args.no_mount:
            out = shell(child, f"mount -n -M 9 /dev/null /dis {TAG}")
            if "mount:" in out:
                raise RuntimeError("/dis mount failed:\n" + out)
            listing = shell(child, "ls /dis")
            if "ls.dis" not in listing:
                raise RuntimeError("mounted /dis does not list ls.dis:\n" + listing)
        out = shell(child, f"/boot/disvm {args.prog}")
        sys.stdout.write(out)
        if args.expect not in out:
            raise RuntimeError(f"module did not print {args.expect!r}")
        ok = True
    except (pexpect.EOF, pexpect.TIMEOUT, RuntimeError) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        if child.before:
            sys.stderr.write(child.before)
    finally:
        try:
            child.sendcontrol("a")
            child.send("x")
        except (pexpect.EOF, OSError):
            pass
        child.close(force=True)
        log.close()

    print(f"{args.prog}: {'PASS' if ok else 'FAIL'} (transcript {args.log})")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
