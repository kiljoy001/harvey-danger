# goyave system plan (arm32)

Status: plan only.  No merge, no port.  Two sources of building blocks:

1. `dtb-pdma`, **platform-independent features only** — the 64-bit board
   work is not carried over.
2. `hellatablet`, the same SC8830 tablet: its platform-free cores, built for
   Harvey userland behind thin adapters.

**Out of scope: gpufs, rgafs and the RK/Bengal driver work.**

## 1. From dtb-pdma (platform-independent)

Base `093d09cf4`; 115 commits (113 non-merge); `dtb-pdma` touches **0**
files under `sys/src/9/arm` or `util/arm`.  Dry merge on a throwaway
worktree: 2 conflicts only (`AGENTS.md`, `util/arm64/build_emu.py`); both
sides also changed `sys/src/9/port/portfns.h` (auto-merges).

| Feature | arm32 counterpart |
| --- | --- |
| `#P`/devpnp (~17 commits): discovery, claims as open files, `owner`, `regs`, groups, `#P/platform` | `sys/src/9/arm/devpnp.c` on the arm32 MMU and SC8830 GIC-400, fed by the bootloader DTB; `regs` reuses `hwguard` |
| DTB/FDT (~15): parse, reserved ranges, RAM banks, board identity | arm32 `fdt.c` for the goyave DTB (handed over at tags/dt, currently ignored) |
| claims/domtake (~6): lifecycle, race serialisation, IOMMU domain on claim | generic claim model; `domtake` is a no-op without an IOMMU |
| generic PDMA (`bf4d8a514`, `fab97f366`): arena as file-held chunks, cached/uncached, clean/inval, zeroing | generic; only the mapping hook is arch (`segattachps` + Physseg). SC8830 DMA is all < 4 GiB |
| shared `port/` (5 files, 73 lines): `PTENCRAM`, `SG_NCRAM`, `Physseg.release`/`attach`, `segattachps` | applies as-is; **`sys/src/9/arm/mmu.c` must add `PTENCRAM`** (normal non-cacheable, not `L2Device`) |
| userland `#P` client pattern (`claimnode()`, bases from `#P`) | pattern only; apply when an arm32 service needs it |
| 32-bit Dis engine | **not in dtb-pdma** (that is infernode's 64-bit VM).  `dis32` (22 commits) and `disvm-threads` (34) off `bf644f747`, which arm32-port already has; needs an ARM32 `disvm` |
| tooling | host Python (`mk-sdimg`, `pack_boot`, `fbdump2png`), unchanged |

Integration: new branch off `arm32-port`, `git merge --no-ff dtb-pdma`, no
rebase, no rewrite; resolve the two files; arm32 follow-ups as separate
commits.

## 2. From hellatablet

Source: **commit `704b1c0`**, exported read-only (git archive, `chmod a-w`)
to `ports/goyave/upstream/hellatablet-704b1c0`, which is git-ignored
(`ports/goyave/.gitignore`).  All claims below were read from that export.

### 2.1 What was verified

`src/` has 50 `.c` and 33 `.h` files.  **16 were read**: `input9core.h/.c`,
`input9.c`, `draw9.h`, `draw9c.h`, `drawcore.h`, `draw9mem.h`,
`wm9core.h`, `regcore.h`, `p9.h`, `il.h`, `font9.h`, `tilegrid.h`,
`device.h`, and `docs/DEVICE-PROFILE.md`.  All 26 test sources under
`tests/` were listed, three were read in part (`input9core_test.c`,
`draw9mem_test.c`, `wm9core_test.c`), plus the `tilegrid-test` target in
`Makefile`.  Wada's own UI, media, browser and the Android HAL code were
not examined: they are not in the reused set.

The split is explicit in the sources: `wm9core.h:7` "No POSIX/OS calls live
here", `input9core.h:16` "Only standard C: the POSIX adapter
(src/input9.c)...", `draw9mem.h:9` "No files, windows, input or Wada
screens live here".

### 2.2 Reuse table

Harvey has the libraries, but not for ARM32: `sys/src/libc` (built),
`sys/src/libthread`, `sys/src/lib9p`, `sys/src/libbio`.  libthread needs an
ARM32 context switch and lib9p an ARM32 build.  hellatablet's Android layer
(bionic, `deps/androidsys`, gralloc/hwc) and its plan9port libraries are
replaced by Harvey libc / libthread / lib9p.

| hellatablet | Role | Needs from Harvey | First arm32 QEMU test |
| --- | --- | --- | --- |
| `input9core.c/.h` | MT/key → `down/move/up/hold/key`, profile rotation, 250 ms hold | libc only | `tests/input9core_test.c` |
| `tilegrid.c/.h` | paged tile layout + tap/double-tap/long-press/drag/resize | libc only | `tools/tilegrid-test.c` |
| `draw9.*`, `draw9c.*`, `drawcore.*`, `draw9mem.*` | draw wire protocol, client batching, op core, memory raster | libc; transport is a byte sink | `tests/draw9mem_test.c`, `draw9c_test.c` |
| `wm9core.c/.h` | WM/shell state and drawing; host supplies snapshots/input | libc only | `tests/wm9core_test.c` |
| `regcore.c/.h` | app registry state machine | libc only | `tests/regcore_test.c` |
| `regd.c` | registry daemon: spawn/restart apps | libc + libthread + lib9p | `tests/regd_test.c`, later |
| `nsd.c` | namespace daemon over IL | libthread + lib9p + IL | later; needs a network device |
| `p9.c` | 9P client over TCP | `/net` sockets | blocked: no network stack |
| `il.c` | IL (proto 40) over raw IPv6 | raw sockets + threads | blocked, same reason |
| `font9.c/.h` | `.font`/subfont loader for draw9 | libc + `draw9c` | `tests/font9_test.c` |
| `device.c/.h` + `docs/DEVICE-PROFILE.md` | per-board data: panel, touch map, keys, backlight | libc; later DTB + calibration | `device_load()` unit test |
| `apps/*.b`, `dis/wada` | Dis applications | 32-bit Dis VM | `hello.dis` on the arm32 `disvm` |

Adapters replaced (not reused): `input9.c` (Linux evdev + FIFO),
`draw9d.c` (display daemon over sockets), `display_linux.c` (Android fb),
`device.c` (hard-coded device paths and `profile.conf`).  Their Harvey
replacements are thin: a raw-MT source, a byte-sink transport over 9P, a
framebuffer flush, and a DTB/calibration profile loader.

### 2.3 Input path: raw MT in, gestures in the cores

Do **not** reimplement gestures or the rotation map.

```
MIP driver (raw MT: slot, id, x, y, area, pressure, keys)
   -> In9Event records  (type/code/value, input9core.h)
   -> input9core: profile map + 250 ms hold -> "down/move/up/hold/key"
   -> wm9 input lines; tilegrid owns tap/double-tap/long-press/drag/resize
```

The profile map for this panel is already written down:
`touch.xmax 600`, `touch.ymax 1024`, `touch.map "x = W - ry; y = rx"`
(`docs/DEVICE-PROFILE.md:17-19`).  Our MIP parser currently emits decoded
`#t/#m` events; the plan adds a raw-MT side channel from the same packets,
not a second parser.

### 2.4 Draw target: memory raster to the goyave screen

`draw9mem` is the CPU reference (`0xRRGGBBAA` words, `draw9mem.h:7`).  The
goyave target is a thin flush of image 0 to the framebuffer (1024x600,
stride 4096) through a `#P` claim once arm32 `#P` exists, or an fb device
before that.  No GPU target.  Correctness is proved by `draw9mem_test` on
arm32 first, then by a framebuffer dump on hardware.

### 2.5 Device profile from DTB + calibration

`device_defaults()` already carries the SM-T113 values (1024x600, the touch
map above); `device_load()` reads `profile.conf`.  Later the profile is
seeded from the DTB (`panel`, `touch`, `keys`) and from a first-run
calibration for the raw touch map, so the cores stay data-driven.

## 3. Remaining gaps

- **eMMC**: no arm32 storage driver; the root is the kernel-embedded
  userland.  Needs the SDHCI/eMMC path and #P/DMA to mount a real card.
- **Power/suspend**: no PMIC/regulator or suspend path in the arm32 kernel.
- **Wi-Fi**: no network stack at all (`/net` absent), so `p9`, `il`, `nsd`
  cannot run; the vendor SDIO/Wi-Fi stack is not in the arm32 tree.
- **USB console**: the CDC-ACM plan and the read-only probe exist; the
  gadget driver is not written.

## 4. Order

1. ARM32 builds of `libthread` and `lib9p`; a test runner in the QEMU virt
   image.
2. Port the pure cores + their tests (input9core, tilegrid, draw9*, wm9core,
   regcore, font9) and run them in arm32 QEMU.
3. Raw-MT side channel in the touch driver + the Harvey input adapter.
4. `draw9mem` flush to the goyave framebuffer; pixel test in QEMU, then on
   hardware.
5. `regd`, then Dis: merge `dis32`/`disvm-threads`, add the ARM32 `disvm`,
   run `hello.dis` and the apps.
6. In parallel, dtb-pdma platform work (`PTENCRAM`, FDT, `devpnp`, arena),
   because the fb `#P` claim and the DTB profile depend on it.

Gates: arm32 virt to `%`; goyave and `ARM32TOUCHDIAG=1` builds; the three
existing host tests; each new core test PASS in arm32 QEMU; default goyave
image builds; aarch64 build/tests unaffected (dtb-pdma merge only).

## 5. Open questions

1. Where the raw-MT stream lands: a new `#t` mode or a separate device.
2. libthread for ARM32 needs its context-switch assembly; not verified yet.
3. Whether the Dis VM ships as a user program (as on arm64) or in-kernel;
   `dis32` assumes a userland runner.
