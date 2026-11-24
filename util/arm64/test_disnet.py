#!/usr/bin/env python3
"""Exercise Sys->dial, stream, announce and listen against a host peer.

The guest comes up on QEMU's user network at 192.168.2.248/24 with the
host at 192.168.2.2 (the init configures ether0).  Two scenarios:

  --mode dial    the guest dials the host at 192.168.2.2:7777; the peer
                 sends a line, waits for a line, then sends another and
                 closes, and the module splices the rest into a pipe
                 with Sys->stream.

  --mode listen  the guest announces tcp!*!6666 and listens; QEMU
                 forwards a host port to it, and the peer connects,
                 sends a line and reads the reply.

    python3 util/arm64/test_disnet.py --mode dial \\
        --prog /boot/test21.dis --expect "t21 done"
"""

from pathlib import Path
import argparse
import socket
import sys
import threading
import time

import pexpect

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_dis import (HOST9P, IMAGE, ROOT, shell, stage_tree,  # noqa: E402
                      start_host9p)

GUEST_DIAL_PORT = 7777      # the module dials 192.168.2.2:7777
GUEST_LISTEN_PORT = 6666    # the module announces tcp!*!6666
GUEST_LOAD_PORT = 6668      # test24 announces tcp!*!6668
GUEST_EXPORT_PORT = 6667    # test27 announces tcp!*!6667
EXPORT_FWD_PORT = 6767      # and dials 192.168.2.2!6767, back to itself
LOAD_CONNS = 4              # test24 accepts four at once
LOAD_BODY = 32768           # bytes each peer sends, per test24's Nconn*Body
STREAM_BODY = 512 * 1024    # test25's Total


def free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def recv_until(conn: socket.socket, marker: bytes, limit: int = 4096) -> bytes:
    buf = b""
    conn.settimeout(5)
    try:
        while marker not in buf and len(buf) < limit:
            chunk = conn.recv(256)
            if not chunk:
                break
            buf += chunk
    except (socket.timeout, OSError):
        pass
    return buf


def dial_peer(results: dict) -> None:
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind(("127.0.0.1", GUEST_DIAL_PORT))
    except OSError as e:
        results["error"] = f"cannot listen on {GUEST_DIAL_PORT}: {e}"
        return
    srv.listen(1)
    srv.settimeout(120)
    try:
        conn, _ = srv.accept()
    except socket.timeout:
        results["error"] = "peer: no dial from the guest"
        srv.close()
        return
    print("peer: accepted", flush=True)
    conn.sendall(b"pong\n")
    print("peer: sent pong", flush=True)
    results["ping"] = recv_until(conn, b"ping\n")
    print(f"peer: got {results['ping']!r}", flush=True)
    conn.sendall(b"stream-data\n")
    conn.close()
    srv.close()
    print("peer: closed", flush=True)


def listen_peer(port: int, results: dict) -> None:
    # QEMU's hostfwd completes the host-side handshake before the guest
    # listens and then resets, so retry until the guest answers.
    end = time.time() + 120
    attempt = 0
    while time.time() < end:
        attempt += 1
        try:
            conn = socket.create_connection(("127.0.0.1", port), timeout=2)
        except OSError:
            time.sleep(0.3)
            continue
        conn.sendall(b"hello guest\n")
        reply = recv_until(conn, b"hello host\n")
        conn.close()
        print(f"peer: attempt {attempt} got {reply!r}", flush=True)
        if reply:
            results["reply"] = reply
            return
        time.sleep(0.4)
    results["error"] = "peer: the guest never answered on its listener"


def stream_peer(results: dict) -> None:
    """The other end of test25: 512K of a known pattern, then close."""
    body = bytes(((i * 7 + 13) & 0xFF) for i in range(STREAM_BODY))
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind(("127.0.0.1", GUEST_DIAL_PORT))
    except OSError as e:
        results["error"] = f"cannot listen on {GUEST_DIAL_PORT}: {e}"
        return
    srv.listen(1)
    srv.settimeout(120)
    try:
        conn, _ = srv.accept()
    except socket.timeout:
        results["error"] = "peer: no dial from the guest"
        srv.close()
        return
    print("peer: accepted", flush=True)
    conn.sendall(body)
    conn.close()
    srv.close()
    results["sent"] = len(body)
    print(f"peer: sent {len(body)}", flush=True)


