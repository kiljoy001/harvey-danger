#!/usr/bin/env python3
"""Retarget an APEX/Harvey x86-64 executable for 9front.

The APEX syscall wrappers load the Plan 9 number into AX and put the
arguments in DI, SI, DX, R10, R8, R9:

    48 c7 c0 <number>   mov $number,%rax
    0f 05               syscall
    c3                  ret

9front wants the number in BP and the arguments on the user stack at
sp+8..sp+48.  For every site, replace the number load with a jump to a
per-number trampoline (appended to the text segment) that builds the
9front frame, issues the syscall, restores the SysV callee-saved
registers the 9front kernel zeroes, and returns to the caller.

The same pass merges Harvey's four PT_LOAD segments into the one text and
one data segment 9front's loader maps.

    python3 util/clang-harvey/retarget-apex.py in.elf out.elf
"""
import struct
import sys

PT_LOAD, PT_TLS, PT_GNU_STACK = 1, 7, 0x6474e551
PF_X, PF_W = 1, 2
PAGE = 0x1000
APEXMAGIC = 0x41504558   # e_flags: image expects the Harvey syscall ABI


def align(n, a=PAGE):
    return (n + a - 1) & ~(a - 1)


def find_sites(text, start, end):
    """Yield (offset, number) of syscall wrapper number loads."""
    i, n = start, end
    while i + 10 <= n:
        if (text[i:i+3] == b"\x48\xc7\xc0" and text[i+7:i+9] == b"\x0f\x05"
                and text[i+9:i+10] == b"\xc3"):
            yield i, struct.unpack_from("<I", text, i + 3)[0]
            i += 9
            continue
        if (text[i] == 0xB8 and text[i+5:i+7] == b"\x0f\x05"
                and text[i+7:i+8] == b"\xc3"):
            yield i, struct.unpack_from("<I", text, i + 1)[0]
            i += 7
            continue
        i += 1


# Plan 9 syscalls whose APEX wrapper passes fewer arguments than the
# kernel validates.  seek(2) takes an optional result pointer as its
# fourth argument; APEX's three-argument wrapper leaves r10 as whatever
# the C caller had.
ZERO_ARG = {
    39: 3,      # SEEK: a4 = nil
}


def trampoline(number):
    t = bytearray()
    t += b"\x53"                    # push %rbx
    t += b"\x55"                    # push %rbp
    t += b"\x41\x54"                # push %r12
    t += b"\x41\x55"                # push %r13
    t += b"\x48\x83\xec\x40"        # sub $0x40,%rsp
    for disp, reg in ((0x08, b"\x48\x89\x7c\x24"),   # rdi
                      (0x10, b"\x48\x89\x74\x24"),   # rsi
                      (0x18, b"\x48\x89\x54\x24"),   # rdx
                      (0x20, b"\x4c\x89\x54\x24"),   # r10
                      (0x28, b"\x4c\x89\x44\x24"),   # r8
                      (0x30, b"\x4c\x89\x4c\x24")):  # r9
        t += reg + bytes([disp])
    if number in ZERO_ARG:
        # clear the argument registers the wrapper does not set
        for reg in (b"\x45\x31\xd2", b"\x45\x31\xc0", b"\x45\x31\xc9")[ZERO_ARG[number]-3:]:
            t += reg
    t += b"\xbd" + struct.pack("<I", number & 0xffffffff)   # mov $n,%ebp
    t += b"\x0f\x05"                # syscall
    t += b"\x48\x83\xc4\x40"        # add $0x40,%rsp
    t += b"\x41\x5d"                # pop %r13
    t += b"\x41\x5c"                # pop %r12
    t += b"\x5d"                    # pop %rbp
    t += b"\x5b"                    # pop %rbx
    t += b"\xc3"                    # ret
    assert len(t) == 58 + (9 if number in ZERO_ARG else 0), len(t)
    return bytes(t)


def symbols(data):
    """Return {name: value} from .symtab, if the file has one."""
    (ident, etype, machine, version, entry, phoff, shoff, flags,
     ehsize, phentsize, phnum, shentsize, shnum, shstrndx) = \
        struct.unpack_from("<16sHHIQQQIHHHHHH", data, 0)
    if shoff == 0 or shnum == 0:
        return {}
    secs = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize)
            for i in range(shnum)]
    out = {}
    for sh in secs:
        if sh[1] != 2:                  # SHT_SYMTAB
            continue
        strtab = secs[sh[6]]
        base, size = strtab[4], strtab[5]
        for off in range(sh[4], sh[4] + sh[5], 24):
            name, info, other, shndx, value, sz = \
                struct.unpack_from("<IBBHQQ", data, off)
            if name == 0:
                continue
            end = data.index(b"\0", base + name)
            out[data[base + name:end].decode("latin-1")] = value
    return out


def drop_atexit_on_note(data, buf, tva):
    """NOP the call to _doatexits in _notehandler.

    APEX runs the atexit handlers before taking a fatal note's default
    action.  They are not async-signal-safe: a note that interrupts a
    process holding one of their locks deadlocks it in semacquire.  POSIX
    terminates on a fatal signal without running them, and the libc here
    no longer emits the call; patch images built before that.
    """
    sym = symbols(data)
    nh, da = sym.get("_notehandler"), sym.get("_doatexits")
    if nh is None or da is None or not (tva <= nh < tva + len(buf)):
        return None
    lo = nh - tva
    hi = min(lo + 0x200, len(buf) - 5)
    for i in range(lo, hi):
        if buf[i] != 0xE8:
            continue
        target = nh + (i - lo) + 5 + struct.unpack_from("<i", buf, i + 1)[0]
        if target == da:
            buf[i:i+5] = b"\x90" * 5
            return nh + (i - lo)
    return None


