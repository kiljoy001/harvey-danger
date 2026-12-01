#!/usr/bin/env python3
"""A read-only 9P2000 file server, for handing a host directory to a guest.

Plan 9's devmnt speaks plain 9P2000 (not 9P2000.u or .L), which is what
this implements: version, attach, walk, open, read (files and
directories), stat, clunk and flush.  Writes are refused, so the served
tree cannot be changed from the guest.

    python3 util/arm64/host9p.py --root build/arm64-dis/dis --port 5650

The guest mounts it with the ordinary mount device:

    mount9 tcp!192.168.2.2!5650 /dis
"""

from pathlib import Path
import argparse
import os
import socket
import stat
import struct
import sys
import threading

Tversion, Rversion = 100, 101
Tauth, Rauth = 102, 103
Tattach, Rattach = 104, 105
Terror, Rerror = 106, 107
Tflush, Rflush = 108, 109
Twalk, Rwalk = 110, 111
Topen, Ropen = 112, 113
Tcreate, Rcreate = 114, 115
Tread, Rread = 116, 117
Twrite, Rwrite = 118, 119
Tclunk, Rclunk = 120, 121
Tremove, Rremove = 122, 123
Tstat, Rstat = 124, 125
Twstat, Rwstat = 126, 127

QTDIR = 0x80
DMDIR = 0x80000000
OREAD, OWRITE, ORDWR, OEXEC = 0, 1, 2, 3

VERBOSE = False


def vprint(*a):
    if VERBOSE:
        print(*a, file=sys.stderr, flush=True)


class Error(Exception):
    pass


def pstr(s: str) -> bytes:
    b = s.encode()
    return struct.pack("<H", len(b)) + b


def qid(path: Path, st: os.stat_result) -> bytes:
    qtype = QTDIR if stat.S_ISDIR(st.st_mode) else 0
    return struct.pack("<BIQ", qtype, 0, st.st_ino or hash(str(path)) & 0xffffffff)


def stat_bytes(path: Path, name: str) -> bytes:
    st = path.stat()
    isdir = stat.S_ISDIR(st.st_mode)
    perm = (st.st_mode & 0o777) | (DMDIR if isdir else 0)
    body = struct.pack("<HI", 0, 0) + qid(path, st)
    body += struct.pack("<IIIQ", perm, int(st.st_atime), int(st.st_mtime),
                        st.st_size)
    body += pstr(name) + pstr("none") + pstr("none") + pstr("none")
    return struct.pack("<H", len(body)) + body


class Fid:
    def __init__(self, path: Path):
        self.path = path
        self.opened = False
        self.dirdata = None


