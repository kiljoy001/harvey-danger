#!/usr/bin/env python3
"""Wrap an ARMv7 Harvey kernel in an Android boot image for the goyave
tablet (Samsung SM-T113).

The Samsung bootloader (via Heimdall) takes an Android boot image.  The
stock image's header says kernel_addr 0x8000, ramdisk_addr 0x1000000,
tags_addr 0x100, page size 2048 - i.e. the kernel is loaded at RAM base
(0x80000000) + 0x8000, which is where the arm32 port links the goyave
kernel.  The device tree segment is copied from the stock image so the
bootloader sees the same machine selection it is used to.

Usage:
    mkbootimg.py --kernel harvey-arm32.bin \
                 [--stock ports/goyave/upstream/stock/kernel-stock.img] \
                 [--cmdline 'console=ttyS1,115200n8'] --out harvey-goyave.img
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

PAGE = 2048


def pad(b: bytes, page: int = PAGE) -> bytes:
    n = (len(b) + page - 1) // page * page
    return b + b"\0" * (n - len(b))


def parse_stock(path: Path) -> dict:
    d = path.read_bytes()
    if d[:8] != b"ANDROID!":
        raise SystemExit(f"{path}: not an Android boot image")
    (ks, ka, rs, ra, ss, sa, ta, ps) = struct.unpack("<8I", d[8:40])
    ds, = struct.unpack("<I", d[40:44])
    name = d[48:64].split(b"\0")[0]
    cmdline = d[64:64 + 512].split(b"\0")[0]
    # segments, each padded to the page size
    off = ps
    seg = {}
    for key, size in (("kernel", ks), ("ramdisk", rs), ("second", ss)):
        seg[key] = d[off:off + size]
        off += (size + ps - 1) // ps * ps
    if ds:
        seg["dt"] = d[off:off + ds]
    return dict(kernel_addr=ka, ramdisk_addr=ra, second_addr=sa,
                tags_addr=ta, page=ps, name=name, cmdline=cmdline,
                dt=seg.get("dt", b""))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", required=True, type=Path)
    ap.add_argument("--stock", type=Path,
                    default=Path("ports/goyave/upstream/stock/kernel-stock.img"))
    ap.add_argument("--cmdline")
    ap.add_argument("--kernel-addr", type=lambda s: int(s, 0))
    ap.add_argument("--ramdisk", type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()

    stock = parse_stock(args.stock) if args.stock.is_file() else None
    page = stock["page"] if stock else PAGE
    kernel = args.kernel.read_bytes()
    ramdisk = args.ramdisk.read_bytes() if args.ramdisk else b""
    ka = args.kernel_addr if args.kernel_addr is not None else (
        stock["kernel_addr"] if stock else 0x8000)
    ra = stock["ramdisk_addr"] if stock else 0x1000000
    ta = stock["tags_addr"] if stock else 0x100
    dt = stock["dt"] if stock else b""
    cmdline = (args.cmdline if args.cmdline is not None else
               (stock["cmdline"].decode() if stock else "console=ttyS1,115200n8"))

    hdr = bytearray(page)
    hdr[0:8] = b"ANDROID!"
    struct.pack_into("<8I", hdr, 8, len(kernel), ka, len(ramdisk), ra,
                     0, 0, ta, page)
    struct.pack_into("<I", hdr, 40, len(dt))
    hdr[48:64] = b"harvey-goyave\0".ljust(16, b"\0")
    hdr[64:64 + 512] = cmdline.encode()[:511].ljust(512, b"\0")
    # id (32 bytes of sha1-ish zeros is accepted by the loaders)
    out = bytes(hdr) + pad(kernel, page) + pad(ramdisk, page) + pad(dt, page)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(out)
    print(f"wrote {args.out} ({len(out)} bytes)")
    print(f"  kernel {len(kernel)} at {ka:#x}  ramdisk {len(ramdisk)} at {ra:#x}")
    print(f"  tags {ta:#x}  dt {len(dt)}  page {page}  cmdline '{cmdline}'")


if __name__ == "__main__":
    main()
