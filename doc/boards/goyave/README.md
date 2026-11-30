# goyave (Samsung SM-T113) status

This is the board dossier for the ARMv7 `goyave` port.  Hardware addresses
and the SoC map live in `ports/goyave/docs/hardware.md`; the clock work is in
`ports/goyave/docs/timers.md`.  This file records the boot result and the
next input step.

## First hardware boot (2026-11-30)

The first flashed image died early with:

```
panic: cpu0: boot process died: user exec fault addr 800080ec pc 800080ec
```

`0x800080ec` is the `mcr p15, 0, r0, c1, c0, 0` in `arm32mmuenable()`; the
fault was the first fetch after the MMU was switched on, not a user program.

**Cause:** the boot level-1 table was written but never cleaned to the point
of coherency before `TTBR0` was loaded.  If the Samsung loader hands over
with the D-cache enabled (the Linux protocol only promises the MMU off), the
table walker reads stale physical memory and the first fetch after
`arm32mmuenable()` takes a translation fault.  Process page tables already
had this clean (`arm32cacheclean` in `l1of()`/`mmuput()`), but the boot table
did not.

**Fix:** commit `d5e55b1fc` ("arm32: clean the boot page table before
enabling the MMU") adds `arm32cacheclean(arm32l1, sizeof arm32l1)` before
`arm32setttbr0()` in `arm32mmuinit()`.

The image flashed by the coordinator and the observed result:

| | |
|---|---|
| Image | `/tmp/opencode/harvey-goyave-fix.img` |
| SHA-256 | `f746cb8b504964948432a1dce488f6b1686bd4ffbde595207c3d1a17932bab29` |
| Size | 3624960 bytes |
| Partition | `KERNEL` (PIT entry #23, 16 MiB) |
| Flash | `heimdall flash --KERNEL /tmp/opencode/harvey-goyave-fix.img --resume` |
| Result | Heimdall rc=0; the tablet boots to the rc `%` prompt on the screen |

There is no UART console attached; the screen is the only I/O.  The boot
image was packed with `util/arm/mkbootimg.py` from the goyave kernel at
`0x80008000`, the stock ramdisk, and the stock boot-image template/page
layout (2048-byte pages, kernel `0x8000`, tags `0x100`, DT 167936 bytes,
`console=ttyS1,115200n8`).

## Diagnostics are compile-time only

The first-user diagnostic is commit `114b89f4b` ("arm32: print the first user
entry and its address-space bounds").  It and the earlier `exec regs` and
`user fault` prints are all inside `#if ARM32DIAG`; the optional spin is
inside `#ifdef ARM32_DIAGSPIN`, which `util/arm/build_kernel.py` defines only
when `ARM32DIAGSPIN=1`.  The default build has none of this code or text.

Verified by building both variants for `virt`:

```sh
python3 util/arm/build_kernel.py --board virt --out /tmp/opencode/diagcheck-default
ARM32DIAG=1 python3 util/arm/build_kernel.py --board virt --out /tmp/opencode/diagcheck-diag
strings /tmp/opencode/diagcheck-default/harvey-arm32 | grep -c 'user: entry'   # 0
strings /tmp/opencode/diagcheck-diag/harvey-arm32    | grep -c 'user: entry'   # 1
```

| Marker | default | `ARM32DIAG=1` |
|---|---:|---:|
| `user: entry` | 0 | 1 |
| `exec regs` | 0 | 1 |
| `user fault:` | 0 | 1 |
| size (virt ELF) | 4695068 | 4703784 |

`ARM32DIAG=1` alone prints the diagnostics.  `ARM32DIAG=1
ARM32DIAGSPIN=1` additionally waits several seconds after the first-user
print so the screen can be read; that was the diagnostic image built for the
hardware failure.

The diagnostic image (fix plus prints/spin) was:

`/tmp/opencode/harvey-goyave-diag-fix.img`,
sha256 `88f62081458a42ccf809d145ced8f1c703d3fd9ec744f60bc92cd854262eb3cf`.

## The profclock panic predates the diagnostic (2026-11-30)

The panic on touchdiag5 (`pc 0x80020c18 profclock`, `far 0x7fffffe4`, dfsr 5)
was not the diagnostic.  `profclock()` (`sys/src/9/port/devproc.c:195-209`)
writes the profile `Tos` at `USTKTOP-sizeof(Tos)` whenever `userureg(ur)`
reports a user trap, and the ARM32 `userureg()` was a stub returning 1
(`sys/src/9/arm/platform.c`).  A 113 ms profiling tick
(`addclock0link(profclock, 113)`, `devproc.c:365`) therefore wrote the user
stack top for pid 1 before `/boot/init` had a stack segment.

Reproduced in QEMU virt with a build-only hook that opens the same masked
window in pid 1 before user mode, then lets real ticks land.  Both HEAD and
the declared-good endpoint `d5e55b1fc` fault at `USTKTOP-28` in `profclock`,
so `git bisect d5e55b1fc..HEAD` has no good endpoint: every tested step was
bad (`847872e28`, `84355f747`, `dc4b5c2ac`, `769939619`, `114b89f4b`), and
its reported "first bad commit" is an artefact of marking a bad base good.

The stub arrived with `3be4e92b9` ("arm: run the shared kernel on ARMv7");
the range only added the windows that expose it (`3f73a23b7` the diagnostic,
`847872e28` its 10 s loop).  The known-good image never stayed in that state
long enough to tick.  Fixed by `08d845216`: `userureg()` now requires a
non-nil frame with `PsrMusr`.

## Next

See `input-plan.md`: touch is the input.  The first input flash is a
read-only probe/diagnostic for the MMS-449 on i2c1 (power `vddsim2`, probe
0x48/0x20, print ID/info and raw touches), then the on-screen keyboard.
Keypad is only a cheap by-product if the GPIO work provides it; USB OTG
keyboard is last and only if host mode is proven.
