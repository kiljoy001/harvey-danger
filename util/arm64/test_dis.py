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
    # The JavaScript engine, if build_v8.py has produced one: it is an
    # ordinary ELF served over 9P, not something baked into the image.
    # JavaScript apps (d8's sys binding), for the tests that run one.
    js = ROOT / "util/arm64/emu/js"
    if js.is_dir():
        (TREE / "js").mkdir(exist_ok=True)
        for src in sorted(js.glob("*.js")):
            shutil.copy(src, TREE / "js" / src.name)
    # The Dis runner itself, so /dis can be shown to hold executables too.
    runner = ROOT / "build/arm64-emu/disvm"
    if runner.is_file():
        shutil.copy(runner, TREE / "disvm")
        (TREE / "disvm").chmod(0o755)
    v8 = ROOT / "build/arm64-v8/d8"
    if v8.is_file():
        shutil.copy(v8, TREE / "d8")
        (TREE / "d8").chmod(0o755)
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


def qemu_command(kernel: Path, mount: bool, memory: str = "512M") -> list[str]:
    command = ["qemu-system-aarch64", "-machine", "virt",
               "-cpu", "cortex-a57", "-m", memory, "-smp", "1",
               "-nographic", "-monitor", "none"]
    if mount:
        command += NET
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
    ap.add_argument("--vm-mount", action="store_true",
                    help="mount /dis from inside disvm (its own 9P client) "
                         "instead of with the kernel's mount9")
    ap.add_argument("--port", type=int, default=0,
                    help="TCP port for the host 9P server (0: pick one)")
    ap.add_argument("--timeout", type=float, default=180)
    ap.add_argument("--setup", action="append", default=[],
                    help="rc command to run after the mount (repeatable)")
    ap.add_argument("--run", default=None,
                    help="run this guest command instead of /boot/disvm PROG")
    ap.add_argument("--no-cache", action="store_true",
                    help="mount /dis without MCACHE (mount9 -C)")
    ap.add_argument("--memory", default="512M",
                    help="guest RAM (V8 wants 2G: its heap reservation "
                         "fails below about a gigabyte)")
    ap.add_argument("--log", type=Path, default=Path("/tmp/opencode/dis-qemu.log"))
    args = ap.parse_args()

    if not args.kernel.is_file():
        sys.exit(f"no kernel at {args.kernel}; run build_kernel.py first")

    tree = stage_tree()
    server = None
    port = args.port
    if not args.no_mount:
        server, port, serverlog = start_host9p(tree, port)
    command = qemu_command(args.kernel, not args.no_mount, args.memory)
    args.log.parent.mkdir(parents=True, exist_ok=True)
    log = open(args.log, "w")
    child = pexpect.spawn(" ".join(command), encoding="utf-8",
                          timeout=args.timeout, logfile=log)
    ok = False
    try:
        child.expect("HARVEY-ARM64 RC START", timeout=args.timeout)
        child.expect("% ", timeout=args.timeout)
        if not args.no_mount:
            if not args.vm_mount:
                cache = "-C " if args.no_cache else ""
                out = shell(child, f"mount9 -b {cache}tcp!{HOST9P}!{port} /dis")
                if "mount:" in out:
                    raise RuntimeError("/dis mount failed:\n" + out)
                listing = shell(child, "ls /dis")
                if "ls.dis" not in listing:
                    raise RuntimeError("mounted /dis does not list "
                                       "ls.dis:\n" + listing)
        for line in args.setup:
            sys.stdout.write(shell(child, line))
        mount = ""
        if args.vm_mount and not args.no_mount:
            mount = f"-m tcp!{HOST9P}!{port}:/dis "
        if args.run is not None:
            out = shell(child, args.run, timeout=args.timeout)
        else:
            out = shell(child, f"/boot/disvm {mount}{args.prog}")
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
