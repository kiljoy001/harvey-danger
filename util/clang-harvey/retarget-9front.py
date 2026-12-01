#!/usr/bin/env python3
"""Run a Harvey/APEX ARM64 binary on 9front.

Two binary edits, both confined to one existing executable segment:

1. Entry ABI.  Harvey enters with x0=argc, x1=argv, x2=Tos; 9front enters
   with x0=Tos, sp=argc, argv=sp+8.  APEX's _start is a 16-byte stub that
   calls _start_c, so replace it.

2. Syscall ABI.  Harvey APEX puts the number in x8 and arguments in
   x0..x5; 9front puts the number in x0 and arguments on the user stack
   at sp+8..sp+48.  Every leaf syscall stub is `... svc #0; ret`, so
   patch the `svc` to a branch to a trampoline that marshals the
   registers into the 9front frame, does the svc, and returns to the
   stub's caller (x30 is untouched by `b`).

3. mmap.  The SDK predates APEX's kernel-mmap change and uses a
   user-space arena, which faults on 9front when lld maps its input.
   mmap()'s arguments already match __sys_mmap(), so its entry becomes a
   tail branch to __sys_mmap and the kernel maps the file.

4. Output buffers.  lld's default output is "<path>.tmpXXXXXX" renamed
   into place, and its "can I write this?" probe creates that temp file
   even when the real buffer would be in memory.  A #P chunk is a fixed
   object with no create or rename, so FileOutputBuffer::create is
   redirected to its in-memory buffer for regular files; commit() then
   writes straight to the final path.

The trampoline goes in the file gap between the text and data segments;
the text segment is extended to cover it.  `svc` words inside .rodata are
ignored because they are not followed by `ret`.
"""
import struct
import sys

SVC = 0xD4000001
RET = 0xD65F03C0
PT_LOAD = 1
PF_X = 1

MOV_X2_X0 = 0xAA0003E2
LDR_X0_SP = 0xF94003E0
ADD_X1_SP_8 = 0x910023E1
B = 0x14000000

TRAMP = [
    0xF1009D1F,  # cmp x8, #39
    0x54000240,  # b.eq seek39
    0xAA0003E9,  # mov x9, x0
    0xAA0103EA,  # mov x10, x1
    0xAA0203EB,  # mov x11, x2
    0xAA0303EC,  # mov x12, x3
    0xAA0403ED,  # mov x13, x4
    0xAA0503EE,  # mov x14, x5
    0xAA0803E0,  # mov x0, x8
    0xD10103FF,  # sub sp, sp, #64
    0xF90007E9,  # str x9,  [sp, #8]
    0xF9000BEA,  # str x10, [sp, #16]
    0xF9000FEB,  # str x11, [sp, #24]
    0xF90013EC,  # str x12, [sp, #32]
    0xF90017ED,  # str x13, [sp, #40]
    0xF9001BEE,  # str x14, [sp, #48]
    SVC,         # svc #0
    0x910103FF,  # add sp, sp, #64
    RET,
    # seek(2) is the one syscall whose signatures really differ: Harvey
    # returns the offset in x0, 9front takes a vlong* result as arg 0.
    0xD10143FF,  # seek39: sub sp, sp, #80
    0xF9000BE0,  # str x0, [sp, #16]   fd
    0xF9000FE1,  # str x1, [sp, #24]   off
    0xF90013E2,  # str x2, [sp, #32]   whence
    0x910103E9,  # add x9, sp, #64
    0xF90007E9,  # str x9, [sp, #8]    &result
    0xF90017FF,  # str xzr, [sp, #40]
    0xF9001BFF,  # str xzr, [sp, #48]
    0xD28004E0,  # mov x0, #39
    SVC,         # svc #0
    0xF94023E0,  # ldr x0, [sp, #64]
    0x910143FF,  # add sp, sp, #80
    RET,
]


def u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


def put32(d, o, v):
    struct.pack_into("<I", d, o, v)