def load_conn(idx: int, port: int, results: dict) -> None:
    """One of test24's four simultaneous peers.

    The connections are made while the guest is still accepting and
    relaying the others, so this exercises the listen queue and several
    Sys->stream copies at once.
    """
    body = bytes(((idx * 37) + i) & 0xFF for i in range(LOAD_BODY))
    end = time.time() + 120
    while time.time() < end:
        try:
            conn = socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(0.2)
            continue
        try:
            conn.sendall(body)
            conn.shutdown(socket.SHUT_WR)
            while conn.recv(4096):
                pass
        except OSError:
            pass
        conn.close()
        results[idx] = len(body)
        print(f"peer: conn {idx} sent {len(body)}", flush=True)
        return
    results["error"] = f"peer: conn {idx} never connected"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode",
                    choices=("dial", "listen", "load", "stream", "export"),
                    required=True)
    ap.add_argument("--prog", required=True)
    ap.add_argument("--expect", default="done")
    ap.add_argument("--kernel", type=Path, default=IMAGE)
    ap.add_argument("--timeout", type=float, default=180)
    ap.add_argument("--log", type=Path,
                    default=Path("/tmp/opencode/disnet-qemu.log"))
    ap.add_argument("--dis-mount", action="store_true",
                    help="mount the staged tree on /dis over TCP first")
    ap.add_argument("--setup", action="append", default=[],
                    help="rc command to run before the module (repeatable)")
    args = ap.parse_args()

    tree = stage_tree()
    server = None
    if args.dis_mount:
        server, port, serverlog = start_host9p(tree)
    results: dict = {}
    hostport = free_port()
    peers = []
    if args.mode == "export":
        pass
    elif args.mode == "dial":
        peer = threading.Thread(target=dial_peer, args=(results,), daemon=True)
        peers.append(peer)
    elif args.mode == "stream":
        peer = threading.Thread(target=stream_peer, args=(results,),
                                daemon=True)
        peers.append(peer)
    elif args.mode == "listen":
        peer = threading.Thread(target=listen_peer, args=(hostport, results),
                                daemon=True)
        peers.append(peer)
    else:
        for i in range(LOAD_CONNS):
            peers.append(threading.Thread(target=load_conn,
                                          args=(i, hostport, results),
                                          daemon=True))
    for peer in peers:
        peer.start()

    # hostfwd names the guest address explicitly: the init's static
    # address is 192.168.2.248, not slirp's usual .15.
    netdev = "user,id=n0,net=192.168.2.0/24,host=192.168.2.2"
    if args.mode == "listen":
        netdev += (f",hostfwd=tcp:127.0.0.1:{hostport}"
                   f"-192.168.2.248:{GUEST_LISTEN_PORT}")
    elif args.mode == "load":
        netdev += (f",hostfwd=tcp:127.0.0.1:{hostport}"
                   f"-192.168.2.248:{GUEST_LOAD_PORT}")
    elif args.mode == "export":
        # the guest dials the host's forwarded port, which comes straight
        # back to the guest's own listener
        netdev += (f",hostfwd=tcp:127.0.0.1:{EXPORT_FWD_PORT}"
                   f"-192.168.2.248:{GUEST_EXPORT_PORT}")
    command = ["qemu-system-aarch64", "-machine", "virt",
               "-cpu", "cortex-a57", "-m", "512M", "-smp", "1",
               "-nographic", "-monitor", "none",
               "-netdev", netdev,
               "-device", "virtio-net-device,netdev=n0",
               "-global", "virtio-mmio.force-legacy=false",
               "-kernel", str(args.kernel)]
    args.log.parent.mkdir(parents=True, exist_ok=True)
    log = open(args.log, "w")
    child = pexpect.spawn(" ".join(command), encoding="utf-8",
                          timeout=args.timeout, logfile=log)
    ok = False
    module = ""
    try:
        child.expect("HARVEY-ARM64 RC START", timeout=args.timeout)
        child.expect("% ", timeout=args.timeout)
        if args.dis_mount:
            out = shell(child, f"mount9 -b tcp!{HOST9P}!{port} /dis")
            if "mount:" in out:
                raise RuntimeError("/dis mount failed:\n" + out)
        for line in args.setup:
            shell(child, line)
        module = shell(child, f"/boot/disvm {args.prog}")
        sys.stdout.write(module)
        if args.expect not in module:
            raise RuntimeError(f"module did not print {args.expect!r}")
        for peer in peers:
            peer.join(timeout=120)
        if results.get("error"):
            raise RuntimeError(results["error"])
        if args.mode == "dial":
            if b"ping" not in results.get("ping", b""):
                raise RuntimeError("peer did not receive the guest's write")
            if args.prog.endswith("test23.dis"):
                if "t23 pipe 12 stream-data" not in module:
                    raise RuntimeError("streamed bytes missing")
            elif "t21 stream 12" not in module or \
                    "t21 file 12 stream-data" not in module:
                raise RuntimeError("streamed bytes missing")
        elif args.mode == "export":
            if "t27 done" not in module:
                raise RuntimeError("the export/mount round trip failed")
        elif args.mode == "stream":
            if results.get("sent") != STREAM_BODY:
                raise RuntimeError("peer did not send the body")
            if f"t25 read {STREAM_BODY} stream {STREAM_BODY}" not in module:
                raise RuntimeError("the guest lost streamed bytes")
        elif args.mode == "listen":
            if b"hello host" not in results.get("reply", b""):
                raise RuntimeError("peer did not receive the guest's reply")
        else:
            want = LOAD_CONNS * LOAD_BODY
            if len(results) != LOAD_CONNS:
                raise RuntimeError(f"only {len(results)} of "
                                   f"{LOAD_CONNS} peers sent")
            if f"t24 streamed {want}" not in module or \
                    f"t24 files {want}" not in module:
                raise RuntimeError("the guest lost streamed bytes")
        ok = True
    except (pexpect.EOF, pexpect.TIMEOUT, RuntimeError) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        print(f"peer results: {results}", file=sys.stderr)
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
    print(f"{args.mode}: {'PASS' if ok else 'FAIL'} (transcript {args.log})")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
