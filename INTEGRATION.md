# Integrating Harvey's active branches into one history

Status: **comparison and plan committed for review. No merge has been
performed yet.**

This branch, `integration`, was cut from `arm32-touch-irq`
(`3153fbf67`, 2026-11-30), the newest goyave lineage.  The old upstream
`main` is preserved locally as `upstream-2022-main` (`bf084ee78`); `main`
and our branches share no history, so nothing here is merged into `main`.
When the work is integrated, `integration` becomes `main` (the
coordinator does that with Scott's OK).  Nothing is pushed; no branch is
rebased, squashed, rewritten or amended.  All merges are `git merge
--no-ff`.

Each branch is evaluated for whether it is the most advanced version of
its subsystem.  A branch that is a strict ancestor of a newer branch is
not merged on its own: its commits arrive through the newer tip, and it
stays as a historical ref.  A partly superseded branch is merged and its
unique pieces are kept.

## Branch inventory at the time of writing

| Branch | Tip | Relation to `integration` | Disposition |
| --- | --- | --- | --- |
| `arm32-system` | `b5dacba25` | Already an ancestor (0 commits not in `integration`) | Contained; no merge commit possible |
| `dtb-platform` | `1562a7bf1` | Ancestor (inside `arm32-system`) | Contained |
| `pdma` | `4ee5c5b8d` | Ancestor (inside `arm32-system`) | Contained |
| `feature/9ring-ipc` | `64f39093c` | Ancestor (inside `arm32-system`) | Contained |
| `feature/arm64-bringup` | `56772bb3f` | Ancestor (inside `arm32-system`) | Contained |
| `opi3-driver-audit` | `6ab922ebd` | Ancestor (inside `arm32-system`) | Contained |
| `dtb-pdma` | `ecab15e6d` | 22 commits ahead, merge base `02a280cc5` | Merge (most advanced GPU) |
| `vmm-hypervisor` | `a0c954ab1` | 47 commits ahead, merge base `093d09cf4` | Merge (most advanced VM/browser) |
| `dis32` | `534315787` | 22 commits ahead, merge base `bf644f747` | **Superseded**: tip is an ancestor of `disvm-threads`; not merged separately |
| `disvm-threads` | `8b22e6dbe` | 34 commits ahead (22 are `dis32`), merge base `bf644f747` | Merge (most advanced Dis) |
| `feature/gpu` | `ce9ecf00b` | 2 commits ahead, merge base `54bdc1df5` | Merge partly: older GPU, but uniquely has the present path |
| `feature/usb` | `fde9f6989` | 2 commits ahead, merge base `54bdc1df5` | **Superseded**: tip is an ancestor of `feature/vps-freeze`; not merged separately |
| `feature/vps-freeze` | `6cbe228a9` | 12 commits ahead (2 are `feature/usb`), merge base `54bdc1df5` | Merge (kernel memory fixes + LKL USB2) |

`upstream-2022-main`, `main`, `gpl-c11`, `micro-kvm`, `arm32-port` and
the other refs are left alone.

## Per-subsystem comparison

"Commits" below counts commits in the branch that are not in
`integration` (or in the named ancestor when noted).  Last commit is the
newest commit touching the subsystem's files on that branch.  Host tests
were run in this worktree on the integration lineage; QEMU-only tests
are cited from the branch record and marked as not re-run.

### GPU (`gpufs`, `gpucc`, GPU docs and framebuffer tests)

| Branch | Version | Evidence | Verdict |
| --- | --- | --- | --- |
| `dtb-pdma` | 22 commits, 21 touch GPU; `sys/src/cmd/gpufs/gpufs.c` 3526 lines (+513/-60 vs `integration`); `contrib/gpucc/tex.{frag,vert}`, `shaderpack_tex.h`, `test_gpufs_fbd.py`, `testdata/quad-fbd-hw19.log`, `quad-fbd-hw20.log`; last `9d7bf190e` (2026-11-30) | `test_gpufs_fbd.py` on its fixtures: **PASS: 5 quad(s), 0 problem(s)** (includes blend sample `0x80007f`). Board runs documented in `doc/drivers/gpu-bringup.md`: tiled clear, fill, textured quad, blend, arbitrary source rectangle. | **Most advanced.** Merge. |
| `feature/gpu` | 2 commits; `gpufs.c` 2508 lines (673 fewer than `integration`); no `test_gpufs_fbd.py` and no quad fixtures; last `a4c14b223` (2026-11-08) | `a4c14b223` adds the `blit` present verb: a caller-supplied 4K-aligned DMA surface presented full-screen, with board readback (`peek 0`, `4147200`, `8294384`). `ce9ecf00b` drops the unused `o9display` service from boot and `build_userland.py`. No fixture test. | **Partly superseded.** Merge after `dtb-pdma`, resolve `gpufs.c` toward `dtb-pdma` and port the present verb and the `o9display` removal onto it. |

Older line uniquely has: the `blit <pa> <w> <h>` present operation (absent
from `dtb-pdma`, which only has debug draw modes 6-10), and the
`o9display` service removal.

### USB

There are two different USB subsystems here; they do not overlap and
both are kept.

| Branch | Version | Evidence | Verdict |
| --- | --- | --- | --- |
| `feature/usb` (LKL host USB) | 2 commits; `util/arm64/lkl-usb.dts`, `util/arm64/lkl-families.json`, `doc/drivers/lkl.md`, `boot/halatha_init.o9`; last `fde9f6989` (2026-11-08) | `0aca1f8b5` gives the LKL USB family the RK3566 EHCI/OHCI USB2 host controllers (`usb@fd800000`/`fd880000`, `usb2phy1_*`) and the guest DTB; `fde9f6989` forks the guest heartbeat process. No host test; `lkl-families.json` parses. | **Superseded** by `feature/vps-freeze`, which contains both commits; not merged separately. |
| `arm32-touch-irq` goyave device-mode USB (already in `integration`) | 8 host tests, DWC2/CDC-ACM console; last gadget commit `7fd8ffcd0` | Host tests all pass: `test_touch` 16 cases, `test_touchhw`, `test_touchin`, `test_touchirq`, `test_reboot`, `test_usbgadget`, `test_usbinit`, `test_usbprobe`. Hardware runbook in `doc/boards/goyave/usb-*.md`. | **Most advanced (and only) goyave gadget line.** Keep; already in `integration`. |

Caveat for the `feature/vps-freeze` merge: its USB files were based
before `integration`'s later `emmc`/`wifi`/`gpu` LKL families, so its
`lkl-families.json` and `doc/drivers/lkl.md` remove those later entries.
Resolution keeps `integration`'s families and documentation and adds only
the USB2 host devices/topology from the branch.

### Dis engine (`util/arm64/emu`, `test_dis*`, `test_js`, `test_virtio9p`)

| Branch | Version | Evidence | Verdict |
| --- | --- | --- | --- |
| `dis32` | 22 commits; last `534315787` (2026-11-20); 17 cmd/lib `.dis` files, 46 hello modules | Host syntax check of `test_dis.py`, `test_disnet.py`, `test_virtio9p.py`: OK. Commit record: stock corpus over `/dis`, canonic 32-bit Frames, real commands, channels/spawn/alt/collector, dial/stream/announce/listen. QEMU runs cited in the commits, not re-run here. | **Superseded**: the tip is an ancestor of `disvm-threads`. Not merged separately. |
| `disvm-threads` | 34 commits (22 are `dis32`); last `8b22e6dbe` (2026-11-24); 17 cmd/lib, 56 hello modules, plus `test_js.py`, `test_virtio9p.py`, `v8-sys.patch`, `build_v8.py` | Adds the real VM thread, 9P2000.u decision, the runner's own namespace, V8/d8 in the boot image, the JavaScript file half of `Sys`, ORCLOSE remove-on-close, and the virtio-9p test. Host syntax checks of all four test scripts: OK. Commit record: `test_js`, `test26`, `test20`-`test27`, `test_virtio9p` PASS in QEMU. | **Most advanced.** Merge. |

Older `dis32` uniquely has: nothing.  It is a strict ancestor; its
commits arrive with `disvm-threads`.

### VM / browser and kernel memory

| Branch | Version | Evidence | Verdict |
| --- | --- | --- | --- |
| `vmm-hypervisor` | 47 commits; `util/v8/vp98`, `sys/src/cmd/browser`, `9ring`, `sys/src/9/port/{9ring.c,dev9ring.c,pager.c,portclock.c,proc.c}`, amd64 mmu/physalloc, aarch64 stopac; last `a0c954ab1` (2026-11-30) | Browser/vp98 host scripts (`build-browser.py`, `test-browser.py`, `vp98/build.py`, `vp98/bundle.py`) compile (syntax OK). End-to-end test needs a V8 checkout with `out/harvey/d8` and the APEX toolchain; not run in this pass. `util/browser/test-browser.py` is QEMU-based; `vp98/test.rc` needs the guest. | **Most advanced VM/browser.** Merge. |
| `feature/vps-freeze` | 12 commits; `sys/src/9/port/{qio.c,allocb.c,chan.c,dev.c,devmnt.c}`, amd64 `qmalloc.c`, `util/9vm/build_kernel.py`; last `6cbe228a9` (2026-11-12) | Kernel memory-freeze work: qmalloc caller/process tags, exact tag histogram, free-list validation, qiwrite block bound, walk ownership across error longjmp, allocation growth in `/dev/swap`; plus the LKL USB2 commits. No unit test; the arm64 kernel build is the compile gate. | Not a competing VM engine; **orthogonal kernel fixes**. Merge after the VM branch. |

Neither branch supersedes the other: file overlap with `vmm-hypervisor`
is empty.  `feature/vps-freeze` keeps its kernel fixes; `vmm-hypervisor`
keeps vp98/browser.

### arm64 bring-up

| Branch | Version | Evidence | Verdict |
| --- | --- | --- | --- |
| `feature/arm64-bringup` | `56772bb3f` | Ancestor of `integration` (through `arm32-system`) | Contained. |
| `dtb-pdma` | 1 arm64 commit after `integration`: `63940b0c5` "keep an interrupt from changing the EL0 entry address" (`user.S`, `return.S`, `boot.c`); last `63940b0c5` | Board/QEMU runs recorded in its commits; `util/arm64/build_kernel.py` adds `ARM64_TEST_USERENTRY_WINDOW`; `test_userentry_irq.py`. | Merge; take the EL0-entry fix. |
| `vmm-hypervisor` | 1 commit after `integration` touching `sys/src/9/aarch64`: `bbed14830` (stopac takes the dying process, current o9 sources; `platform.c`/`fns.h`); `3eda73244` (9ring) also changes `util/arm64/build_kernel.py`; last `bbed14830` | arm64 kernel build is the gate. | Merge; take the stopac/platform changes and the 9ring build-kernel flag. |
| `disvm-threads` | 17 arm64 commits after `integration`: boot archive, V8/d8 in the boot image, `sysmmap` hint, mount9 over the network; last `26ccd762c` | The Dis/QEMU test record above. | Merge with Dis. |
| `arm32-system` | `b5dacba25` | Already contained; it is the arm32 lineage (`#P`, goyave, touch, USB gadget) that `integration` descends from. | No merge. |

The most advanced arm64 tree is the union, not one branch: `integration`
already has `feature/arm64-bringup` and `dtb-pdma` through the arm32
merge at `6988d258b`; `dtb-pdma` adds the EL0-entry fix and `vmm-hypervisor`
adds stopac.  Arch code follows the arm32 lineage; `port/` and userland
follow whichever side changed them deliberately.

## DECISION: Dis engine (infernode 64-bit)

Scott's 2026-11-29 decision is **infernode's pointer-sized 64-bit VM**.
The disvm-threads merge had taken the purgatorio 32-bit canonic runner
(`416583033`), which reversed that decision; `670d5e76d` restores the
infernode import from dtb-pdma's history and `c4851fd19` adds the test
that runs it.

| Side | What it is | Evidence | Where it lives now |
| --- | --- | --- | --- |
| **Infernode 64-bit** (chosen) | `util/arm64/emu/inferno` (infernode's `libinterp` + `emu/port`), `gen/INFERNODE`, `gen/LIMBO`, `gen/panelif.h`, `gen/panelmod.h`, `panel.m`, `import_infernode.py`, `hello.dis` built with 64-bit limbo; `WORD`/pointers are pointer-sized | `hello.dis` prints `hello from Dis on Harvey` under QEMU; the spawning module runs two Dis threads (`/tmp/opencode/hello-qemu.log`, `spawn-qemu.log`, `test_dis.log`) | `util/arm64/emu` and `build_emu.py`, restored from `dtb-pdma` `ecab15e6d` (commits `4bce26960`, `7f5f4ab37`, `eb98d82a3`, `a4fd042c2`, `111e17c21`, `85ffc9afe`) |
| **Purgatorio 32-bit canonic** (not built) | purgatorio `libinterp` + `emu/port`, `canonical-refs.patch`, `gen/PURGATORIO` = `2d63c302`, canonic `Frame`/`Ref32`, the runner's own namespace, the 17 command/library and 56 `hello` modules | Branch commits record test20-test27, `test_js` and `test_virtio9p` PASS in QEMU | History only: the tree is at `0390c8849` (and `416583033`); the 32-bit corpus was deleted by `670d5e76d` |

### What disvm-threads kept, and what cannot apply

Kept: the VM-thread work.  `stubs.c` now has the per-thread `Vmt`
semaphore table, `osblock`/`osready`, the rfork/kproc child, the `pexit`
that unlinks the Proc, and the `cleanexit` that wakes every thread;
`disvm.c`'s `upstore` is a stack variable so an RFMEM thread gets its own
`up`.  This is the same interface infernode's `release()`/`acquire()`
already calls (`kproc("dis", vmachine, ...)`), so it applies unchanged.

Cannot apply, and why:

* `canonical-refs.patch` and `ARM64_EMU_CANONICAL=1` patch purgatorio's
  32-bit `libinterp` (Ref32 offsets from `refbase`, canonic `Frame`,
  4-byte heap slots).  Infernode's `libinterp` is pointer-sized and has
  its own heap; the patch has no target.
* `devharvey.c`, `devtab.c`, `sysfile9.c`, and the purgatorio
  `devmnt`/`devramfs` namespace were that runner's file layer.  The
  infernode VM uses its own `emu/port` namespace and `k9.c` Sys glue.
* The `test*.dis`, `cmd/*.dis` and `dis/lib/*.dis` corpus is 32-bit
  canonic Limbo; the infernode VM needs 64-bit modules.  `test_dis.py`
  was rewritten for the infernode runner and is the gate.
* The V8/d8 work is not tied to either engine: `build_userland.py` still
  embeds `d8` when `build/arm64-v8/d8` exists, and `boot.c` adds it
  conditionally.

### Threading evidence

With the ported kproc, `/boot/spawn.dis` (two Dis threads sleeping 200 ms
and 100 ms while main sleeps 400 ms) prints all four worker lines and
`spawn: done`:

```
spawn: start
spawn: worker 2 start
spawn: worker 1 start
spawn: worker 1 end
spawn: worker 2 end
spawn: done
```

Control: with the infernode tree's original no-op `kproc` restored and
the same module run, the sleeps block the only VM and the process exits
before either worker wakes:

```
spawn: start
spawn: worker 2 start
spawn: worker 1 start
spawn: done
```

So the threaded runner works with the infernode VM.  If the purgatorio
engine is ever revisited, its tree is the state at `0390c8849` (before
`670d5e76d`) and the 32-bit corpus is in `416583033`'s history.

## Files changed by more than one tip

These are the likely conflict points, confirmed with `git merge-tree`
against the current `integration`:

| File | Branches | Expected resolution |
| --- | --- | --- |
| `util/arm64/build_kernel.py` | `dtb-pdma`, `vmm-hypervisor` | Keep both environment switches (`ARM64_TEST_USERENTRY_WINDOW` and the vmm changes). |
| `util/arm64/build_o9_services.py` | `vmm-hypervisor` vs `integration` | Take the vmm version; it rebuilds the o9 sources for the current tree. |
| `util/arm64/build_emu.py` | `dis32`/`disvm-threads` vs `integration` | Take the Dis lineage version; it is the newer canonic-refs/purgatorio build. |
| `util/arm64/emu/k9.c`, `emu/stubs.c` | `dis32`/`disvm-threads` vs `integration` | Take the Dis lineage version (the newer `disvm-threads` where they differ). |
| `sys/src/9/aarch64/boot.c` | `dtb-pdma`, `disvm-threads`, `feature/gpu` | Keep the boot-archive/d8 and user-entry changes; do not reintroduce `o9display`. |
| `AGENTS.md` | `dtb-pdma`, `disvm-threads` | Keep both work-in-progress sections. |
| `sys/src/cmd/gpufs/gpufs.c` | `dtb-pdma`, `feature/gpu` | Base on `dtb-pdma` (textured quad/blend/source rect), port the `blit` present verb. |
| `doc/drivers/gpu-bringup.md` | `dtb-pdma`, `feature/gpu` | `dtb-pdma` text plus the present section and `o9display` removal. |
| `util/arm64/build_userland.py` | `disvm-threads`, `feature/gpu` | Keep the Dis boot archive/d8 additions and drop `o9display`; no lost services. |
| `util/arm64/lkl-families.json` | `feature/usb`, `feature/vps-freeze`, and divergent `integration` | Keep `integration`'s `emmc`/`wifi`/`gpu` families and add the USB2 host devices. |
| `doc/drivers/lkl.md`, `util/arm64/lkl-usb.dts`, `boot/halatha_init.o9` | `feature/usb`, `feature/vps-freeze` | Keep the newer `integration` text plus USB2 topology and the heartbeat process. |
| `sys/src/9/port/devmnt.c` | `disvm-threads`, `feature/vps-freeze` | Keep both: vps-freeze's walk-ownership fix and the Dis mount change. |
| `util/9vm/build_kernel.py` | `feature/vps-freeze` (modified) vs `integration` (deleted) | Keep the deletion; the file moved out of the kernel tree deliberately. |

## Merge order and gates

Order is revised from the original list because `arm32-system` is already
contained and `dis32`/`feature/usb` are strict ancestors of their newer
tips.  Each merge is `git merge --no-ff`; a failing gate is fixed forward
in a separate commit with a clear subject.

1. **`dtb-pdma`** (`ecab15e6d`).  Preview: clean (`git merge-tree`).
2. **`vmm-hypervisor`** (`a0c954ab1`).  Expected conflicts:
   `util/arm64/build_kernel.py`, `util/arm64/build_o9_services.py`.
3. **`disvm-threads`** (`8b22e6dbe`).  Supersedes `dis32`.  Expected
   conflicts: `util/arm64/build_emu.py`, `util/arm64/emu/k9.c`,
   `util/arm64/emu/stubs.c`.
4. **`feature/vps-freeze`** (`6cbe228a9`).  Supersedes `feature/usb`.
   Expected conflicts: delete/modify `util/9vm/build_kernel.py`,
   `util/arm64/lkl-families.json`.
5. **`feature/gpu`** (`ce9ecf00b`) last, for its unique `blit` present
   path.  Expected conflicts: `sys/src/cmd/gpufs/gpufs.c`,
   `util/arm64/build_userland.py`.

This is the order Scott approved on 2026-11-30 (the GPU branch moved
after the Dis and kernel branches).

Gate after every merge:

* arm32 QEMU virt boots to rc: `util/arm/build_libc.py`,
  `util/arm/build_userland.py`, `util/arm/build_kernel.py --board virt`,
  then QEMU virt (`run_qemu.sh` shape) must print
  `HARVEY-ARM32 USERLAND PASS`, `HARVEY-ARM32 RC START`, and execute a
  typed command.
* goyave kernel builds: `util/arm/build_kernel.py --board goyave`.
* arm32 host tests pass: `test_touch`, `test_touchhw`, `test_touchin`,
  `test_touchirq`, `test_reboot`, `test_usbgadget`, `test_usbinit`,
  `test_usbprobe`.
* arm64 kernel builds: `util/arm64/build_kernel.py` (after
  `build_libc.py` and `build_emu.py`).
* `util/arm64/test_gpufs_fbd.py` passes on its fixtures.
* Browser/vp98 builds where host-runnable: `util/browser/build-browser.py`
  and the `util/v8/vp98` scripts; the QEMU browser test needs a built V8
  `out/harvey/d8` and the APEX toolchain, and the Dis tests need the
  dev9p/9P path, so these are noted for the lead rather than claimed.

### Baseline results before any merge (this worktree)

* arm32 libc: `ARM32 libc: 250 objects PASS`; userland: `ARM32
  userland: 16 boot files (2720404 bytes)`.
* arm32 virt build: `ARMv7 kernel: .../harvey-arm32`; QEMU: `HARVEY-ARM32
  RC PIPELINE PASS pid=4`, `HARVEY-ARM32 USERLAND PASS`, `HARVEY-ARM32
  RC START`, typed `echo RC-OK` produced `RC-OK done`.
* goyave build (`--board goyave`): `ARMv7 kernel: .../harvey-arm32`.
* Host tests: `all 16 parser cases PASS`, `all adi/i2c encoding cases
  PASS`, `all touchin cases PASS`, `all touchirq cases PASS`, `all reboot
  cases PASS`, `all usbgadget cases PASS`, `all usbinit cases PASS`, `all
  usb probe cases PASS`.
* arm64: `AArch64 full kernel linked: .../harvey.elf`, `AArch64 boot
  image: .../harvey.img`.
* `test_gpufs_fbd.py` on `integration`'s fixture: **PASS: 4 quad(s), 0
  problem(s)**; on `dtb-pdma`'s fixture: **PASS: 5 quad(s), 0
  problem(s)**.

The arm64 build expects `9vm`, `purgatorio`, `objective-9c` and
`llvm-project` beside the worktree.  This worktree lives under
`harvey-wt/`, so symlinks `harvey-wt/{9vm,purgatorio,objective-9c,llvm-project}`
point at the `~/Repo` checkouts.  They are outside the repository and are
not part of any commit.

## Merge log

(Filled in as each merge is made: branch tip at merge time, merge commit,
conflicts and resolution, gate result.)

* **Step 1: `dtb-pdma`.**  Tip at merge time `ecab15e6d`; merge
  `649fbe870` ("merge dtb-pdma into integration").  No conflicts (clean
  `ort` merge; 22 files, the GPU work).  Gate: arm32 libc/userland/virt
  build OK; QEMU virt `USERLAND PASS`, `RC START`, `RC-OK done`; goyave
  build OK; all eight host tests PASS; arm64 libc/emu/kernel build OK
  (image 20639037 bytes); `test_gpufs_fbd.py` exit 0.
* **Step 2: `vmm-hypervisor`.**  Tip at merge time `a0c954ab1`; merge
  `4a5890845` ("merge vmm-hypervisor into integration").  Conflicts:
  `util/arm64/build_kernel.py` (kept the dtb-pdma
  `ARM64_TEST_USERENTRY_WINDOW` switch and added the vmm `9ring/include`
  path) and `util/arm64/build_o9_services.py` (took the vmm source list,
  including `o9c/test/host_randombytes.c`, which exists in the
  `objective-9c` checkout).  The merge introduces the `9ring` git
  submodule (`216d0a2`, `.gitmodules` added by the branch); it was
  initialised from the local `~/Repo/9ring` checkout with
  `protocol.file.allow=always` and `submodule.9ring.url` overridden, so
  no network fetch was needed.
  First gate run failed: the shared `port/proc.c` from vmm `35a637226`
  calls `stopac(up)` while the arm32 arch still declared `stopac(void)`
  (`sys/src/9/arm/fns.h`, `platform.c`), and the arm64 build could not
  see the 9ring headers until the submodule was initialised.  Fixed
  forward in `776df8833` ("arm32: stopac takes the dying process,
  matching the shared sched"), which matches the amd64/aarch64
  signatures.
  Final gate: arm32 libc/userland/virt build OK; QEMU virt `USERLAND
  PASS`, `RC START`, `RC-OK done`; goyave build OK; all eight host tests
  PASS; arm64 libc/emu/kernel build OK (image 20641677 bytes);
  `test_gpufs_fbd.py` exit 0.
* **Step 3: `disvm-threads`.**  Tip at merge time `8b22e6dbe`; merge
  `630274160` ("merge disvm-threads into integration").  Conflicts:
  `util/arm64/build_emu.py`, `util/arm64/emu/k9.c`,
  `util/arm64/emu/stubs.c`, resolved to the Dis lineage (the newer
  purgatorio engine, real `kproc`, and the namespace sources).
  The first post-merge gate showed the mixed tree was not coherent: the
  arm64 build had used the pre-merge `disvm`, and `build_emu.py` failed
  against the unpatched purgatorio (`refbase` undeclared, `poolsetsize`
  signature).  Fix-forward `416583033` ("emu: use the disvm-threads
  runner and its sibling purgatorio headers") took the whole
  `util/arm64/emu` tree from `disvm-threads`, removed the old infernode
  import, and pointed the `pool.h`/`libsec.h` shims at
  `../../../../purgatorio`.  **See "OPEN DECISION: Dis engine": this
  dropped the infernode 64-bit import from item 4 and is not settled.**
  Build environment for the gate: purgatorio `2d63c302` plus
  `util/arm64/emu/canonical-refs.patch`, with `gen/{runt.h,sysmod.h}`
  copied into its `libinterp/`, and `ARM64_EMU_CANONICAL=1`.
  Final gate (`/tmp/opencode/gate-3b.log`, step 3b at `416583033`):
  arm32 libc/userland/virt build OK; QEMU virt `USERLAND PASS`,
  `RC START`, `RC-OK done`; goyave build OK; all eight host tests PASS;
  arm64 libc/emu/kernel build OK (image 21048869 bytes);
  `test_gpufs_fbd.py` exit 0.
* **Step 4: `feature/vps-freeze`.**  Tip at merge time `6cbe228a9`;
  merge `5721af0ac` ("merge feature/vps-freeze into integration").
  Conflicts: `util/9vm/build_kernel.py` (modify/delete; kept the deletion
  — the file moved out of the kernel tree) and
  `util/arm64/lkl-families.json` (kept `integration`'s `emmc` device list
  and its `wifi`/`gpu` families, and took the USB family's USB2 host
  devices: `usb@fd800000`, `fd840000`, `fd880000`, `fd8c0000`,
  `usb2phy@fe8b0000`, `syscon@fdca8000`).  `doc/drivers/lkl.md` and
  `boot/halatha_init.o9` auto-merged correctly: the USB2 topology table
  and the guest heartbeat process were added while the newer USB-family
  section and the `#P/dma` text stayed.  `devmnt.c` kept the Dis mount
  changes and gained vps-freeze's volatile `alloc` walk fix.
  Gate (`/tmp/opencode/gate-4.log`): arm32 libc/userland/virt build OK;
  QEMU virt `USERLAND PASS`, `RC START`, `RC-OK done`; goyave build OK;
  all eight host tests PASS; arm64 libc/emu/kernel build OK (image
  21048973 bytes); `test_gpufs_fbd.py` exit 0.
* **Step 5: `feature/gpu`** (last, for the unique present path).  Tip at
  merge time `ce9ecf00b`; merge `d389cc859` ("merge feature/gpu into
  integration").  Conflicts, all resolved on top of the newer
  `dtb-pdma` code:
  `sys/src/cmd/gpufs/gpufs.c` — kept the textured quad/blend/source-rect
  code, added `blitsrcpa`/`blitw`/`blith`/`presentbuf`/`presentpa`, the
  `blittest()` gradient, the `blit [<pa> <w> <h>]` ctl verb, the mode 8
  external-source path with row/surface stride and texture width/height,
  and the `mode < 6` guard around the pool pixel read (modes 6+ render
  to the scanout);
  `util/arm64/build_userland.py` — kept this side (the o9display launch
  was already gone); `doc/drivers/gpu-bringup.md` — kept the newer
  blending and textured-quad sections, added "Presenting an arbitrary
  surface", merged "What is next" and removed the last `o9display`
  references.  No change was made under `util/arm64/emu`.
  Gate (`/tmp/opencode/gate-5.log`): arm32 libc/userland/virt build OK;
  QEMU virt `USERLAND PASS`, `RC START`, `RC-OK done`; goyave build OK;
  all eight host tests PASS; arm64 libc/emu/kernel build OK (image
  21049005 bytes); `test_gpufs_fbd.py` exit 0.  The `blit` verb is
  compiled into the userland archive; its board readback cannot be
  rerun here.

## Final state after the approved sequence

All five merges are made; `dis32` and `feature/usb` were not merged
(their tips are ancestors of `disvm-threads` and `feature/vps-freeze`,
respectively) and remain as refs.  Tips recorded at merge time:
`dtb-pdma` `ecab15e6d`, `vmm-hypervisor` `a0c954ab1`, `disvm-threads`
`8b22e6dbe`, `feature/vps-freeze` `6cbe228a9`, `feature/gpu`
`ce9ecf00b`.  A final catch-up merge of each tip is still required
before `integration` becomes `main`, because other sessions may have
committed since.  `main` and `upstream-2022-main` are untouched; nothing
has been pushed.

## 2026-11-30 follow-up: infernode Dis and catch-up merges

### Step A/B: restore the infernode VM and run it

* `670d5e76d` "emu: restore the infernode 64-bit Dis VM and its VM
  threads": `util/arm64/emu` and `build_emu.py` from `dtb-pdma`
  `ecab15e6d` (the import commits and the panel modules), the ported
  per-thread kproc/`osblock`/`osready`/`cleanexit`, the stack `upstore`,
  and the removal of the 32-bit `test*.dis` boot entries.  The
  `canonical-refs.patch`/`CANONICAL` and the 32-bit corpus are gone from
  the tree (kept in `0390c8849`/`416583033` history).
* `c4851fd19` "util: test the infernode Dis runner with hello and a
  spawning module": `spawn.b`/`spawn.dis`, `arm64spawndis` in the boot
  image, and the infernode `test_dis.py`.

`hello.dis` under QEMU prints `hello from Dis on Harvey`
(`/tmp/opencode/hello-qemu.log`).  `/boot/spawn.dis` prints all four
worker lines and `spawn: done` (`/tmp/opencode/spawn-qemu.log`); the
no-op-kproc control prints only the two starts and `done`
(`/tmp/opencode/spawn-qemu-nothreads.log`).  See "DECISION: Dis engine".

Gate AB (`/tmp/opencode/gate-AB.log`, at `c4851fd19`): arm32
libc/userland/virt build `exit=0`; QEMU virt `PASS: HARVEY-ARM32
USERLAND PASS`, `PASS: HARVEY-ARM32 RC START`, `PASS: RC-OK done`;
goyave build `exit=0`; the eight host tests all `PASS`; arm64
libc/emu/kernel `exit=0` (image 20662349 bytes); `test_gpufs_fbd.py`
`exit=0`; `test_rc` `exit=0`; `test_gpufs_ctl` `exit=0`; `test_dis`
`exit=0`; **browser build `exit=1`**: `apexfree.cc` needs
`build/arm64-libcxx/lib/{libc++,libunwind}.a` and
`build/arm64-apex/lib{ap,builtins}.a`, which this tree has not built.
The same command fails identically at pre-merge `0390c8849` in a
temporary worktree (`/tmp/opencode/browser-pre.log`), so the failure is
the missing toolchain artifacts, not this integration.

### Step C1: dtb-pdma run-21/22 (`d6e75744e`)

Merge `f0fd09fab` ("merge dtb-pdma (run-21/22 GPU fixes) into
integration").  One conflict, `doc/drivers/gpu-bringup.md`: kept this
side's `blit`/queue wording in "What is next" item 1, added the branch's
shared-surface host-only slice, and kept "the display service" in item 2
instead of the removed `o9display`.  `sys/src/cmd/gpufs/gpufs.c`
auto-merged and carries both the run-21 `DrvClean` for the position and
varying chunks and the `blit` present path (checked in the source and in
`build/arm64-kernel/harvey.img`, which contains `fbd dma clean`).
Gate C1 (`/tmp/opencode/gate-C1.log`, at `f0fd09fab`): arm32
libc/userland/virt `exit=0`; QEMU virt all three `PASS`; goyave build
`exit=0`; eight host tests `PASS`; arm64 libc/emu/kernel `exit=0`
(image 20662349 bytes); `test_gpufs_fbd.py` `exit=0` (now includes the
run-21 negative and run-22 fixtures); `test_rc` `exit=0`;
`test_gpufs_ctl` `exit=0`; `test_dis` `exit=0`; browser build `exit=1`
on the same missing libcxx/apex artifacts, identical to the pre-merge
failure.

### Step C2: arm32-touch-irq (`11d61992d`)

The branch had moved past the named `7d6af9329` to `11d61992d` (USB
power/reset, the gadget bring-up self-test, and the ADI ANA read).  Merge
`ca5996727` ("merge arm32-touch-irq (USB endpoint/enumeration gate) into
integration") was clean; `sys/src/9/arm/fns.h` auto-merged.  The branch
adds `usbgadget_hw.c`, `usbpower`, `usbbringup`, `usbenum`, three host
tests and the two board documents.

Gate C2b (`/tmp/opencode/gate-C2b.log`, at `ca5996727`): arm32
libc/userland/virt `exit=0`; QEMU virt all three `PASS`; goyave build
`exit=0`; the original eight host tests PASS and the three new ones also
PASS (`test_usbenum` links `usbenum_pure.c` and `usbgadget_pure.c`);
arm64 libc/emu/kernel `exit=0` (image 20662349 bytes);
`test_gpufs_fbd.py` `exit=0`; `test_rc`, `test_gpufs_ctl`, `test_dis`
all `exit=0`; browser build `exit=1` on the same missing artifacts.
(The first C2 run linked `test_usbenum` without `usbgadget_pure.c` and
reported BUILD FAIL; the code was fine, the gate command was not.)

### Step C3: dtb-pdma off-screen surface (`6879eda3a`)

The branch moved again after C1, to `6879eda3a` (mode 11 renders the quad
into a cached DMA surface, and `mapgpu` keeps one level-3 table per VA).
Merge `77c4c4851` ("merge dtb-pdma (off-screen submit surface) into
integration").  Conflicts: `sys/src/cmd/gpufs/gpufs.c` — kept both the
`blit` present fields and the new `surfbuf`/`surfpa`/`surflen` — and
`doc/drivers/gpu-bringup.md` — kept "Presenting an arbitrary surface"
and added "The off-screen submit surface", with one merged "What is
next" item 1 (mode 11 implemented; fence/handoff remain) and no
`o9display`.  The gpufs.c body auto-merged; the surface mode 11 and the
`blit` mode 8 are separate paths.

Gate C3 (`/tmp/opencode/gate-C3.log`, at `77c4c4851`): arm32
libc/userland/virt `exit=0`; QEMU virt all three `PASS`; goyave build
`exit=0`; all eleven host tests PASS; arm64 libc/emu/kernel `exit=0`
(image 20666637 bytes); `test_gpufs_fbd.py` `exit=0` (now includes the
surface fixtures); `test_rc`, `test_gpufs_ctl`, `test_dis` all
`exit=0`; browser build `exit=1` on the same missing artifacts.

### Step C4: esp9-re (`88f699ec0`)

`esp9-re` had committed work (3 commits: the lmac swap, the clean-room
wdev/FIQ/DMA implementation, and the B42 report/inventory) and its
libpp host tests are explicit, so it was merged.  Merge `17c04172d`
("merge esp9-re (esp8266-9p wdev and B42 report) into integration") was
clean and additive (108 files under `esp8266-9p/`, no Harvey source
touched).

Host tests, run from `esp8266-9p/firmware/libpp` with the README's
commands (`/tmp/opencode/esp9-hosttests.log`):

```
test_pp: test_pp: all tests passed
test_esf_buf: test_esf_buf: all tests passed
test_rate: test_rate: all tests passed
test_trc_tables: test_trc_tables: all tests passed
test_trc: test_trc: all tests passed
test_ppqueue: test_ppqueue: all ok
test_pm: PM: ALL PASS
test_ifhw: IFHW: ALL PASS
test_lmac: LMAC: ALL PASS
test_wdev: WDEV: ALL PASS
```

Gate C4 (`/tmp/opencode/gate-C4.log`, at `17c04172d`): arm32
libc/userland/virt `exit=0`; QEMU virt all three `PASS`; goyave build
`exit=0`; all eleven host tests PASS; arm64 libc/emu/kernel `exit=0`
(image 20666637 bytes); `test_gpufs_fbd.py` `exit=0`; `test_rc`,
`test_gpufs_ctl`, `test_dis` all `exit=0`; browser build `exit=1` on the
same missing libcxx/apex artifacts.

## Final state after the 2026-11-30 follow-up

`integration` is at the follow-up head.  Merges since the first sequence:
`670d5e76d`/`c4851fd19` (infernode restore and test), `f0fd09fab`
(dtb-pdma run-21/22), `ca5996727` (arm32-touch-irq `11d61992d`),
`77c4c4851` (dtb-pdma off-screen surface `6879eda3a`), `17c04172d`
(esp9-re `88f699ec0`).  Tips at merge time: `dtb-pdma` `6879eda3a`,
`arm32-touch-irq` `11d61992d`, `esp9-re` `88f699ec0`; `disvm-threads`
`8b22e6dbe`, `feature/vps-freeze` `6cbe228a9`, `feature/gpu` `ce9ecf00b`
were already merged.  `dis32` and `feature/usb` remain unmerged (strict
ancestors of newer tips).  `main` and `upstream-2022-main` are untouched;
nothing was pushed.  The browser build remains blocked on building
`libcxx`/`apex` artifacts, which fails identically at the pre-follow-up
tip; it is a build-prerequisite gap, not a merge regression.

## Browser build gate: real result

The previous `exit=1` was four absent archives, not a source failure.  The
repo's own scripts build them:

* `apex/` is gitignored (`.gitignore:92`) and is not in this tree; the
  vmm worktree carries the source.  Copied it into this worktree only
  (`cp -a ~/Repo/harvey/apex ./apex`, untracked/gitignored), then
  `python3 util/arm64/build_apex.py` -> `build/arm64-apex/libap.a`
  (3094900 bytes) and `libbuiltins.a` (144618 bytes), plus the APEX
  `hello.elf` link PASS.
* `python3 util/arm64/build_libunwind.py` ->
  `build/arm64-libcxx/lib/libunwind.a` (303614 bytes).
* `python3 util/arm64/build_libcxx.py` ->
  `build/arm64-libcxx/lib/libc++.a` (12241796 bytes).

`python3 util/browser/build-browser.py` then exits **0**
(`/tmp/opencode/browser-build.log`) and produces
`build/arm64-browser/{browsertest,cs,apexfree}`.  The gate's browser step
now has a real pass; the earlier pre-tip comparison is moot because the
integration build succeeds.  Only `build/` outputs and the gitignored
`apex/` source were added; no tracked source changed.

## 2026-12-01: prepare integration for main

`integration` and `main` were both at `08b2e8655` when this started, so
`integration` already contained main; the `main` ref was not touched.
Merged `dtb-pdma` at `e8e91fb8d` (the branch adds `4cc6be6c4` run-23
logs, `d9fb8cb48` fresh level-3 tables, `9e0d14e4a` surface handoff,
`7b5e99cc1` the merge of main, and `e8e91fb8d` the VOP2 staging fix) with
`git merge --no-ff`; merge commit **`9126bbac4`**, no conflicts (11 files
in the five commits).

The `9ring` submodule was already checked out at `216d0a2`, which is the
gitlink both `main` and `dtb-pdma` expect, so `git submodule update --init
9ring` was a no-op and `git submodule status` stayed clean.

Full gate (`/tmp/opencode/gate-main.log`, at `9126bbac4`): arm32
libc/userland/virt `exit=0`; QEMU virt `HARVEY-ARM32 USERLAND PASS`,
`HARVEY-ARM32 RC START`, `RC-OK done`; goyave build `exit=0`; all eleven
host tests PASS; arm64 libc/emu/kernel `exit=0` (image 20667293 bytes);
`test_gpufs_fbd.py` `exit=0`; `test_rc` `exit=0`; `test_gpufs_ctl`
`exit=0`; `test_dis` `exit=0`; **browser build `exit=0`**.  The new
`util/arm64/test_vop_present.py` also passes (and its `--self-test`
rejects the old order), `/tmp/opencode/vop-present.log`.

## 2026-12-01: item 16 catch-up (arm32-touch-irq and esp9-re)

Both branches had already merged `main` (`08b2e8655`); `integration` was
at `2ff88f88b` (`main` plus the dtb-pdma merge) and neither merge
conflicted.

* **arm32-touch-irq** at `4bae2458f`: `a2f61bfa5` ("merge
  arm32-touch-irq (item 16 catch-up) into integration"), 30 files.  Adds
  the EP0 setup/data/status handler (`usbep0*`), the RxFLvl IRQ 87
  transport (`usbgrx*`), the enumeration connect/setup ops, the hang
  watchdog rework and the MUIC power-up in `usbprobe`, plus
  `test_usbep0`/`test_usbgrx` and updates to `test_reboot`,
  `test_usbprobe` and `test_usbenum`.  No conflicts, so nothing was
  chosen between sides.  Extra host tests (not in gate2.sh):
  `test_usbep0: all usbep0 cases PASS` (with `usbep0_pure.c`,
  `usbenum_pure.c`, `usbgadget_pure.c`) and `test_usbgrx: all usbgrx
  cases PASS` (plus `usbgrx_pure.c`).
* **esp9-re** at `7a37bbcb0`: `75fbbcee0` ("merge esp9-re (item 16
  catch-up) into integration"), 222 files, all under `esp8266-9p/`.
  Adds the clean-room `lib80211` action/proto/regdomain/CHM objects and
  the B43/B44/B45 reports.  No conflicts.  Its host tests pass:
  `NET80211-SMALL: ALL PASS`, `NET80211-MID: ALL PASS`,
  `NET80211-CHM: ALL PASS`.

Full gate (`/tmp/opencode/gate-L3.log`, at `75fbbcee0`): arm32
libc/userland/virt `exit=0`; QEMU virt `HARVEY-ARM32 USERLAND PASS`,
`HARVEY-ARM32 RC START`, `RC-OK done`; goyave build `exit=0`; all eleven
gate host tests PASS; arm64 libc/emu/kernel `exit=0` (image 20667293
bytes); `test_gpufs_fbd.py` `exit=0`; `test_rc` `exit=0`;
`test_gpufs_ctl` `exit=0`; `test_dis` `exit=0`; browser build `exit=0`.
`main` was not touched; nothing was pushed; no hardware step was run.
