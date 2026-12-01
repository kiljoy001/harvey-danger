#!/usr/bin/env python3
"""Pack a directory tree for the 9front boot loader.

The test kernel imports the image at a fixed DMA address before boot; the
loader then walks this archive and recreates the tree under /shr (the
#P/file namespace).  Records are little-endian:

    "PACK"
    u32 type (1 = file, 0 = end), u32 namelen, u32 datalen
    name bytes, padded to 4
    data bytes, padded to 4

Only files are recorded; intermediate directories are created from the
paths.  Paths are relative to the packed root and use '/'.
"""
import struct
import sys
from pathlib import Path


def pack(root: Path, out: Path) -> None:
    buf = bytearray(b"PACK")
    for p in sorted(root.rglob("*")):
        if not p.is_file():
            continue
        name = p.relative_to(root).as_posix().encode()
        data = p.read_bytes()
        buf += struct.pack("<III", 1, len(name), len(data))
        buf += name + b"\0" * (-len(name) % 4)
        buf += data + b"\0" * (-len(data) % 4)
    buf += struct.pack("<III", 0, 0, 0)
    out.write_bytes(buf)
    print(f"{out}: {len(buf)} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(f"usage: {sys.argv[0]} <tree> <archive>")
    pack(Path(sys.argv[1]), Path(sys.argv[2]))
