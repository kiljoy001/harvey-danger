# Notes for agents working on Harvey

Several agents (and people) work on this tree.  Read this first; keep it
current when you start, finish or abandon a line of work.  Facts here were
true when written: check the code and `git log` before relying on them.

## Where things are

- `README.md`: what Harvey is.  `doc/drivers/`: the driver model, one file
  per subsystem.  `doc/boards/`: per-board notes.
- `doc/drivers/platform-bus.md`: `#P`, the only way a user-space driver
  reaches hardware (device tree discovery, MMIO windows, interrupts,
  claims, the DMA arena, the OP-TEE gate).  It is the contract; the code is
  `sys/src/9/aarch64/devpnp.c`.
- `doc/drivers/borneo-support-matrix.md`: the Moto G Power (2021, SM6115
  "Bengal") phone bring-up, with what was observed on the hardware.

## Work in progress

### `#P` DMA arena as chunks: branch `pdma`

- Worktree `~/Repo/harvey-pdma`, commit `2ee6d2a24` "#P: the DMA arena as
  chunks each driver holds through a file".  Not yet merged into the branch
  the phone work is on.
- What it does: `#P/dma/clone` gives a chunk `#P/dma/N`, held by its open
  ctl (`alloc <size> [<align>] [cached|uncached]`, `map`,
  `clean|inval|cleaninval <off> <len>`), with `data` to read and write it.
  The ctl is the capability; chunks are zeroed, mapped only into who asks,
  and freed when the last file closes and the last mapping goes.  The old
  `segattach(0, "dma", ...)` of the whole arena and the
  `#P/dma/{base,size,alloc,allocowned,free,clean,inval,cleaninval}` files
  are gone.  Full contract: `doc/drivers/platform-bus.md`, "DMA".
- Verified in QEMU only: `util/arm64/test_full_kernel.py`,
  `util/arm64/test_pdma.py` (the contract), `util/arm64/test_lkl_boot.py`
  (passes at 768 MiB with this branch; panics "page-table memory exhausted"
  without it, from mapping the whole arena with 4 KiB pages).  Not run on
  the phone or the Orange Pi yet; emmc, gmac, sdprobe, o9xhci, keyroot and
  ethergmac only compile.
- Next on this line: claims as open files and a claim-gated
  `#P/<node>/regs` file (registers through pread/pwrite); EL0 cache
  maintenance; per-device IOMMU contexts.

### ARMv7 / `goyave` (SM-T113): branch `arm32-port`

- Worktree `/tmp/opencode/harvey-arm32`.  A separate kernel port:
  `sys/src/9/arm` and `util/arm`, sharing `sys/src/9/port` unchanged.
  It is not aarch64 and does not use `#P`; hardware is reached by kernel
  drivers, which is what the 9P-only tablet plan wants anyway.
- Boots on QEMU `virt` (cortex-a7): 1 MiB identity sections, 4 KiB
  per-process page tables, high vectors at `0xffff0000`, PL011, GIC-400,
  the generic timer, the shared scheduler, user mode, and exec of an
  ELF32 `/boot/init` carried by devroot.  Aborts from kernel mode (the
  kernel touching a demand-paged user page) must not use the S-bit
  LDM/STM forms -- see the commit that fixed exec.
- Silent by default.  `ARM32DIAG=1 python3 util/arm/build_kernel.py`
  enables the self-tests, the namespace read-back, the fault trace and a
  spinner used to prove clock preemption.
- Next: the `goyave` board layer -- DRAM at `0x80000000`, GIC-400 at
  `0x12001000`/`0x12002000`, console `uart1` at `0xf5362000` (Spreadtrum
  layout, not PL011) -- a boot image, and then the Dis runner.
  Addresses and the boot-image offsets are in
  `ports/goyave/docs/hardware.md`.

### 32-bit Dis on the 64-bit ARM64 runner: branch `dis32`

- `util/arm64/emu/CANONICAL` is the design and the current matrix; the
  interpreter side is `util/arm64/emu/canonical-refs.patch`, applied to
  a purgatorio tree (here `/tmp/opencode/purgatorio-dis`, with
  `/tmp/opencode/purgatorio` a symlink to it).
- Build: `PURGATORIO=<patched purgatorio> ARM64_EMU_CANONICAL=1 python3
  util/arm64/build_emu.py`, then the usual userland and kernel build.
  The kernel object cache cannot see `userland.h`; delete
  `build/arm64-kernel/sys_src_9_aarch64_boot.c.o` when only the archive
  or the `.dis` files changed.