def phdrs(d):
    phoff = struct.unpack_from("<Q", d, 32)[0]
    phentsize = struct.unpack_from("<H", d, 54)[0]
    phnum = struct.unpack_from("<H", d, 56)[0]
    for i in range(phnum):
        o = phoff + i * phentsize
        p = {
            "off": o,
            "type": struct.unpack_from("<I", d, o)[0],
            "flags": struct.unpack_from("<I", d, o + 4)[0],
            "offset": struct.unpack_from("<Q", d, o + 8)[0],
            "vaddr": struct.unpack_from("<Q", d, o + 16)[0],
            "filesz": struct.unpack_from("<Q", d, o + 32)[0],
            "memsz": struct.unpack_from("<Q", d, o + 40)[0],
            "align": struct.unpack_from("<Q", d, o + 48)[0],
        }
        yield p


def patch_entry(d):
    entry = struct.unpack_from("<Q", d, 24)[0]
    for p in phdrs(d):
        if p["type"] != PT_LOAD or not (p["flags"] & PF_X):
            continue
        if p["vaddr"] <= entry < p["vaddr"] + p["filesz"]:
            off = p["offset"] + (entry - p["vaddr"])
            break
    else:
        raise SystemExit("entry is not in an executable PT_LOAD")
    old = [u32(d, off + 4 * i) for i in range(4)]
    if old[:3] == [MOV_X2_X0, LDR_X0_SP, ADD_X1_SP_8]:
        return
    bl = old[2]
    if (bl & 0xFC000000) != 0x94000000:
        raise SystemExit(f"entry+8 is not 'bl _start_c': {bl:#x}")
    imm26 = bl & 0x03FFFFFF
    if imm26 & 0x02000000:
        imm26 -= 0x04000000
    target = entry + 8 + imm26 * 4
    bimm = ((target - (entry + 12)) >> 2) & 0x03FFFFFF
    for i, insn in enumerate([MOV_X2_X0, LDR_X0_SP, ADD_X1_SP_8, B | bimm]):
        put32(d, off + 4 * i, insn)


def install_trampoline(d):
    text = data = None
    for p in phdrs(d):
        if p["type"] != PT_LOAD:
            continue
        if p["flags"] & PF_X:
            text = p
        elif p["vaddr"] > (text["vaddr"] if text else 0):
            data = p
            break
    if text is None:
        raise SystemExit("no executable PT_LOAD")
    end_off = text["offset"] + text["filesz"]
    end_va = text["vaddr"] + text["filesz"]
    limit = data["offset"] if data else len(d)
    tramp_off = (end_off + 15) & ~15
    need = tramp_off + len(TRAMP) * 4
    if need > limit:
        raise SystemExit(f"no file gap for trampoline: {end_off:#x}..{limit:#x}")
    tramp_va = text["vaddr"] + (tramp_off - text["offset"])
    for i, insn in enumerate(TRAMP):
        put32(d, tramp_off + 4 * i, insn)
    newsz = need - text["offset"]
    struct.pack_into("<Q", d, text["off"] + 32, newsz)  # p_filesz
    struct.pack_into("<Q", d, text["off"] + 40, newsz)  # p_memsz
    return tramp_off, tramp_va


SYS_MMAP = [0x528006E8, 0x93407C42, 0x93407C63, 0x93407C84]  # mov w8,#55; sxtw...
MMAP_PRO = [0xA9BB7BFD, 0xF9000BF9, 0xA9025FF8, 0xA90357F6, 0xA9044FF4,
            0x910003FD, 0xB4000821]  # APEX mmap prologue


def find_seq(d, text, seq):
    start = text["offset"]
    end = start + text["filesz"] - 4 * len(seq)
    for o in range(start, end, 4):
        if all(u32(d, o + 4 * i) == w for i, w in enumerate(seq)):
            return text["vaddr"] + (o - start)
    return None


