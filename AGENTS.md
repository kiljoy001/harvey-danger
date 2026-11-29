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

- Worktree `~/Repo/harvey-goyave`.  A separate kernel port:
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
  - Next: userland (`sys/src/libc/arm`, `/boot/rc`, `/boot/init`) and the
    goyave kernel drivers (USB CDC-ACM / 9P on DWC2 OTG `0x20200000`,
    Melfas MMS-449 touch on I2C1 `0x70600000`, `#i` draw framebuffer at
    `0x9eef4000`, eMMC `sdhci-shark` at `0x20600000`).
  - Verified on the tablet (2026-11-29): the whole kernel bring-up runs
    end-to-end on real hardware interrupts with **no polling** (`AONTMR1`
    at `0x40050020` as 32768 Hz hardware clocksource, `AONTMR0` at
    `0x40050000` delivering GIC SPI 28 / ID 60 through `SPRD_INTC0` +
    `SPRD_INT`, preempting an infinite `kspin` loop across `tsleep`,
    demand-paging ELF32 `/boot/init`, executing user syscalls, and exiting
    cleanly).
  - Key SC8830 hardware lessons (`ports/goyave/docs/timers.md` and
    `ports/goyave/docs/hardware.md`):
    1. Every `0xf5......` address in Spreadtrum's 3.10 DTS is a Linux
       static `SCI_IOMAP` *virtual* address, not a physical address
       (`__hardware-sc8830.h`: `UART1` is `0x70100000`, `AON_TMR`
       `0x40050000`, `SYSCNT` `0x40230000`, `AON_APB` `0x402e0000`,
       `USB` `0x20200000`, `EMMC` `0x20600000`).
    2. `REG_AON_APB_APB_RTC_EB` (`0x402e0010` bits 3..5) gates the
       32.768 kHz count clocks, and `SPRD_INTC0` (`0x71400008`) +
       `SPRD_INT` (`0x40200008`) must unmask wakeup IRQs because GIC-400
       stops its clock during `WFI`.
    3. Page tables and `HVECTORS` (`0xffff0000`) must be cleaned to PoC
       (plus I-cache invalidated for vectors), the panel (`0x9eef4000`,
       RGB565 stride 2048) must be `AttrNormalNC`, and `arm32irq` must
       save/restore `{sp, lr}^` across user-mode preemption.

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
