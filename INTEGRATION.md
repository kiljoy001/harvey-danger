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

## OPEN DECISION: Dis engine

The Dis step merged `disvm-threads` and then `416583033` took its
`util/arm64/emu` tree whole, which **dropped the infernode 64-bit
import** that item 4 had built on Scott's 2026-11-29 decision (use
infernode's 64-bit VM, pointer-sized `WORD`).  That is a reversal of a
recorded decision, not a settled integration result.  Both engines are in
this history; this section records what each side has so the decision can
be made explicitly.

| Side | What it is | What works / evidence | What it needs | Where it lives |
| --- | --- | --- | --- | --- |
| **Purgatorio 32-bit canonic** (`dis32` / `disvm-threads`, merged at `630274160`, tree taken at `416583033`) | `util/arm64/emu` (95 files): purgatorio `libinterp` + `emu/port`, `canonical-refs.patch`, `gen/PURGATORIO` = `2d63c302`, canonic `Frame`/`Ref32` (offset from `refbase`), the runner's own namespace, `devharvey`/`#U` | Runs unmodified 32-bit Dis modules: 17 command/library modules, 56 `hello` modules; `test_dis.py`, `test_disnet.py`, `test_js.py`, `test_virtio9p.py`; VM thread, `Sys->mount/export/file2chan`, ORCLOSE, V8/d8 in the boot image.  Branch commits record test20-test27, `test_js`, `test_virtio9p` PASS in QEMU; host syntax checks OK; `build_emu.py` links against a patched purgatorio. | A purgatorio tree at `2d63c302` with `canonical-refs.patch` applied and its generated `libinterp/runt.h`/`sysmod.h` (the committed `gen/` copies) in place; build with `ARM64_EMU_CANONICAL=1` (gate 3b does this). | Current `util/arm64/emu` and `util/arm64/build_emu.py`. |
| **Infernode 64-bit, pointer-sized word** (dtb-pdma lineage; item 4, Scott's 2026-11-29 decision) | `util/arm64/emu/inferno` (infernode's `libinterp` + `emu/port`), `gen/INFERNODE`, `gen/LIMBO`, `gen/panelif.h`, `gen/panelmod.h`, `panel.m`, `import_infernode.py`, `hello.dis` built with 64-bit limbo; `WORD`/pointers are pointer-sized | The tree built and booted at gate 2b (before the disvm merge) and is the base for the draw9/panel documents (`doc/drivers/draw9-harvey.md`, `doc/drivers/caldev-design.md`); the 64-bit VM is the recorded direction for item 4. | Nothing extra beyond the tree and its `build_emu.py`; it does **not** run the 32-bit purgatorio module corpus. | In git history, intact at `dtb-pdma` tip `ecab15e6d` and at merge `4a5890845` (last state before `630274160`). |

What `416583033` removed: 88 files — all of `util/arm64/emu/inferno/`,
`util/arm64/emu/import_infernode.py`, `util/arm64/emu/panel.m`,
`gen/INFERNODE`, `gen/LIMBO`, `gen/panelif.h`, `gen/panelmod.h` — and it
replaced the infernode-derived `gen/{runt.h,sysmod.h,loadermod.h,mathmod.h}`
and `hello/hello.dis` with the purgatorio versions.

To restore the infernode engine, put its tree and build glue back from
history; nothing else has to change in the Dis-adjacent kernel files:

```
git checkout 4a5890845 -- util/arm64/emu util/arm64/build_emu.py
# or the same tree at the branch tip:
git checkout ecab15e6d -- util/arm64/emu util/arm64/build_emu.py
```

Then rebuild with the old (non-canonical) `build_emu.py`.  If the
purgatorio engine is kept instead, the 2026-11-29 64-bit decision and the
draw9/panel documents need an explicit update.  **No further change was
made to `util/arm64/emu` after `416583033`.**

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