def main(src, dst, merge=False):
    data = open(src, "rb").read()
    (ident, etype, machine, version, entry, phoff, shoff, flags,
     ehsize, phentsize, phnum, shentsize, shnum, shstrndx) = \
        struct.unpack_from("<16sHHIQQQIHHHHHH", data, 0)
    assert ident[:4] == b"\x7fELF" and ident[4] == 2 and ident[5] == 1
    assert machine == 62 and phentsize == 56
    ph = [list(struct.unpack_from("<IIQQQQQQ", data, phoff + i * 56))
          for i in range(phnum)]

    loads = sorted([p for p in ph if p[0] == PT_LOAD], key=lambda p: p[3])
    text = [p for p in loads if not (p[1] & PF_W)]
    wrmem = [p for p in loads if p[1] & PF_W]
    tva = min(p[3] for p in text)
    tend = max(p[3] + p[6] for p in text)
    if wrmem:
        dva = min(p[3] for p in wrmem)
        dend = max(p[3] + p[6] for p in wrmem)
        assert tend <= dva
    else:
        dva = dend = 0
    assert tva >= 0x200000 and tva % PAGE == 0
    assert tva <= entry < tend

    tbuf = bytearray(tend - tva)
    for p in text:
        off, va, filesz = p[2], p[3], p[5]
        assert p[6] == filesz
        tbuf[va - tva:va - tva + filesz] = data[off:off + filesz]
    if wrmem:
        dfiles = max(p[3] + p[5] for p in wrmem) - dva
        dbuf = bytearray(dfiles)
        for p in wrmem:
            off, va, filesz = p[2], p[3], p[5]
            dbuf[va - dva:va - dva + filesz] = data[off:off + filesz]
    else:
        dfiles = 0
        dbuf = bytearray()

    # Append one trampoline per distinct syscall number.
    # Only scan executable segments: read-only data in the merged text can
    # contain the same byte pattern and must not be rewritten.  In merge
    # mode the kernel dispatches the Harvey ABI itself (e_flags marks it).
    sites = []
    if not merge:
        for p in text:
            if not (p[1] & PF_X):
                continue
            lo = p[3] - tva
            hi = lo + p[5]
            sites += list(find_sites(tbuf, lo, hi))
    tramps = {}
    for _, number in sites:
        if number in tramps:
            continue
        tramps[number] = len(tbuf)
        tbuf += trampoline(number)

    for off, number in sites:
        rel = tramps[number] - (off + 5)
        assert -0x80000000 <= rel < 0x80000000
        tbuf[off:off + 5] = b"\xe9" + struct.pack("<i", rel)

    note = drop_atexit_on_note(data, tbuf, tva)

    keep = [p for p in ph if p[0] in (PT_TLS, PT_GNU_STACK)]
    nph = (2 if wrmem else 1) + len(keep)
    text_off = align(64 + nph * 56)
    data_off = align(text_off + len(tbuf) + (dva & (PAGE - 1)))
    out_ph = [[PT_LOAD, 5, text_off, tva, tva, len(tbuf), len(tbuf), PAGE]]
    if wrmem:
        out_ph.append([PT_LOAD, 6, data_off, dva, dva, dfiles, dend - dva, PAGE])

    def va2off(va):
        if tva <= va < tva + len(tbuf):
            return text_off + (va - tva)
        if dva <= va < dva + dfiles:
            return data_off + (va - dva)
        return None

    for p in keep:
        p = list(p)
        if p[0] == PT_TLS:
            p[2] = va2off(p[3]) if p[5] > 0 else 0
            assert p[2] is not None or p[5] == 0
        else:
            p[2] = p[3] = p[4] = p[5] = p[6] = 0
        out_ph.append(p)

    ehdr = struct.pack("<16sHHIQQQIHHHHHH", ident, etype, machine, version,
                       entry, phoff, 0, APEXMAGIC if merge else 0,
                       64, 56, len(out_ph), 0, 0, 0)
    phdrs = b"".join(struct.pack("<IIQQQQQQ", *p) for p in out_ph)
    out = bytearray(ehdr) + phdrs
    out += b"\0" * (text_off - len(out))
    out += tbuf
    if wrmem:
        out += b"\0" * (data_off - len(out))
        out += dbuf
    open(dst, "wb").write(out)
    print(f"{dst}: {'merge only' if merge else str(len(sites)) + ' syscall sites, ' + str(len(tramps)) + ' trampolines'}"
          f"{', note handler fixed at ' + hex(note) if note else ''}, "
          f"text {len(tbuf):#x} at {text_off:#x}, data {dend-dva:#x} at "
          f"{data_off:#x}, entry {entry:#x}, {len(out)} bytes")


if __name__ == "__main__":
    merge = "--merge" in sys.argv[1:]
    args = [a for a in sys.argv[1:] if a != "--merge"]
    if len(args) != 2:
        raise SystemExit(f"usage: {sys.argv[0]} [--merge] in.elf out.elf")
    main(args[0], args[1], merge)
