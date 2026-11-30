# arm32-port ↔ dtb-pdma parity plan

Status: plan only.  No merge has been made, no history rewritten.  This
document inventories what `dtb-pdma` carries, what of it arm32 can take
as-is, what needs an ARM32 counterpart, and what is RK3566/Bengal-specific
with no SC8830 equivalent.  Integration method and test gates are at the
end.

## 1. Branch facts

| | |
| --- | --- |
| Common base | `093d09cf4` "Keep device firmware out of the repository" (2026-11-19) |
| `dtb-pdma` | 115 commits (113 non-merge), 204 files, ~12k inserted lines in `sys/src` + `util` |
| `arm32-port` at this writing | `cca66f486` |
| Files under `sys/src/9/arm` or `util/arm` touched by `dtb-pdma` | **0** |
| Other lines off the same base | `dis32` (22 commits), `disvm-threads` (34), `dtb-platform` (27) |

`dtb-pdma` does not touch the ARM32 tree at all, so a merge cannot textually
conflict with the arm32 kernel.  Parity is therefore additive work on
`sys/src/9/arm`, not conflict resolution.

Note: two commits share the subject "Keep device firmware out of the
repository" (`093d09cf4` and `9f5e5304b`); they are different commits on the
two lines.

## 2. How this was verified, and how much

- **All 113 non-merge commits** (115 including merges) were listed and their
  full diffs stat'ed; the complete 204-file diffstat was reviewed.
- Code was read in every feature group, not just subjects: 
  `doc/drivers/platform-bus.md`, `sys/src/9/aarch64/devpnp.c` (claim, DMA,
  IOMMU paths), `fdt.h`/`platform.c`/`main.c` boot flow,
  `sys/src/9/port/{fault,segment,sysseg,portdat,portfns}.*` diffs,
  `util/arm64/build_emu.py` and `build_userland.py`, `sys/src/cmd/gpufs/gpufs.c`,
  `sys/src/cmd/rgafs/rgafs.c`, `sys/src/cmd/gpiofs/gpiofs.c` (claim helper),
  the `touchfs` commit, `util/arm64/mk-sdimg.py`/`pack_boot.py` change sets,
  the claim-race test, and `sys/src/9/arm/mmu.c` for the PTENCRAM question.
- The LKL group (~30 commits) was examined at the level of its family
  configuration, DTS and boot wiring; the individual vendor-driver patches
  inside the LKL guest were not read line by line.  That is stated rather
  than implied: **113/113 commits seen; roughly 80 read in code-level
  detail; the ~30 LKL guest-driver patches only at family/DTS/config
  level.**

## 3. Inventory by subsystem

