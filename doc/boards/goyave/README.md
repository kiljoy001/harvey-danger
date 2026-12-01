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

## ARM32DEBUG build flavour (2026-11-30)

`ARM32DEBUG=1` (build only, off by default) adds:

- UBSan with printing, recoverable handlers (`sys/src/9/arm/ubsan.c`,
  adapted from `util/arm64/ubsan_standalone.c`) and panic-on-abort
  variants;
- `-fstack-protector-strong` with `__stack_chk_guard`/`__stack_chk_fail`
  (`sys/src/9/arm/stackprot.c`);
- Quickfit pool paranoia (`sys/src/9/arm/qmalloc.c`): freed user areas are
  poisoned with 0x55; the header check plus a freed marker catches a
  second free, including the tail-merge case.

The default build is unchanged: the goyave touch/IRQ/fault-diag image is
byte-identical (`e2bc71bf36c132e5af1a3ab361f2251d3c380d59532cf17f5b9f1e18822c2586`)
before and after this work, and contains no `ubsan`/`stack smashing`/pool
strings.

QEMU virt proofs (build-only seeds run in `userprobe`):

| Seed | Result |
|---|---|
| `ARM32TESTUBSAN=1` | `start.c:256:9: runtime error: add_overflow of type type: 0x7fffffff + 0x1`; also found `fmt/dofmt.c:409 negate-overflow` |
| `ARM32TESTSTACK=1` | `panic: cpu0: stack smashing detected` |
| `ARM32TESTPOOL=1` | `pool seed: free byte 0x55 (want 0x55)`, then `panic: cpu0: malloc: corrupt allocation arena` on the seeded double free |

The normal ARM32DEBUG virt kernel boots to `%` (one benign UBSan report:
`fmt/fmtquote.c:116 pointer-overflow 0x0 -> 0x18`).  Default virt builds and
boots to `%` with zero debug strings.

Host sanitizers: the three host tests build and pass with
`-fsanitize=address,undefined -fno-sanitize-recover=all`
(`all 16 parser cases PASS`, `all adi/i2c encoding cases PASS`,
`all usb probe cases PASS`); a seeded bounds bug is caught by UBSan
(`index 5 out of bounds`) and a seeded heap overrun by ASan
(`AddressSanitizer: heap-buffer-overflow`).  A host link of the Plan 9
fmt/qio code is not done: those sources use the 32-bit Plan 9 `usize`/libc
ABI, which conflicts with the 64-bit host libc.

QEMU record/replay: the selftest boot records and replays byte-identically
(`cmp` of the serial logs).  gdb on the replay/normal boot at
`platform.c:416` and `arm32enterureg` shows the child pid 2 with the same
`pc 0x25c58`, `psr 0x60000010`, `sp 0x3ffffe88` at both points and
`d0=2.0`, `d1=0`, `fpscr=0` both saved and restored: the virt context
switch is internally consistent, so it is a positive control, not a repro
of the goyave fault.

The one debug image for the coordinator:

| | |
|---|---|
| Image | `/tmp/opencode/harvey-goyave-arm32debug.img` |
| SHA-256 | `24fbe6fbd70ff009cb981155bf0d66b582257c068e78017c916210106716deb8` |
| Flags | `ARM32DEBUG=1 ARM32TOUCHDIAG=1 ARM32TESTTOUCHIRQ=1 ARM32FAULTDIAG=1` |
| Default image | `/tmp/opencode/harvey-goyave-irqdiag-default.img` `e2bc71bf...` |

### fmtquote NULL pointer arithmetic (2026-11-30)

The ARM32DEBUG tablet boot caught `fmtquote.c:114` (line 116 in the arm
build): `me = sin + q->nbytesin` is computed even when `sin == nil`, and
`rme = rin + q->nrunesin` even when `rin == nil`.  Adding a non-zero length
to a null pointer is UB; UBSan reported `applying non-zero offset 24 to null
pointer` (`0x0 -> 0x18`).  The pointers are only used in the matching
`if(sin)` / `else` branch, so the bad value is never dereferenced or
written: this is a real UB but not a memory-corruptor, and it cannot explain
the rfork frames or the exec fault.  It is also not the `fprint` literal
loss: `fprint("fork-vfp=%d", ...)` does not use `%q`/`%Q`.

Fix: guard both pointer additions with the non-null test.  Host test
`util/arm/test_fmt.sh` builds the Plan 9 fmt core (`dofmt.c`, `fmt.c`,
`fmtquote.c`) with clang-23 `-fsanitize=address,undefined` and calls `%Q`
and `%q` with 24-byte Rune/char strings, NULL inputs and the plain path.
Before the fix, clang reports `fmtquote.c:114:9: runtime error: applying
non-zero offset 24 to null pointer` and exits 1; after the fix:
`all fmt quote cases PASS`.

