# arm32-port ↔ dtb-pdma parity plan (platform-independent scope)

Status: plan only, no merge.  Scope corrected: only the platform-independent
features of `dtb-pdma` are in scope for arm32.

**Out of scope: gpufs, rgafs and the RK/Bengal driver work (64-bit board
material).**

## 1. Branch facts

| | |
| --- | --- |
| Common base | `093d09cf4` (2026-11-19) |
| `dtb-pdma` | 115 commits (113 non-merge), 204 files |
| `arm32-port` at this writing | `d06b6181e` |
| `dtb-pdma` files under `sys/src/9/arm` or `util/arm` | **0** |

The merge cannot textually conflict with the ARM32 kernel; parity is
additive work on `sys/src/9/arm`.

Verification: all 113 non-merge commits listed and stat'ed; code read for
each in-scope group (`devpnp.c` ~2500 lines, `fdt.c/.h`, the `port/` diff,
`build_emu.py`, the claim-race test, the client-side `claimnode()` helper).
The ~30 LKL guest-driver patches are out of scope by this correction and
were only seen at config/diffstat level.

## 2. In-scope inventory

### 2.1 `#P`/devpnp — the platform bus (~17 commits)

`bf4d8a514` `fab97f366` `3b4bc65ef` `bf8f1a9da` `9d461bd34` `f95d92608`
`9d2584650` `1a2a5fb2f` `93975ccc1` `e8154815f` `5117d4f51` `96249845d`
`1562a7bf1` `7060697d8` `b9d3951b1` `92d429fe4` `3c631bab5`

Discovery from the device tree (`reg/size/irq/irqflags/compatible/class/
family/parent/windows`), exclusive and shared claims held by an open file,
`owner`, register access through `regs` (a bus error comes back as
`regs: bus error`), groups (`harvey,group`), compound devices, and
`#P/platform` identity.

- **arm32:** a `devpnp.c` on the ARM32 MMU (1 MiB sections + coarse pages)
  and the SC8830 GIC-400 SPI model, built from the DTB the goyave
  bootloader already passes.  `regs` is the file-based form of `hwguard`.
  No IOMMU: the "unisolated" path is the one that exists.

### 2.2 DTB/FDT platform (~15 commits)

`5ff60f4f9` `de0d169b6` `0585d2c8d` `0d82d315e` `3541ebd29` `f2be37741`
`a0d768c30` `2108c7d52` `43ace7002` `88d3823c7` `c19aefd66` `aeb722fd2`
`9889c4050` `7f69b3eed` `75874fe38` `185f1b426`

FDT parse, reserved ranges, RAM banks, board identity, `/chosen/harvey,ram`
fallback.

- **arm32:** an `fdt.c` reading the bootloader DTB (already handed over at
  tags/dt, currently ignored in `start.c`); platform identity from
  `compatible` plus the fixed SC8830 window table.

### 2.3 Claims and domtake (~6 commits)

`e8154815f` `f95d92608` `9d2584650` `1a2a5fb2f` `93975ccc1` `5117d4f51`

Claim lifecycle, race serialisation, IOMMU domain attach on claim
("domtake"), fault revoke, fail-closed.

- **arm32:** the claim model is generic; `domtake` degenerates to a no-op
  where there is no IOMMU.  Keep the interface so a board with an IOMMU can
  supply one.

### 2.4 Generic PDMA (~2 commits plus parts of 2.1)

`bf4d8a514` `fab97f366`

DMA arena as chunks held through files: per-chunk `cached`/`uncached`,
clean/inval, map-only-your-chunk, zeroing, lifetime by files and mappings,
sub-4 GiB placement.

- **arm32:** the model is generic and applies unchanged; only the mapping
  hook is arch-specific (`segattachps` + a Physseg).  SC8830 is 32-bit, so
  every DMA address is below 4 GiB.  The arena can live in the 1 GiB at
  0x80000000.

### 2.5 Shared `port/` changes (5 files, 73 lines)

`fault.c` `segment.c` `sysseg.c` `portdat.h` `portfns.h`: `PTENCRAM`,
`SG_NCRAM`, `Physseg.release`/`attach`, `segattachps()`.