- A reference in module data and in a frame is 32 bits and holds an
  offset from `refbase`, which the runner sets to its image base
  (`disvmbase` in the linker script).  The window is the 4 GiB above
  that; `build_emu.py` links the runner at 4 GiB by default, so every
  Dis object is above the old 32-bit ceiling (`ARM64_EMU_BASE` moves
  it).  Offset 0 is nil, so no object may sit at the image base.  The
  C stack is not in that window, which is why `newstack` takes the
  template frame as an argument.
- The tests are `util/arm64/emu/hello/test*.{b,dis}`, run one per boot
  with `DISPROG=/boot/testN.dis python3 /tmp/opencode/hello_run.py`.
  test17, test18 and test20 load real purgatorio command modules; see
  `util/arm64/emu/cmd/README`.  test18 runs the staged `/boot/boot-*.dis`
  copies (their `/dis/...` PATH constants rewritten to `/boot/...`);
  test20 runs the stock modules from a real `/dis`: `util/arm64/host9p.py`
  serves them over plain 9P2000/TCP and `util/arm64/test_dis.py` mounts
  them with `mount9`.  devmnt's mntstat needed a fix to put back the
  stat record's size field, without which readmod cannot fstat a module
  over 9P.

  **The wire is the current Inferno protocol - `VERSION9P "9P2000"`,
  which the Inferno man pages and headers call Styx - and nothing
  else.**  The obsolete 1995 Styx (Inferno 3rd edition and earlier, the
  one `styxconv` converts) is out of scope: it is not included and
  never will be.  No 9P2000.u, no 9P2000.L, and no translator that
  would put a dialect on the wire either.  That is why `/dis` is not
  mounted from QEMU's virtio-9p device: its server speaks only .u and
  .L and answers a plain Tversion with "unknown".  The kernel's `#9`
  (devvirtio9p.c) is a pure transport for the current protocol and
  stays one; a non-TCP `/dis` needs a byte-stream transport
  (virtio-serial) with a host server that speaks the same protocol,
  not a converter in the kernel.
- The runner has Inferno's own namespace, not Harvey fds dressed as
  one: `chan.c`, `dev.c`, `devmnt` (9P client), `devsrv`+`exportfs` (9P
  server), `devpipe`, `devdup`, `sysfile`, `pgrp`, `dial` are emu's,
  plus one new device, `#U` (`util/arm64/emu/devharvey.c`), which is the
  process's file system through Harvey's libc.  `util/arm64/emu/devtab.c`
  lists the devices; `k9.c` is now only `emu_strdup`.  So Sys->mount,
  Sys->export and Sys->file2chan are real: `disvm -m addr:mnt` mounts a
  9P server before the module loads (`test_dis.py --vm-mount` runs test20
  with /dis mounted by the runner itself), and test27 exports a tree,
  dials it back, mounts it and reads through it.
  Two traps there: devmnt's `mntstat` must put back the stat record's
  size field (it is in canonical-refs.patch), and `#U` must use read(2)
  rather than pread(2) for sequential access, or a /net ctl file never
  returns.
- V8's d8 is the second application language: `util/arm64/build_v8.py`
  builds it (gn + ninja against `<v8>/harvey/BUILD.gn`, which it writes;
  `--d8` stages one built elsewhere) into `build/arm64-v8/d8`, and
  `build_userland.py` embeds that as `/boot/d8` — it is in the build
  signature, so a new d8 rebuilds the image.  `test_dis.py` stages it on
  /dis too.  It needs the mmap hint fix below; with it, at 512 MiB,
  `/boot/d8 -e 'print(1+2)'` prints 3 and a JS `read()` of a file works.
  The engine carries a `sys` object (files, directories, /net and 9P -
  the file half of Inferno's Sys module) added by
  `util/arm64/v8-sys.patch`, which build_v8.py applies;
  `util/arm64/test_js.py` runs `util/arm64/emu/js/sys-test.js` through it.
  The modes are Plan 9's and go to the kernel unchanged (so ORCLOSE,
  OTRUNC and DMDIR work); ORCLOSE is implemented by the file's device -
  devramfs for native processes, #U for the runner's chans - not by the
  generic close path.
- `sysmmap` now ignores an unusable address hint (below UTZERO or in
  kernel space) unless MAP_FIXED asked for it.  V8 randomises its page
  hints across the whole address space and used to be refused with
  "virtual address in kernel", which it reported as out of memory.