### Cache maintenance and the Cortex-A7 (2026-11-30, corrected)

**Correction:** the earlier VIPT-aliasing claim is withdrawn.  The Cortex-A7
L1 D-cache is **PIPT**.  Vendor `arch/arm/kernel/setup.c:292-320`
(`cacheid_init`) sets `CACHEID_PIPT` for an ARMv7 CTR with L1Ip=3, and the
A7 proc entry `arch/arm/mm/proc-v7.S:449-453` (`0x410fc070`) uses the v7
cache functions.  There is therefore no user/kernel D-cache alias:
cleaning `KADDR(pa)` to PoC already covers every mapping.  The extra
`DCIMVAC at va` added in `177c0b060` was redundant (it can only drop clean
lines); it has been removed from the source.  The candidate image
`6352a808` at `177c0b060` still contains it and is harmless.

Vendor Linux on an executable user PTE, and our `mmuput`:

| Step | Vendor Linux (A7) | Our `mmuput` |
|---|---|---|
| PTE install | `set_pte_at` -> `__sync_icache_dcache(pteval)` **before** `set_pte_ext` (`arch/arm/include/asm/pgtable.h:235-245`) | writes the L2 PTE first, then the cache ops, then the L1/L2 clean + TLB |
| D-cache page | `__flush_dcache_page` -> `__cpuc_flush_dcache_area(page_address(page), PAGE_SIZE)` = **clean+invalidate** by MVA (`c7,c14,1`) (`flush.c:163-186`); PIPT, all aliases | `arm32cacheclean(KADDR(page->pa), PGSZ)` = **clean** by MVA (`c7,c10,1`); adequate for PIPT; no user-alias invalidate now |
| I-cache, exec | `__flush_icache_all` -> `v7_flush_icache_all`: `c7,c5,0` (ICIALLU; vendor comment "I+BTB"), no BPIALL and no dsb/isb inside that function (`cache-v7.S:75-80`) | `arm32cacheflush`: `c7,c5,0` + `dsb`/`isb`; no BPIALL |
| Range path (not used for PTE) | `v7_coherent_user_range` (`flush_icache_range`): D clean to PoU `c7,c11,1`, I invalidate `c7,c5,1`, **BPIALL `c7,c5,6`**, `dsb`/`isb` (`cache-v7.S:271-304`) | not used; the PTE path uses the all-cache operations |
| TLB | `set_pte_ext` + TLB maintenance; `isb` | `arm32cacheclean(l2/l1)`, `arm32tlbflush` (dsb/isb) |

The `set_pte_at` path does not use the range/BPIALL path; no BPIALL is added
to the exec-PTE path.  Our I-cache op already has `dsb`/`isb` (the vendor
helper does not).  The vendor flushes before the PTE; ours flushes after the
PTE but before the TLB fill, so the user cannot fetch until both are done.

**Other causes looked at, with evidence:**

- Page recycled before the file read completes: `pio`
  (`sys/src/9/port/fault.c:322-430`) allocates `newpage(1, nil, ...)` and
  keeps the only reference (`ref=1`); the segment map slot `*p` is set
  **after** the `c->dev->read` and `cachepage`.  The page allocator only
  reuses `ref=0` pages, so the in-flight page cannot be handed out.
- Page handed out while a previous owner is mapped: `dupseg`
  (`sys/src/9/port/segment.c:161-245`) `sameseg`s read-only text and
  `ptecpy`s data pages with a ref++; the old owner keeps its ref until
  `putseg`/`putpage`.  `arm32mmurelease` (`sys/src/9/arm/mmu.c:304-321`)
  frees only the L1 and its L2 tables, then `arm32mmuswitch(0)`; the user
  pages are freed by the segment, not there.
- ASID/TLB on rfork+exit: `arm32setttbr0` writes TTBR0 with no ASID
  (`sys/src/9/arm/l.S`), and `arm32mmuswitch` issues `TLBIALL` before every
  table switch; `forkreturn`/`mmuinstall` call it for the child's fresh L1.
  There is no ASID to go stale, and no TLB entry survives a switch.

The `TEXT sig` image (`0xac2fc48d` on virt) is read through the user mapping
after `mmuput`; if the tablet prints the same signature, the text page
bytes are the image and the remaining fault is not the page fill.

## Next

See `input-plan.md`: touch is the input.  The first input flash is a
read-only probe/diagnostic for the MMS-449 on i2c1 (power `vddsim2`, probe
0x48/0x20, print ID/info and raw touches), then the on-screen keyboard.
Keypad is only a cheap by-product if the GPIO work provides it; USB OTG
keyboard is last and only if host mode is proven.