- **Applies as-is.**  One arm32 follow-up is mandatory:
  `sys/src/9/arm/mmu.c:mmuput()` maps `PTEUNCACHED` to `L2Device` and knows
  no `PTENCRAM`, so a DMA segment would be Device or cached; arm32 needs a
  normal-non-cacheable L2 attribute.

### 2.6 Userland changes

The `#P` client pattern: `claimnode()` (shared vs exclusive), bases taken
from `#P` instead of hard-coded, `#P/dma` chunks.

- **arm32:** the pattern is portable C; the arm32 tree has in-kernel touch
  and USB drivers today, so there is no userland #P client yet.  Apply the
  pattern to any arm32 service that grows one; do not port the OPi service
  set.

### 2.7 Dis engine, 32-bit form (~13 commits here, plus two other lines)

`4bce26960` `7f5f4ab37` `eb98d82a3` `a4fd042c2` `85ffc9afe` `111e17c21`
`28dba04a2` `133b7e718` `9df8d3729` `485d944c8` `2b8a6c811` `b4046df72`
`2fbb33450`

`dtb-pdma` imports infernode and builds the **64-bit word** `disvm` user
program for arm64.

- **arm32:** the **32-bit WORD** build, which is not on `dtb-pdma`:
  `dis32` (22 commits) and `disvm-threads` (34) branch from `bf644f747`,
  which `arm32-port` already contains.  Need an ARM32 `disvm` (asm-arm32.S,
  32-bit link script) embedded as a user program through
  `util/arm/build_kernel.py`, and the dis32/disvm-threads work merged.
  Parity therefore needs a second merge; the two lines do not overlap.

### 2.8 Tooling

`mk-sdimg.py` multi-board image, `pack_boot.py --ram`, the Android
boot-image test, `fbdump2png`, BUILDME pointers.  Host Python, applies
unchanged; the goyave's own `mkbootimg` path is unaffected.

## 3. Classification

| | |
| --- | --- |
| applies as-is | `port/` hooks, tooling, docs, the claim-client pattern |
| needs an arm32 counterpart | devpnp, FDT/platform identity, `PTENCRAM` in `mmu.c`, the DMA arena mapping, the 32-bit Dis engine |

## 4. Conflicts

Dry merge in a throwaway worktree (`git merge --no-commit --no-ff` then
abort): **2 conflicts**, 204 files changed.

```
CONFLICT (content): Merge conflict in AGENTS.md
CONFLICT (content): Merge conflict in util/arm64/build_emu.py
```

Files both sides changed since the base:

```
AGENTS.md
sys/src/9/port/portfns.h      (auto-merges)
util/arm64/build_emu.py
```

`AGENTS.md`: keep both narratives.  `build_emu.py`: arm32-port carries the
32-bit `gen` include, dtb-pdma the infernode import — keep both, with the
32- and 64-bit targets explicit.  No conflict is possible in `sys/src/9/arm`.

## 5. Integration

1. `git switch -c arm32-parity arm32-port` (no rebase, no rewrite).
2. `git merge --no-ff dtb-pdma`; resolve only the two files above.
3. Gates (section 6).  The merge must leave arm32 unchanged.
4. Separate commits on `arm32-parity`: `PTENCRAM` in `mmu.c`; arm32 `fdt.c`
   + platform identity; arm32 `devpnp.c` + DMA arena (with `hwguard`
   behind `regs`); then merge `dis32`/`disvm-threads` and add the ARM32
   `disvm` build.

## 6. Test gates

After the merge: arm32 virt build + QEMU to `%`; goyave build and
`ARM32TOUCHDIAG=1` build; `util/arm/test_touch.c`, `test_touchhw.c`,
`test_usbprobe.c`; default goyave image builds.  aarch64 unaffected:
`util/arm64/build_kernel.py`, `test_fdt.py`, `test_packboot.py`,
`test_pnp_race.py`.

After each arm32 parity commit: the same, plus a QEMU test of the new piece
(an FDT fixture from the goyave DTB; a #P claim test against a fake tree; a
DMA chunk test in QEMU RAM).

## 7. Gaps

1. The goyave DTB has not been parsed on hardware; its `compatible`,
   `memory` and `/chosen` content is unknown until it is.
2. arm32 has no interrupt-to-file path, which `#P/<node>/wait` needs.
3. Whether the 32-bit Dis VM ships as a user program or in-kernel is not
   settled.