class Server:
    def __init__(self, root: Path):
        self.root = root.resolve()
        self.fids: dict[int, Fid] = {}
        self.lock = threading.Lock()

    def resolve(self, base: Path, name: str) -> Path:
        if name in ("", "."):
            return base
        if name == "..":
            p = base.parent
            return p if self.contains(p) else self.root
        p = (base / name).resolve()
        if not self.contains(p):
            raise Error("permission denied")
        return p

    def contains(self, p: Path) -> bool:
        try:
            p.relative_to(self.root)
            return True
        except ValueError:
            return False

    def handle(self, msg: bytes) -> bytes:
        if len(msg) < 7:
            return self.reply(Rerror, 0xFFFF, pstr("bad message"))
        size, mtype, tag = struct.unpack_from("<IBH", msg, 0)
        body = msg[7:size]
        vprint(f"req type={mtype} tag={tag} len={size}")
        try:
            rtype, rbody = self.dispatch(mtype, body)
        except Error as e:
            vprint(f"  error: {e}")
            rtype, rbody = Rerror, pstr(str(e))
        except FileNotFoundError:
            rtype, rbody = Rerror, pstr("file does not exist")
        except PermissionError:
            rtype, rbody = Rerror, pstr("permission denied")
        except NotADirectoryError:
            rtype, rbody = Rerror, pstr("not a directory")
        except OSError as e:
            rtype, rbody = Rerror, pstr(e.strerror or "i/o error")
        return self.reply(rtype, tag, rbody)

    def reply(self, rtype: int, tag: int, body: bytes) -> bytes:
        return struct.pack("<IBH", 7 + len(body), rtype, tag) + body

    def dispatch(self, mtype: int, b: bytes):
        if mtype == Tversion:
            msize, off = struct.unpack_from("<I", b, 0)[0], 4
            version, off = getstr(b, off)
            if version != "9P2000" and not version.startswith("9P2000."):
                return Rversion, struct.pack("<I", msize) + pstr("unknown")
            self.msize = min(msize, 64 * 1024)
            self.fids.clear()
            return Rversion, struct.pack("<I", self.msize) + pstr("9P2000")
        if mtype == Tattach:
            fid, afid = struct.unpack_from("<II", b, 0)
            off = 8
            uname, off = getstr(b, off)
            aname, off = getstr(b, off)
            if aname not in ("", "/"):
                raise Error("unknown attach name")
            self.fids[fid] = Fid(self.root)
            return Rattach, qid(self.root, self.root.stat())
        if mtype == Tflush:
            return Rflush, b""
        fid = struct.unpack_from("<I", b, 0)[0]
        if mtype == Twalk:
            newfid, nwname = struct.unpack_from("<IH", b, 4)
            off = 10
            names = []
            for _ in range(nwname):
                name, off = getstr(b, off)
                names.append(name)
            f = self.fids.get(fid)
            if f is None:
                raise Error("bad fid")
            vprint(f"walk fid={fid} new={newfid} names={names} from={f.path}")
            path = f.path
            qids = []
            for name in names:
                try:
                    path = self.resolve(path, name)
                    if not path.exists():
                        raise Error("file does not exist")
                except Error:
                    if not qids:
                        raise
                    break
                qids.append(qid(path, path.stat()))
            if len(qids) == len(names):
                self.fids[newfid] = Fid(path)
            return Rwalk, struct.pack("<H", len(qids)) + b"".join(qids)
        f = self.fids.get(fid)
        if f is None:
            raise Error("bad fid")
        if mtype == Topen:
            mode = b[4]
            if mode & 3 in (OWRITE, ORDWR):
                raise Error("permission denied")
            f.opened = True
            if f.path.is_dir():
                f.dirdata = b"".join(
                    stat_bytes(f.path / n, n) for n in sorted(os.listdir(f.path)))
            return Ropen, qid(f.path, f.path.stat()) + struct.pack("<I", 0)
        if mtype == Tread:
            offset, count = struct.unpack_from("<QI", b, 4)
            if not f.opened:
                raise Error("not open")
            if f.path.is_dir():
                data = (f.dirdata or b"")[offset:offset + count]
            else:
                fd = os.open(f.path, os.O_RDONLY)
                try:
                    data = os.pread(fd, count, offset)
                finally:
                    os.close(fd)
            return Rread, struct.pack("<I", len(data)) + data
        if mtype == Tstat:
            return Rstat, stat_bytes(f.path, f.path.name or "/")
        if mtype in (Tclunk, Tremove):
            self.fids.pop(fid, None)
            if mtype == Tremove:
                raise Error("permission denied")
            return Rclunk, b""
        if mtype in (Tcreate, Twrite, Twstat):
            raise Error("permission denied")
        raise Error("unknown message")


def getstr(b: bytes, off: int) -> tuple[str, int]:
    n = struct.unpack_from("<H", b, off)[0]
    off += 2
    return b[off:off + n].decode("utf-8", "replace"), off + n


def serve_conn(conn: socket.socket, server: Server) -> None:
    try:
        while True:
            hdr = recv_exact(conn, 4)
            if hdr is None:
                return
            size = struct.unpack("<I", hdr)[0]
            if size < 7 or size > 1 << 20:
                return
            body = recv_exact(conn, size - 4)
            if body is None:
                return
            conn.sendall(server.handle(hdr + body))
    finally:
        conn.close()


def recv_exact(conn: socket.socket, n: int):
    buf = b""
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, required=True)
    ap.add_argument("--listen", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=5650,
                    help="0 picks a free port (printed on the first line)")
    ap.add_argument("--verbose", action="store_true",
                    help="log each 9P request to stderr")
    args = ap.parse_args()
    global VERBOSE
    if not args.root.is_dir():
        sys.exit(f"no such directory: {args.root}")
    VERBOSE = args.verbose
    server = Server(args.root)
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind((args.listen, args.port))
    sock.listen(4)
    port = sock.getsockname()[1]
    print(f"host9p: serving {args.root} on {args.listen}:{port}", flush=True)
    try:
        while True:
            conn, _ = sock.accept()
            threading.Thread(target=serve_conn, args=(conn, server),
                             daemon=True).start()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