def patch_mmap(d, text):
    """Bypass APEX's pre-kernel mmap arena.

    The SDK was built before mmap became a kernel operation; its user-space
    arena does not line up with 9front and lld faults on mapped input.  The
    mmap() arguments already match __sys_mmap(), so turn mmap into a tail
    branch and let the kernel map the file (the kernel series supports
    private file-backed mappings).
    """
    sysva = find_seq(d, text, SYS_MMAP)
    mmva = find_seq(d, text, MMAP_PRO)
    if sysva is None or mmva is None:
        print("warning: mmap/__sys_mmap pattern not found; skipping")
        return
    off = text["offset"] + (mmva - text["vaddr"])
    if (u32(d, off) & 0xFC000000) == 0x14000000:
        return
    put32(d, off, B | (((sysva - mmva) >> 2) & 0x03FFFFFF))
    print(f"mmap {mmva:#x} -> __sys_mmap {sysva:#x}")


TMP_MODEL = b".tmp%%%%%%%"
OUTPUT_TBNZ = 0x37080A98  # tbnz w24, #1, in-memory path


def patch_output_buffer(d, text):
    """Write outputs in memory instead of via a temp file and rename.

    lld probes writability by creating "<output>.tmpXXXXXX", which needs
    create(2) and later rename(2); 9front's #P chunks are fixed objects.
    The FileOutputBuffer::create branch that tests F_mmap is made
    unconditional so both the probe and the real buffer are in memory and
    the commit opens the destination directly.
    """
    start = text["offset"]
    filesz = text["filesz"]
    i = d.find(TMP_MODEL, start, start + filesz)
    if i < 0:
        print("warning: output temp-file model not found; skipping")
        return
    sva = text["vaddr"] + (i - start)
    page, off12 = sva & ~0xFFF, sva & 0xFFF
    ref = None
    for o in range(start, start + filesz - 8, 4):
        w0 = u32(d, o)
        if (w0 & 0x9F000000) != 0x90000000:
            continue
        rd = w0 & 0x1F
        imm = ((w0 >> 5) & 0x7FFFF) << 2 | ((w0 >> 29) & 3)
        if imm & (1 << 20):
            imm -= 1 << 21
        pcva = text["vaddr"] + (o - start)
        w1 = u32(d, o + 4)
        if ((pcva & ~0xFFF) + (imm << 12) == page and
            (w1 & 0xFFC00000) == 0x91000000 and (w1 & 0x1F) == rd and
            ((w1 >> 5) & 0x1F) == rd and ((w1 >> 10) & 0xFFF) == off12):
            ref = o
            break
    if ref is None or u32(d, ref - 0x14) != OUTPUT_TBNZ:
        print("warning: output-buffer branch not found; skipping")
        return
    o = ref - 0x14
    imm = (OUTPUT_TBNZ >> 5) & 0x3FFF
    if imm & 0x2000:
        imm -= 0x4000
    tgt = o + imm * 4
    put32(d, o, B | (((tgt - o) >> 2) & 0x03FFFFFF))
    print(f"output buffer: {text['vaddr'] + o - start:#x} -> in-memory")


def patch_syscalls(d, text, tramp_va, check=False):
    start = text["offset"]
    end = start + text["filesz"]
    n = 0
    for o in range(start, end - 8, 4):
        if u32(d, o) != SVC or u32(d, o + 4) != RET:
            continue
        site_va = text["vaddr"] + (o - start)
        delta = tramp_va - site_va
        if not (-(1 << 27) <= delta < (1 << 27)):
            raise SystemExit(f"branch out of range at {site_va:#x} -> {tramp_va:#x}")
        if not check:
            put32(d, o, B | ((delta >> 2) & 0x03FFFFFF))
        n += 1
    return n


def patch(path, check=False):
    d = bytearray(open(path, "rb").read())
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        raise SystemExit(f"{path}: not a little-endian ELF64")
    patch_entry(d)
    tramp_off, tramp_va = install_trampoline(d)
    text = next(p for p in phdrs(d) if p["type"] == PT_LOAD and p["flags"] & PF_X)
    # phdrs reads the extended sizes now; use the original end for the scan
    n = patch_syscalls(d, text, tramp_va, check)
    patch_mmap(d, text)
    patch_output_buffer(d, text)
    if not check:
        open(path, "wb").write(d)
    print(f"{path}: trampoline at {tramp_va:#x} ({tramp_off:#x}), "
          f"{n} syscall stubs bridged")


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--check"]
    for p in args:
        patch(p, "--check" in sys.argv[1:])