Counts are by primary area; several commits span two (e.g. a BMP280 driver
and its #P claim).

### 3.1 `#P`, the platform bus, claims, IOMMU (~17 commits)

`bf4d8a514` `fab97f366` `3b4bc65ef` `bf8f1a9da` `9d461bd34` `f95d92608`
`9d2584650` `1a2a5fb2f` `93975ccc1` `e8154815f` `5117d4f51` `96249845d`
`1562a7bf1` `7060697d8` `b9d3951b1` `92d429fe4` `3c631bab5`

- `sys/src/9/aarch64/devpnp.c` (~2500 lines): discovery from the device
  tree, per-node `reg/size/irq/irqflags/compatible/class/family/parent/
  windows/claim/owner/regs/wait`, groups (`harvey,group`), compound-device
  parenting, shared claims, the DMA arena, per-claim IOMMU domains, fault
  revoke, `/platform` identity.
- Design doc `doc/drivers/platform-bus.md`.
- **Classification: (b) arm64-only, arm32 counterpart needed.**
  - arm32 equivalent: a `sys/src/9/arm/devpnp.c` built on the ARM32 MMU
    (1 MiB sections + coarse L2 pages, `sys/src/9/arm/mmu.c`) and the
    SC8830 GIC-400 model, fed from the DTB the goyave bootloader already
    passes (the same blob `mkbootimg` puts at `dt @167936`).  `#P/<node>/regs`
    is a natural fit for the gated SC8830 blocks: its bus-error return is
    the file-based form of `hwguard`'s "fault at <addr>".
  - No IOMMU on SC8830 for these blocks: the fail-closed path degenerates
    to the documented "no IOMMU -> unisolated" case; the code must not
    assume an `iommus` property.
  - The `wait`/`irq` files need the ARM32 interrupt plumbing (GIC-400 SPI
    IDs are already how the kernel gets IRQs; the file layer does not
    exist yet).

### 3.2 PDMA: the DMA arena and chunks (~2 commits plus parts of 3.1)

`bf4d8a514` (arena as chunks), `fab97f366` (regs as files)

- The arena/chunk model, `cached`/`uncached` per chunk, clean/inval,
  map-only-your-chunk, lifetime by files, zeroing, sub-4 GiB placement.
- **Classification: (a) design and most code apply; (b) the mapping hook is
  arch-specific.**
  - The shared `sys/src/9/port` changes are (a) and apply as-is
    (see 3.4).
  - The chunk implementation lives inside `aarch64/devpnp.c`; an arm32
    arena needs `segattachps` + a Physseg, which the port changes provide.
  - SC8830 is 32-bit: every DMA address is below 4 GiB, so the RK3566
    "largest bank below 4 GiB" rule is trivially satisfied; the arena can
    live in the 1 GiB at 0x80000000.
  - Coherency: SC8830's peripherals are not cache-coherent; the
    `uncached`/`clean`/`inval` rules matter exactly as on RK3566.

### 3.3 DTB platform, FDT and board identity (~15 commits)

`5ff60f4f9` `de0d169b6` `0585d2c8d` `0d82d315e` `3541ebd29` `f2be37741`
`a0d768c30` `2108c7d52` `43ace7002` `88d3823c7` `c19aefd66` `aeb722fd2`
`9889c4050` `7f69b3eed` `75874fe38` `185f1b426`

- `aarch64/fdt.c` + `fdt.h`: FDT parse, reserved ranges, every RAM bank,
  device classes, board model, `fdtselectram`, `/chosen/harvey,ram`
  fallback, platform identity through `#P/platform`.
- **Classification: (b) arm64 code, directly portable in shape.**
  - arm32 equivalent: an `fdt.c` for ARM32 reading the goyave DTB; the
    bootloader already hands one over, the kernel currently ignores it
    (`sys/src/9/arm/start.c`, `mkbootimg` tags at 0x100).
  - The SC8830 physical map is fixed and small (the `__hardware-sc8830.h`
    windows), so the arm32 platform identity can come from the DTB
    `compatible` plus that table, not from a 64 GiB bank walk.
  - `#P/platform`'s `board` vocabulary needs an `sc8830`/`goyave` value.

### 3.4 Shared `port/` changes (~73 lines, 5 files) — (a) as-is

`fault.c` `segment.c` `sysseg.c` `portdat.h` `portfns.h`:

- `PTENCRAM` (uncached *normal* memory, distinct from Device), `SG_NCRAM`,
  `Physseg.release`/`Physseg.attach`, `segattachps()`.
- These are architecture-neutral and merge cleanly.  **One arm32 follow-up
  is mandatory**: `sys/src/9/arm/mmu.c:mmuput()` maps `PTEUNCACHED` to
  `L2Device` and knows no `PTENCRAM`; an arm32 DMA segment would therefore
  be mapped Device or cached.  arm32 needs a normal-non-cacheable L2
  attribute (TEX/C/B) for `PTENCRAM`, and the same in the section path.

### 3.5 Userland services become `#P` clients (~1 commit + edits inside 3.1)

`gpiofs`, `i2cfs`, `sdcard`, `sdio`, `usbpower`, `gmac`, `o9xhci`, `emmc`,
`emmclog`, `keyroot`, `o9random`, `drvkit`, `drvman` gain a `claimnode()`
helper and discover their bases from `#P` instead of hard-coding them.

- **Classification: (a) the client pattern is portable C; (b) these
  services are the OPi line's userland drivers.**
  - arm32/goyave equivalent: the tablet currently drives touch and USB
    *in-kernel* (`touchfs.c`, `touchhw.c`, `usbprobe.c`).  A userland
    service model needs `#P` first (3.1); until then, the arm32 in-kernel
    drivers are the counterpart, and the claim pattern has no arm32 user
    yet.

### 3.6 gpufs / gpucc — RK3566/8 Mali G52 (~21 commits)

`267266d7e` `1cc5897a8` `5d846355f` `1d2386734` `6d9f13f95` `dc2085e63`
`733a8ade4` `137a16fee` `57b302ee7` `afdf059b9` `7d1a65103` `12227de05`
`8e0636999` `bb0811233` `7d674251f` `f0d093ee9` `02a280cc5` `e0dd64112`
`51fc478f4` `60c0e9d6a` `f06fe73d4`

- Power/clock/reset of PD_GPU through #P, Mali identification, tiler and
  shader jobs, quadtest, fbdump, fragmentation experiments, `gpucc`
  compiler.
- **Classification: (c) RK3568/66-specific; no SC8830 counterpart in this
  branch.**
  - The parity item is the *mechanism*: a `gpufs` that drives a GPU through
    `#P` + DMA chunks.  Whether the goyave has a usable GPU must be taken
    from `ports/goyave/upstream` (vendor GPU driver) before any arm32
    family is planned; the SC8830 clock tree names a `clk_gsp`, not a
    Mali Bifrost.  This is a gap, not an assumption.

### 3.7 rgafs — RK3568 RGA2 (~2 commits)

`d14622273` `174a4b472`

- **Classification: (c) RK3568-specific.**  No RGA2 on SC8830; the closest
  SC8830 blocks are the GSP/display path.  Not a parity item.

### 3.8 draw9 / drawd / fbdump (~3 commits)

`f5c4160e7` `0f969afff` `60c0e9d6a`

- A design for `/dev/draw` on Harvey, fbdump to PNG, rationale.
- **Classification: (a) documentation + host Python; the draw9 design is
  arch-neutral.**  The arm32 screen console (`goyave.c` fb) is the
  counterpart consumer, not a port.

### 3.9 Dis engine / emu (~13 commits on dtb-pdma)

`4bce26960` `7f5f4ab37` `eb98d82a3` `a4fd042c2` `85ffc9afe` `111e17c21`
`28dba04a2` `133b7e718` `9df8d3729` `485d944c8` `2b8a6c811` `b4046df72`
`2fbb33450`

- Imports infernode's libinterp into `util/arm64/emu/inferno`, builds a
  freestanding `disvm` user program for `aarch64-none-elf`
  (`util/arm64/build_emu.py`), embeds it as a boot file
  (`aarch64/boot.c:747`), and runs Limbo modules (hello, cat, ls, ...).
  This is the **64-bit word** VM (infernode).
- **Classification: (b) arm64-only, and not the arm32 engine.**
  - arm32 needs the **32-bit WORD** build.  That work is *not on
    dtb-pdma*: it is `dis32` (22 commits) and `disvm-threads` (34), both
    branching from `bf644f747` — which **arm32-port already contains** —
    while `dtb-pdma` branched from `093d09cf4` and re-imported infernode
    separately.  Merging dtb-pdma does not give arm32 a Dis engine.
  - arm32 equivalent: the 32-bit WORD VM from dis32/disvm-threads, built
    for ARM32 as a Harvey user program (32-bit ELF, `asm-arm32.S`,
    `disvm.ld` for 0x10000, embedded through `util/arm/build_kernel.py`),
    plus the arm32 kernel's userland loader (already works: `/boot/init`).
  - `disvm-threads` also carries V8/d8 and namespace work that a desktop
    Dis story needs.
  - Parity therefore needs **two merges**: dtb-pdma for the platform, and
    dis32/disvm-threads (or a squash of them) for the Dis engine; they do
    not overlap textually with each other.

### 3.10 LKL, Bengal, Borneo, RK356x eMMC (~31 commits) — (b)/(c), out of scope

`e6c159301` `e9b8d457a` `60c6d1046` `3c631bab5` `4c197138c` `017f2dc07`
`9226787a8` `4df4a3658`
`4ee5c5b8d` `a5ecda173` `f7f4f2b60` `961a015c4` `34dd45967` `9d461bd34`
`89d580506` `cdfff7317` `4fec06341` `b668cbcee` `6bb0641f6` `3a0db4882`
`399dffe7b` `5d456fc5a` `0ff00b579` `5cc576bea` `ac9db04df` `d6f6ac07f`
`03f9b6b98` `2d3bdba95` `d840ece64` `84deaf418` `41723be00` `d0e9dfd0f`

- LKL guests for RK356x eMMC/SDHCI, SM6115 (Bengal) cameras/CSI, PMIC,
  ADSP/APR sound, QMI modem (WDS/VOICE/WMS/IPA), WCN3990 Wi-Fi, the
  QUP/iommu (`qcsmmu.c`), and the borneo claim rules.
- **Classification: (b) aarch64 infrastructure, (c) SoC-specific.**  There
  is no SC8830 LKL family and no reason to run Linux kernel code on the
  tablet for parity: the goyave counterparts are the vendor eMMC/SDIO/
  modem drivers in `ports/goyave/upstream`, not LKL.  The merge brings the
  code; the arm32 port does not use it.

### 3.11 touchfs — a touchscreen as 9P (~1 commit)

`7ba522aee`

- `sys/src/cmd/touchfs/touchfs.c` (462 lines): `/srv/touch` with `events`
  (one line per frame, per-open queues) and `status`.  The frame source is
  a Linux evdev input device inside an LKL guest (`/srv/lkl`), decoded from
  evdev protocol-B slots; a native driver can replace the source without
  changing the files.
- **Classification: (b) userland, source-coupled to LKL.**  arm32
  counterpart: the existing in-kernel touch server
  (`sys/src/9/arm/touchfs.c`, `#t`/`#m`) already produces the same
  information; a userland touchfs on arm32 would take frames from that or
  from a future `#P` interrupt file, not from LKL.

### 3.12 Util tooling (~7 commits) — (a) as-is

`6415814a1` `49931e230` `5e4a6f7d0` `735733043` `59c131005` `60c0e9d6a`
`bb11f5e3b`

- `mk-sdimg.py` multi-board one-image-per-ISA, `pack_boot.py` `--ram`,
  Android boot-image test, `fbdump2png.py`, BUILDME pointers.
- Host Python; applies to arm32 unchanged where the board can use an SD
  image.  The goyave boots from its own `mkbootimg` path, so the SD image
  builder is not on the critical path.

### 3.13 Docs (~6 commits) — (a) as-is

`47c6c9c21` (caldev design), `0f969afff` (draw9), `f5c4160e7`, gpufs and
LKL AGENTS.md updates, `5e4a6f7d0` (one-image runbook).  Merge as text;
AGENTS.md conflicts (below).

## 4. Classification summary

| Class | What | Share of the branch |
| --- | --- | --- |
| (a) applies as-is | port/ hooks, host Python tools, docs, #P client pattern | ~58 files |
| (b) arm64-only, arm32 counterpart named | #P/devpnp, PDMA/arena, FDT+platform identity, emu/Dis engine, touchfs | ~90 files; the core parity work |
| (c) SoC-specific, no SC8830 counterpart | gpufs (Mali G52), rgafs (RGA2), LKL/Bengal/RK356x | ~120 files; merge-only |

(The file counts overlap: a commit can add code in (b) and docs in (a).)

## 5. Expected conflicts

### 5.1 Actual dry merge

Run in a throwaway worktree (`/tmp/opencode/parity-merge`, removed after):

```
git worktree add --detach /tmp/opencode/parity-merge arm32-port
git merge --no-commit --no-ff dtb-pdma
```

Result: **2 conflicts**, 204 files changed:

```
CONFLICT (content): Merge conflict in AGENTS.md
CONFLICT (content): Merge conflict in util/arm64/build_emu.py
```

Files changed by both sides since the base (the semantic overlap):

```
AGENTS.md
sys/src/9/port/portfns.h
util/arm64/build_emu.py
```

- `AGENTS.md`: both lines appended their own narrative; resolve by keeping
  both sections (arm32 touch/USB + aarch64 #P/LKL/gpufs).
- `util/arm64/build_emu.py`: arm32-port carries `bf644f747`'s `gen` include
  for the 32-bit canonic tables; dtb-pdma's build_emu.py imports infernode
  and builds the 64-bit `disvm`.  Resolve by keeping both include paths and
  both table generators; this is where the 32-bit/64-bit split must be
  explicit (separate targets, not one flag).
- `sys/src/9/port/portfns.h`: auto-merges (the only shared port file with
  additions on both sides); verify `segattachps` is declared once.

### 5.2 Semantic conflicts (no textual conflict, real work)

- `sys/src/9/arm/mmu.c` has no `PTENCRAM`: DMA segments would map Device or
  cached.  Must be fixed before any arm32 #P mapping.
- `sys/src/9/arm/config.c`, `start.c`, `main.c`: no FDT, no #P device
  table, no platform identity.  The merged aarch64 code does not provide
  these for arm32.
- `sys/src/9/arm/touchfs.c`, `touchhw.c`, `usbprobe.c`, `hwguard.c`: the
  arm32 in-kernel drivers have no #P counterpart; they stay as they are
  until arm32 #P exists.
- The profclock fix (`userureg`) and the touch/USB commits are untouched by
  the merge (0 files under `sys/src/9/arm`), so no risk there.
- `util/arm/build_kernel.py` embeds userland itself; the aarch64
  `build_userland.py` does not apply.  The Dis `disvm` embedding for arm32
  needs its own hook.

## 6. Integration method

1. `git switch -c arm32-parity arm32-port` (no rebase, no rewrite).
2. `git merge --no-ff dtb-pdma`, resolve only `AGENTS.md` and
   `util/arm64/build_emu.py`.
3. Build gates immediately (section 7).  The merge must leave arm32
   building and booting unchanged, because it touches no arm32 file.
4. Then, as separate commits/PRs on `arm32-parity`:
   - arm32 `PTENCRAM` in `mmu.c` (L2 normal-non-cacheable) — smallest,
     unblocks everything DMA.
   - arm32 FDT reader + platform identity (`sc8830`/`goyave`), fed by the
     bootloader DTB.
   - arm32 `devpnp.c` (discovery/claim/regs/wait) and the DMA arena on the
     arm32 MMU, with `hwguard` behind `regs`.
   - emu/Dis: merge `dis32`/`disvm-threads` into `arm32-parity` **after**
     dtb-pdma, then add the ARM32 `disvm` build (32-bit WORD) as a
     userland boot file; keep the arm64 and arm32 VM builds separate.
   - userland services (#P clients) only where an arm32 service exists.
5. RK3566/Bengal code is merged but unused on arm32; it must not gain arm32
   build dependencies.

## 7. Test gates

After the merge (step 2):

- `python3 util/arm/build_kernel.py --board virt` + QEMU virt to the rc
  prompt (`HARVEY-ARM32 RC START`, `%`).
- `python3 util/arm/build_kernel.py --board goyave` and
  `ARM32TOUCHDIAG=1 --board goyave` build.
- Host tests: `util/arm/test_touch.c` (16 parser cases),
  `util/arm/test_touchhw.c` (ADI/I2C), `util/arm/test_usbprobe.c`.
- Default goyave image (`mkbootimg`) still builds; sha recorded.
- aarch64 unaffected: `util/arm64/build_kernel.py`, `test_fdt.py`,
  `test_packboot.py`, `test_pnp_race.py` (and the gpufs tests, which need
  hardware, skipped off-board).

After each arm32 parity commit: the same arm32 gates, plus a QEMU test for
the new piece (e.g. an FDT fixture parsed from the goyave DTB, a #P claim
test with a fake tree, a DMA chunk test in QEMU where the arena is real
RAM).

## 8. Gaps / open questions

1. **GPU**: is there a usable GPU on the goyave (SC8830) at all?  Nothing
   in `ports/goyave/upstream` was examined for this plan beyond the clock
   tree (`clk_gsp`); gpufs is not a parity item until that is answered.
2. **Dis engine ownership**: dis32/disvm-threads are a separate line; the
   order of the two merges and whether the 32-bit VM ships as a user
   program or in-kernel is a design decision not settled here.
3. **#P and userland vs in-kernel drivers on arm32**: the goyave currently
   drives touch/USB in the kernel.  Moving to userland services is a
   direction, not a requirement, and would need an arm32 #P first.
4. **SC8830 IRQ model**: GIC-400 spis are already used by the kernel; a
   `wait`-style file needs an interrupt-to-file path that does not exist
   on arm32 yet.
5. **LKL on arm32**: not planned; the SC8830's own vendor drivers are the
   counterpart.  No arm32 LKL family exists.
6. **DTB**: the goyave bootloader DTB has not been parsed yet; its
   `compatible`/`memory`/`chosen` content must be read on hardware before
   the arm32 platform identity can be written.