- Sys->dial, announce, listen and stream work (test21/test22, run by
  `util/arm64/test_disnet.py` with a host peer); emu's `dial.c` does the
  dialling through the VM's /net, which #U serves.
- The VM thread works: `release()`/`acquire()` hand the interpreter to
  another thread, `kproc` is `rfork(RFPROC|RFMEM|RFNOWAIT)` (an RFMEM
  child gets a private stack copy, so `up` lives in a stack variable).
  A blocked thread waits on its own semaphore (`semacquire`/`semrelease`
  between RFMEM processes), not a rendezvous, because `cleanexit` has to
  wake every thread: only the process rc forked can bring the prompt
  back.  test23 (one relay) and test24 (four connections at once) prove
  it.
- `Sys->stream` writes the whole buffer even when the destination takes
  a short write (test25: 512K through a 512K pipe buffer, pattern
  checked).  test26: a pipe a Dis reference still holds survives an idle
  GC.  That last one caught `P2R()`/`R2P()` evaluating their argument
  three times - `P2R(mkfd(fd))` leaked two FD objects per pipe end, and
  the collector's finaliser then closed descriptors reused by live
  files.  They are `static inline` in `include/interp.h` now.
- Known gaps: virtio-9p for /dis (QEMU only speaks 9P2000.L/.u, so the
  mount needs `host9p.py` over TCP for now).

### Bengal phone bring-up

- Uncommitted work on `vmm-hypervisor` (lkl9p, lklusb, the Bengal DTS and
  LKL config, adrenofs).  Status and runbooks are in the support matrix.
- The `adrenofs -t` wedge happens at `segattach` of the whole DMA arena in
  a second process; the `pdma` branch removes that mapping (see above).
  Not yet tried on the phone.

## Rules for drivers

- Get DMA memory from `#P/dma/clone` (or `drvdma` in `drvkit`), never by
  mapping the arena: on `pdma` and after, there is no `dma` segment.
- Program devices only with physical addresses from your own chunks: the
  kernel isolates chunks from the CPU's side, not yet from devices.

## Building and testing (arm64)

- `python3 util/arm64/test_full_kernel.py` builds the kernel and userland
  and boots them in QEMU virt.  It needs the earlier stages' outputs in
  `build/` (`util/arm64/build_emu.py` and others); in a fresh worktree,
  copy `build/` from a tree that has them (`cp -a`, not hard links).
- The committed `util/arm64/build_userland.py` compiles
  `sys/src/cmd/emmclog/emmclog.c`, which is committed too, so a clean
  checkout builds it.
- LKL: `python3 util/arm64/build_lkl.py --lkl
  /tmp/opencode/lkl-install/lib/lkl.o --include
  /tmp/opencode/lkl-install/include`, then
  `util/arm64/test_lkl_boot.py --kernel build/arm64-kernel/harvey.img
  --elf build/arm64-lkl/lklboot`.
- QEMU tests that type at the shell must wait until after
  `HARVEY-ARM64 RC START` (init starts an LKL guest first; about 50 s).
- A Plan 9 wait message is `"<prog> <pid>: <status>"`: match the status
  with `strstr`, not `strcmp`.

## Building and testing (arm32)

- `python3 util/arm/build_kernel.py` writes
  `build/arm32-kernel/harvey-arm32`; `sh util/arm/run_qemu.sh` boots it
  under QEMU `virt` (cortex-a7, 512 MiB).  Neither needs the arm64
  build or the sibling checkouts.
- `sh util/arm/debug.sh` starts a paused guest and attaches
  `gdb-multiarch` (the Ubuntu `gdb` cannot target ARM).  `BREAK=` names
  a symbol to break at before continuing.
- Do not put diagnostics in `sys/src/9/port`: ARM32 tracing lives in
  `sys/src/9/arm` behind `ARM32DIAG`.

## The phone (borneo) on the bench

- RAM-boot only (`fastboot boot`); never flash.  Recovery from a wedged
  console is a long power-button hold back to stock Android.
- Console: `/dev/serial/by-id/usb-Harvey_Harvey_ARM64_USB_harvey01-if00`.
  Do not background a blocking read on it (it wedges rc).  In the current
  uncommitted `lklusb.c`, any `~` typed on the console triggers a 100-line
  test burst and drops the input.
- The USB mass-storage export of the eMMC in `lklusb.c` cannot start as
  written: it checks for the eMMC in the `bengal_ctl` guest, but the eMMC
  is in `bengal_usb` (`util/arm64/lkl-families.json`).
