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
import subprocess
import sys
import time

import pexpect

ROOT = Path(__file__).resolve().parents[2]
IMAGE = ROOT / "build/arm64-kernel/harvey.img"
TREE = ROOT / "build/arm64-dis/dis"
# QEMU's user-mode network, with the guest's default 192.168.2.248/24
# (the init configures ether0 and the interface at boot) and the host
# reachable at 192.168.2.2.
NET = ["-netdev", "user,id=n0,net=192.168.2.0/24,host=192.168.2.2",
       "-device", "virtio-net-device,netdev=n0",
       "-global", "virtio-mmio.force-legacy=false"]
HOST9P = "192.168.2.2"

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
    # The exercise modules, so a rebuilt test can be run from /dis
    # without rebuilding the kernel image.
    for src in sorted((ROOT / "util/arm64/emu/hello").glob("*.dis")):
        shutil.copy(src, TREE / src.name)
    return TREE


def start_host9p(tree: Path, port: int = 0):
    """Serve the staged tree over plain 9P2000/TCP; return (proc, port, log)."""
    logfile = open(ROOT / "build/arm64-dis/host9p.log", "w")
    proc = subprocess.Popen(
        [sys.executable, str(ROOT / "util/arm64/host9p.py"),
         "--root", str(tree), "--port", str(port), "--verbose"],
        stdout=subprocess.PIPE, stderr=logfile, text=True)
    line = proc.stdout.readline().strip()
    if "serving" not in line:
        proc.terminate()
        sys.exit(f"host9p did not start: {line!r}")
    print(line, flush=True)
    return proc, int(line.rsplit(":", 1)[1]), logfile


def qemu_command(kernel: Path, tree: Path, virtfs: bool) -> list[str]:
    command = ["qemu-system-aarch64", "-machine", "virt",
               "-cpu", "cortex-a57", "-m", "512M", "-smp", "1",
               "-nographic", "-monitor", "none"]
    command += NET
    if virtfs:
        # The kernel's init mounts the first controller at /n/host, so
        # the test gets a second one and lets mount9 -a pick a free one.
        command += ["-fsdev", f"local,id=host0,path={tree},"
                               "security_model=none",
                    "-device", "virtio-9p-device,fsdev=host0,mount_tag=host",
                    "-fsdev", f"local,id=dis0,path={tree},"
                              "security_model=none",
                    "-device", "virtio-9p-device,fsdev=dis0,mount_tag=dis"]
    command += ["-kernel", str(kernel)]
    return command


def type_line(child: pexpect.spawn, line: str, delay: float = 0.02) -> None:
    for ch in line:
        child.send(ch)
        time.sleep(delay)
    child.send("\r\n")


def shell(child: pexpect.spawn, line: str, timeout: float = 120) -> str:
    """Run a line at the rc prompt and return what it printed.

    rc's prompt is "% ", which also appears inside /boot/rcmain, so wait
    for it only where a prompt can be: at the start of a line.
    """
    child.timeout = timeout
    type_line(child, line)
    child.expect("\r\n% ", timeout=timeout)
    return child.before


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", type=Path, default=IMAGE)
    ap.add_argument("--prog", default="/dis/ls.dis",
                    help="module for /boot/disvm to run")
    ap.add_argument("--expect", default="done",
                    help="text the module must print")
    ap.add_argument("--no-mount", action="store_true",
                    help="do not mount /dis (runs the staged /boot modules)")
    ap.add_argument("--tcp", action="store_true",
                    help="mount /dis from host9p.py over TCP instead of "
                         "the virtio-9p device")
    ap.add_argument("--port", type=int, default=0,
                    help="TCP port for the host 9P server (0: pick one)")
    ap.add_argument("--timeout", type=float, default=180)
    ap.add_argument("--setup", action="append", default=[],
                    help="rc command to run after the mount (repeatable)")
    ap.add_argument("--log", type=Path, default=Path("/tmp/opencode/dis-qemu.log"))
    args = ap.parse_args()

    if not args.kernel.is_file():
        sys.exit(f"no kernel at {args.kernel}; run build_kernel.py first")

    tree = stage_tree()
    server = None
    port = args.port
    if args.tcp and not args.no_mount:
        server, port, serverlog = start_host9p(tree, port)
    command = qemu_command(args.kernel, tree,
                           not args.no_mount and not args.tcp)
    args.log.parent.mkdir(parents=True, exist_ok=True)
    log = open(args.log, "w")
    child = pexpect.spawn(" ".join(command), encoding="utf-8",
                          timeout=args.timeout, logfile=log)
    ok = False
    try:
        child.expect("HARVEY-ARM64 RC START", timeout=args.timeout)
        child.expect("% ", timeout=args.timeout)
        if not args.no_mount:
            # QEMU's server speaks 9P2000.L/.u; #9 converts to what
            # devmnt speaks (9P2000).  --tcp goes to host9p.py instead.
            if args.tcp:
                line = f"mount9 -b tcp!{HOST9P}!{port} /dis"
            else:
                line = "mount9 -a /dis"
            out = shell(child, line)
            if "mount:" in out:
                raise RuntimeError("/dis mount failed:\n" + out)
            listing = shell(child, "ls /dis")
            if "ls.dis" not in listing:
                raise RuntimeError("mounted /dis does not list ls.dis:\n" + listing)
        for line in args.setup:
            sys.stdout.write(shell(child, line))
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
        if server is not None:
            server.terminate()
            server.wait(timeout=5)

    print(f"{args.prog}: {'PASS' if ok else 'FAIL'} (transcript {args.log})")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
