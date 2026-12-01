# Notes for agents working on Harvey

Several agents (and people) work on this tree.  Read this first; keep it
current when you start, finish or abandon a line of work.  Facts here were
true when written: check the code and `git log` before relying on them.

## Where things are

- `README.md`: what Harvey is.  `doc/drivers/`: the driver model, one file
  per subsystem.  `doc/boards/`: per-board notes; `single-image.md` is
  the one-image runbook (DTB properties, `mk-sdimg.py`, boot script).
- `doc/drivers/platform-bus.md`: `#P`, the only way a user-space driver
  reaches hardware (device tree discovery, MMIO windows, interrupts,
  claims, the DMA arena, the OP-TEE gate).  It is the contract; the code is
  `sys/src/9/aarch64/devpnp.c`.
- `doc/drivers/borneo-support-matrix.md`: the Moto G Power (2021, SM6115
  "Bengal") phone bring-up, with what was observed on the hardware.

## Work in progress

### `#P`: DMA chunks, claims as files, regs: branch `pdma`

- Worktree `~/Repo/harvey-pdma`, two commits on top of `vmm-hypervisor`:
  "#P: the DMA arena as chunks each driver holds through a file" and
  "#P: a claim is an open file, and registers are files too".  Not yet
  merged into `vmm-hypervisor`.
- DMA: `#P/dma/clone` gives a chunk `#P/dma/N`, held by its open ctl
  (`alloc <size> [<align>] [cached|uncached]`, `map`,
  `clean|inval|cleaninval <off> <len>`), with `data` to read and write it;
  chunks are zeroed, mapped only into who asks, and freed when the last
  file closes and the last mapping goes.  There is no `dma` segment and no
  `#P/dma/{base,size,alloc,allocowned,free,clean,inval,cleaninval}`.
- Claims: the open `#P/<node>/claim` file is the claim (closing releases;
  children inherit it); only a holder may `segattach` the window, open
  `wait`, or use `regs`.  Exclusive unless written `"<name> shared"`;
  drivers claim clock/reset units, GRFs and GPIO banks shared.  The
  `release` file is gone.  LKL families mark a device two families share
  with a trailing `+` in `util/arm64/lkl-families.json`.
- `#P/<node>/regs`: one aligned 4- or 8-byte register per pread/pwrite,
  done on the kernel's page table; a synchronous abort is reported as
  `regs: bus error`.
- Contract: `doc/drivers/platform-bus.md`.  Verified in QEMU only:
  `util/arm64/test_pnp.py` (claims, regs against the PL031, DMA),
  `test_full_kernel.py`, `test_lkl_boot.py` (768 MiB passes only with
  this branch).  Claims checked on the phone on 2026-11-19 (support
  matrix).  Not run on the Orange Pi; the RK drivers
  (emmc, gmac, sdcard, sdprobe, i2cfs, gpiofs, o9xhci, usbpower, keyroot)
  only compile.
- Next on this line: grant a device's window alone instead of its whole
  2 MiB block (other devices' registers share the block); per-claim IOMMU
  contexts (rkiommu on the RK3566; an ARM SMMU driver for Qualcomm).

### DTB-first platform: branch `dtb-platform`

- Worktree `~/Repo/harvey-dtb`; baseline tag `pre-dtb-platform`.
  The branch changes only `sys/src/9/aarch64`; the `vmm-hypervisor`
  worktree stays untouched.
- `Fdtinfo` now carries platform identity and early resources: `board`
  from the root `compatible`, `rootcompat`, the `simple-framebuffer`
  geometry, and the `/chosen` properties `harvey,bootarchive`,
  `harvey,teeshm` and `harvey,scm`.  Lookups are `fdtiscompat()`,
  `fdtdev()` and `fdtboardname()`.
- `main.c` no longer scans the blob for `qcom,bengal` or assumes
  `0x5c000000`, `0x50000000`/`0x49000000`, or `0x09200000`; those remain
  only as documented fallbacks for DTBs that lack the properties.
  `boot.c` selects the RK3566 WDT/PCIe quirk by `board`, taking the WDT
  base from `#P` discovery.
- The RK3566 NPU/SCMI quirk (`rk3566npuprobe`) and the late watchdog,
  PCIe-PHY and GMAC bring-up (`rk3566lateinit`) now live in
  `platform_rk3566.c`, selected by `board`.  `main.c` and `boot.c` keep
  one board-selected call each and know no SCMI/PMU/CRU addresses.
- `#P/platform` exposes the same identity to user space: `board`,
  `model`, `compatible`, `ram` (image bank), `bootarchive`, `teeshm`,
  `scm`, `framebuffer` and one `memory` line per usable bank, as
  `key value...` lines (see `doc/drivers/platform-bus.md`).  Boot walks
  and reads it, requires the model/compatible/ram/memory lines, and
  prints `HARVEY-ARM64 PLATFORM PASS`.
- `util/arm64/pack_boot.py` can stamp those ranges with
  `--bootarchive BASE:SIZE`, `--teeshm BASE:SIZE`, `--scm BASE:SIZE` and
  `--ram BASE:SIZE`, so an image does not rely on the fallbacks.
- `mk-sdimg.py` takes repeated `--dtb [NAME=]PATH`, writes `dtbs/`,
  aliases the default as `board.dtb`, and emits `boot.cmd` (plus
  `boot.scr` when `mkimage` is installed) for multi-board images.  It
  stamps `harvey,bootarchive` from `--sdk-load` and the SDK size,
  accepts `--teeshm/--scm/--ram`, and never modifies the input DTBs.
  `harvey,ram` is the kernel's fallback when the firmware DTB has no
  `/memory`; the real Orange Pi v1.1 DTB is such a file, and the host
  test covers the fallback.
- Verified on QEMU virt: the kernel builds with clang-23 (with and
  without `ARM64_RK3566_NPU_PROBE` and `ARM64_NO_GMAC`) and boots; a
  patched DTB carrying `simple-framebuffer` and the three `/chosen`
  properties parses them and prints `fb:`, `bootarchive:`, `teeshm:` in
  the early banner.
- Board classes are `qemu-virt`, `rk3566`, `rk3568`, `rk3588`,
  `bengal`, `sun50i-h6` and `unknown`.  RK3588 peripherals and a real
  `rockchip,rk3588-evb-v10` root compatible are covered by the host FDT
  test; no RK3588 hardware has been booted yet.
- `mmu.c` no longer has a fixed Rockchip MMIO list.  It maps the
  DT-discovered cru/grf/vop/hdmi/iommu/wdt/gmac/usb/gpio windows; the
  board-gated RK3566 NPU probe windows are the only non-DT mappings.
- RAM is multi-bank: `fdtselectram` keeps every usable bank (image bank
  first, 2 MiB aligned) and `phys.c`/`mmu.c` manage and map all of them.
  `ARM64_TEST_MULTIBANK=1` splits QEMU's first bank into a low half and a
  4 GiB half; with `-m 4G` the banner reports `banks 2` and the free-page
  count proves the high bank is in the allocator.
- GICv3 per-CPU setup finds the redistributor by scanning `GICR_TYPER`
  affinity values, not by a 4-CPU-per-affinity index.  QEMU virt with 8
  CPUs now reports every CPU scheduler/timer and `IPI PASS`; the GICR
  size comes from the DT, so the scan stays inside the mapped window.
- The non-Bengal DMA arena is half the largest bank, capped at 512 MiB
  and floored at 32 MiB, so `#P/dma` exists on 256/512 MiB boards.  Boot
  walks `#P/dma/base` and `#P/dma/size`, checks both are non-zero, and
  prints `HARVEY-ARM64 DMA-FS PASS`.
- `devxhci.c` and `ethergmac.c` resolve their bases with
  `fdtdevcompat()`, `fdtdevcompatn()` and `fdtdevname()`; the old
  addresses remain as fallbacks for a DTB that lacks the nodes.  Both
  only compile; neither has run on the Orange Pi yet.
- QEMU virt with a synthetic DTB carrying DWC3/EHCI/OHCI/GPIO/GMAC
  nodes passes `MMU-ON`, so the DT-derived mappings are exercised.
- Next: run `devxhci`/`ethergmac` on the Orange Pi, then remove the
  per-driver fallback constants once the DT nodes are confirmed.

### PMIC keys, ADC, LPG and vibrator on the Bengal DTS

- The working tree's `util/arm64/lkl-bengal-usb.dts` carries the PMIC
  nodes (not yet committed): a `resin` key (KEY_VOLUMEDOWN), the PM6125
  and PMI632 ADC channels, PMI632 `pbs@7400` and `spmi-sdam@b600`, the
  LPG charge LED and `vibrator@5700`.  Every compatible, ADC `reg` and
  SPMI slave number was checked against 6.12 in `~/Repo/lkl`
  (`qcom,spmi-vadc.h` has 0x01 = ADC5_1P25VREF, 0x4b/0x4c =
  bat_id/xo_therm; PMI632 is slaves 2 and 3, the LPG in 3).
- `util/arm64/lkl-bengal.config` now enables what those nodes need:
  PWM, QCOM_PBS, LEDS_CLASS_MULTICOLOR (drivers/leds/rgb/Kconfig is
  inside that `if`, so LEDS_QCOM_LPG vanishes without it),
  LEDS_QCOM_LPG, INPUT_PM8XXX_VIBRATOR and NVMEM_SPMI_SDAM.
- Verified by build only: `olddefconfig` resolves all six, the five
  drivers compile, and a full `lkl.o` with the firmware lines stripped
  builds and contains every compatible.  Not run on the phone yet.
- A full LKL build in this tree needs `CONFIG_EXTRA_FIRMWARE_DIR`
  (`/tmp/opencode/fw`) populated: `uwe5622/wcnmodem.bin` is in
  `sys/src/cmd/sdio/`, but `uwe5622/wifi_2355b001_1ant.ini` is not in
  the repo (only the header generated from it, `sys/src/cmd/sdio/wifi_conf.h`),
  so the wifi fragment fails without it.

### `#P` compound devices: branch `dtb-pdma`

- `#P` models compound hardware three ways, all tested in QEMU by
  `util/arm64/test_pnp_features.py` (alongside the claims/DMA test):
  - a claim covers the device tree below it: `#P/<node>/parent` names
    the nearest enclosing device, and holding it holds the children
    (`ssusb@4e00000` -> `dwc3@4e00000`);
  - every `reg` range of a node is a window (`Maxfdtwin = 4`,
    `nwin`/`wbase`/`wsize`, `fdtdevwin()`); `#P/<node>/windows` lists
    the region a claim maps and then each window, and `fdtdevmap()`
    makes that region one physseg, so a single `segattach` covers them
    all; `reg`/`size`/`regs` remain window 0;
  - a device whose node names an IOMMU (`iommus = <&vop_mmu>`) gets a
    domain for as long as its claim lives; chunks the claimant allocates
    are identity-mapped in it (IOVA == PA, so drivers program the same
    address), unmapped when freed, and the domain is released with the
    claim.  `#P/<node>/iommu` reads the state and takes `enable`/`disable`;
    clocks stay the driver's, so #P never touches the unit before then.
    The claim fails closed: until the unit is enabled, `regs`, `wait` and
    the window's `segattach` are refused ("iommu not enabled"), so a driver
    cannot program a device it has not isolated.  A device whose unit
    another domain already drives (VOP2's) needs `unisolated` in the claim
    write (`"<name> unisolated"`, combinable with `shared`).
  - a fault revokes the claim: the fault interrupt (`rkiommufault`, with a
    handler kproc per unit) reports the IOVA, `rkiommurevoke` empties the
    tables so the master faults rather than escaping, the fault stays
    stalled, and `regs`/`wait`/the window/new chunk maps all error.  A
    driver asleep in `wait` is woken (`arm64irqwake`).  Resetting the
    *master* is the driver's job -- its clock and reset gates are the CRU
    claim it holds -- so it resets, closes and re-claims.  `iommutest -f`
    walks this path (the `iommu` ctl takes a `fault` diagnostic write)
    on the VENC.  A faulted unit stays enforcing with empty tables when
    its claim closes and the next claim adopts that domain, so a master
    still running never gets a window where translation is off.
    Only VOP/VDEC/VENC on the RK3568 have one; SDHCI/GMAC/USB do not.
  - `harvey,group = "<name>"` turns separate nodes into one item:
    `#P/group/<name>/{members,claim,owner}`, claimed all at once or not
    at all, with member and ancestor conflicts refused.
- `lklhost_mapdev` maps the region once and registers every window in
  `mmio[]`, so a guest that ioremaps any of a node's ranges resolves.
- Windows spread further apart than 64 MiB map window 0 only (the
  windows file still lists all of them).

### Orange Pi 3B (RK3566) eMMC through the LKL guest: branch `dtb-pdma`

- The eMMC controller (`mmc@fe310000`) is driven by the LKL `emmc`
  family with `sdhci-of-dwcmshc`; the native `emmcfs` driver is skipped
  when `#P/mmc@fe310000/reg` exists.  Verified on the board 2026-11-28:
  `mmc0: new HS200 MMC card`, `mmcblk0: mmc0:0001 A3A564 233 GiB`,
  `p1 p2`, boot0/boot1/rpmb, sector 0 `0x55aa`, ~42 MiB/s through the
  guest block layer (256 KiB reads).  The driver is stock 6.17 with one
  6.12 shim; no vendor DLL or tuning patches are needed.
- Four things have to be reproduced by hand, all in `lklboot.c`:
  - pinmux, pull and drive (`emmcpins`): Harvey's `sfcs` remuxes
    GPIO1_C7 from eMMC RSTn to FSPI CS1 at startup, which holds the card
    in reset -- CMD0 completes (no response needed), CMD1 times out.  The
    trimmed guest DT has no pinctrl, so the board's `emmc_bus8/cmd/clk/
    datastrobe/rstnout` settings and `flash_volsel` are written directly
    (default pull table: pull-up 1, pull-none 0; drive level 2 =
    `(1<<3)-1` = 7).
  - the PHY block at 0x300 is dead on this IP (every read comes back 0)
    and stock Linux never writes it for rk3568, so `lklboot` does not
    either; an earlier `emmcphy()` that did was removed.
  - the DMA arena must be below 4 GiB: the controller has 32-bit ADMA
    only (`Caps` bit 27 clear), and the top-of-largest-bank placement put
    it at 7.5 GB, truncating every descriptor address (`arm64main` now
    takes the largest bank that ends below 4 GiB).
  - `cclk_emmc` has no divider of its own (`COMPOSITE_NODIV`), so 375 kHz
    for identify and the card clock for speed can only come from
    **switching its parent**.  The guest DT carries the real
    `rockchip,rk3568-cru` and the mmc clocks, and the in-guest clock
    framework does what a normal boot does.  Fixed clocks cannot: with a
    150 or 200 MHz base the SDHCI divider gave a card clock the card
    answered with end-bit errors (`int 0x48001`), and even 187.5 kHz from
    a 150 MHz base failed, so the base itself has to be 375 kHz.
- HS200 works.  It failed at first with "Tuning failed, falling back to
  fixed sampling clock" and -EIO reads, while stock mainline Linux on the
  same board tuned fine; the cause was the *pull* encoding in
  `emmcpins()`.  The rk3568 banks use `PIN_BANK_IOMUX_FLAGS`, which
  leaves `pull_type` at `PULL_TYPE_IO_DEFAULT`, so
  `rockchip_pull_list[0]` applies: 0 disable, 1 pull-up, 2 pull-down,
  3 bus-hold.  Writing 3 (the 1.8V-only table's pull-up) put the data,
  CMD and CLK pins in bus-hold, which is fine at 50 MHz and fatal at
  200 MHz.  With 1 the controller state at tuning matches a stock boot
  exactly (pull 0x55aa/0x555, drive 0x707) and tuning succeeds.  The
  register-by-register comparison was made possible by building the same
  debug prints into stock Linux; the DLL lock (0x13c), RXCLK
  (0x28000000, no tap write-back), ATCTRL (0x1f0000) and HOST_CONTROL2
  (0xb) then matched ours.
- LKL tree changes the clock driver needs (`~/Repo/lkl`, beside the
  6.17 `sdhci-of-dwcmshc.c` that replaced the 6.12 one):
  `drivers/clk/rockchip/Kconfig` allows `COMPILE_TEST`, and
  `drivers/clk/Makefile` descends into `rockchip/` on
  `CONFIG_COMMON_CLK_ROCKCHIP` instead of `CONFIG_ARCH_ROCKCHIP` (LKL
  never sets the latter, so the driver was not even compiled).  Both
  symbols are enabled in `util/arm64/lkl-emmc.config`, and the emmc guest
  runs with `clk_ignore_unused` so the CRU provider cannot gate clocks
  the host is using.
- The guest exports its namespace as 9P through `/srv/lkl`; init mounts
  it at `/mnt/lkl` (`HARVEY-ARM64 LKL-SRV PASS`).  The block nodes come
  from `lklmkblocknodes()` reading the sysfs major:minor -- there is no
  devtmpfs in this LKL build (`CONFIG_DEVTMPFS` faults early), so
  `/dev/mmcblk0` never appears by itself.
- The emmc family mounts the card's partitions read-only in the guest,
  so the 9P export carries directories: ext4/xfs/btrfs/f2fs/vfat are
  detected from the first 4 KiB, and ext4 is mounted with `noload` so a
  dirty journal is never replayed onto the card.  As of 2026-11-28 the
  card holds a blank 128 MiB `p1` and an empty 200 GiB ext4 `p2`;
  Harvey sees `/mnt/lkl/mnt/p2` (only `lost+found`).  Nothing here
  writes to the card; that needs a deliberate step.

### Orange Pi 3B (RK3566) RGA2: `rgafs`, branch `dtb-pdma`

- The 2D engine at `rga@fdeb0000` was invisible to `#P` until
  `rockchip,rk3568-rga` was added to `classtab` (`fdt.c`); it needs no
  `iommus` and programs physical addresses from `drvdma` chunks.
- `rgafs` claims the device, claims the CRU shared, opens
  CLKGATE_CON(23) bits 4-6 (aclk/hclk/sclk_rga) and releases
  SOFTRST_CON(18) bits 4-6 (SRST_A_RGA/H_RGA/RGA_CORE = 292-294, the DT's
  own reset ids), then soft-resets the block and reads the version at
  0x028.  Verified on the board: version 3.2.63318, which is the vendor
  `rga2` (not `rga3`) register set.
- A job is a 128-byte command buffer in DMA memory (`CMD_BASE` gets its
  physical address); MODE_CTRL is word 0, then source, destination, alpha
  and MMU words, mirrored at 0x100.  Start is `SYS_CTRL = master mode`,
  `INT |= 1<<8|1<<9|1<<10`, `CMD_CTRL = 1`; completion is INT bit 2.
  Solid fill is render mode 2, bitblt is 0.
- Format 0x2 ("RGB_888") stores bytes B,G,R in memory; the driver records
  the order it sees in `status`.
- Scaling: `SRC_X_FACTOR` takes the downscale ratio in the low 16 bits and
  the upscale ratio in the high 16 (`(sw-1)<<16/(dw-1)`), with HSCL/VSCL
  mode in `SRC_INFO` bits 14/16 and VSP_MODE_SEL (bit 26) for vertical
  upscale.
- Alpha: the vendor's PD3 (`alpha_mode 0x3010`) is `src*1 + dst*(1-sa)`,
  which only fades toward the source -- measured on the board as ff007e.
  A compositor needs `src*sa + dst*(1-sa)`, which is `alpha_mode 0x3020`,
  packed into ALPHA_CTRL1 as 0x13004c with the global alpha in
  ALPHA_CTRL0 bits 4-11 and 12-19.  Measured: 80007e for sa=128 over blue.
- `echo test > /mnt/rga/ctl` runs the self-check (`fill`, `scale`, `blit`,
  `alpha`) and prints PASS; a 640x480 fill is ~3 us.  `/boot/rgafs -t`
  does the same but cannot run while the boot service holds the claim.
- Register source: `~/Repo/9rock/linux-rockchip/drivers/video/rockchip/rga2`
  (`rga2_reg_info.c`, `rga2.h`).

### Orange Pi 3B (RK3566) Mali-G52: `gpufs`, branch `dtb-pdma`

- `gpufs` is the native Mali driver (power, MMU, job descriptors, shader
  jobs).  It was blocked at its first register read: the GPU's clock is
  `clk_scmi_gpu` on TF-A's SCMI service, the muxes in `CLKSEL_CON(6)` are
  read-only, and nothing enabled it.  `rk3566gpuprobe()` now hands the
  block over on every boot: SCMI clock 1 enabled, `PD_GPU` powered in the
  PMU (active-low pwr bit 0, idle request bit 1), the two `CLKGATE_CON(2)`
  gates opened.  Verified with `gpufs -t`:
  `HARVEY-ARM64 GPU JOB PASS value 0xcafebabedeadbeef`.
- The hand-off needs two things that bit us:
  - `mmu.c` identity-maps the SCMI shmem page (0x10f000), the PMU, the
    CRU and the GPU window on rk3566 unconditionally; they used to be
    mapped only for `ARM64_RK3566_NPU_PROBE`, and touching the unmapped
    shmem wedges the bus (the boot stops dead).
  - the vendor TF-A answers no protocol message until the agent has sent
    BASE PROTOCOL_VERSION (`scmibase()`), and it wants a bare SMC with the
    shmem address first.  Skipping either hangs in EL3.
- The NPU probe keeps its own build flag; only the SCMI client and the GPU
  hand-off moved out from under it.
- `gpufs` is the GPU *dispatcher* as well as the Mali implementation: init
  starts it on every boot, it looks for a node whose compatible matches
  `arm,mali-bifrost`/`rockchip,rk3568-mali` before claiming anything, and
  hands any other GPU to the driver in its table (`qcom,adreno`/`qcom,kgsl`
  -> `/boot/adrenofs`).  The match is on the compatible string, not on scan
  order, because class "gpu" also holds the phone's camera blocks
  (`drvfindcompat` in drvkit).  Verified on the OPI: the service is posted
  at boot (`HARVEY-ARM64 GPU PROBE g52`), `/srv/gpu` mounts, and
  `echo test > /mnt/gpu/ctl` reports `job pass value 0xcafebabedeadbeef`.
  The Qualcomm entry has not been booted on the phone.
- The shader toolchain is `contrib/gpucc`: Mesa 26.1.6's NIR + Bifrost
  backend, no Gallium/Vulkan, built with `-DPAN_ARCH=7`.  It reproduces the
  committed `shaderpack.h` byte for byte (`frag.bin`, `vert.bin`,
  `verts.bin`, `vert1920.bin` all match), so shaders are regenerable from
  `blit.frag`/`blit.vert`.  Build needs meson >= 1.4 (pip, not the distro's
  1.3.2) and `idep_vtn` in the link, or it fails on `spirv_to_nir`.
  Descriptor layout comes from panfrost's genxml via `pan_pack`, so the
  vertex stride/count and attribute list are parameters in `gpucc.c`
  (`stride = 16`, `size = 48`, `index_count = 3`), which is what a quad
  with a per-vertex colour needs.
- The GPU draws today without new shaders: `gpuclr` builds a tiled
  fragment job, so `echo fill <x> <y> <w> <h> <rgba> > /srv/gpu/ctl` fills
  any rect on the scanout.  Verified on the board: fill 100 100 200 200
  red -> `clear tiles 13 x 13 PASS`, `peek 768400` = `0xff0000ff` inside
  and `0xff0d0d0d` outside.  Colour is RGBA bytes (`0xff0000ff` = red).
- The quad (geometry with a per-vertex colour) works.  `gpucc -q
  fill.frag.spv fill.vert.spv` emits the fill shaders and the quad
  descriptors (attribute buffer stride 32 / size 192, two attributes at
  offsets 0 and 16, varying buffer 96, `index_count = 6`);
  `contrib/gpucc/mkpack.py --fill` turns them into
  `sys/src/cmd/gpufs/shaderpack_fill.h`; `gpufs` mode 9 (`echo quad ... >
  /srv/gpu/ctl`) submits the chain into the scanout.  Board run 19:
  `HARVEY-ARM64 GPU QUAD PASS`, six vertices and twelve fp16 varying words,
  `fbdump2png` 0/4096 wrong per quad.  The tiler bins a 64x64 quad at the
  2048 px level, the fragment job's bound is the quad's tiles, the tiler
  position is `PosVa`, the vertex colour arrives as an IDVS fp16 varying
  (`[B | G<<16, R | A<<16]`), and the per-draw clear is black while the
  shader writes the colour.  `util/arm64/test_gpufs_fbd.py` decodes the
  descriptor words; `testdata/quad-fbd-hw19.log` is the passing log.
- Blended quads (milestone A): `quad ... blend [<dst>]` sets the BLEND
  descriptor to fixed-function `src-alpha / one-minus-src-alpha`
  (`0x201 0xf0503503 0x5a 0xed000`, the same words `pan_pack` produces)
  and the per-draw clear to the destination.  `quadtest` draws red at alpha
  0x80 over blue and requires `0x80007f`; the check is in
  `test_gpufs_fbd.py` (descriptor plus the sampled arithmetic).  Board run
  20 (image `c5648d8d`) passed: `quadtest blend 0x80ff0000 over
  0xff0000ff -> 0xbf80007f ... expect 0x80007f ok`, `HARVEY-ARM64 GPU
  QUAD PASS`, `fbdump2png` 0/4096.  The X byte 0xbf is the blended alpha
  (destination 0xff, source 0x80), so the alpha function is right too.
  `util/arm64/testdata/quad-fbd-hw20.log`; the ctl syntax is also exercised
  in QEMU (`test_gpufs_ctl.py`).
- Textured quads (milestone B): `quadtex [<x> <y> <w> <h>]` (mode 10) draws
  the quad geometry with `(u,v,0,1)` in attribute 1 and samples the blit's
  64x64 four-quadrant RGBA8 texture through the same surface/texture/sampler
  descriptors.  `gpucc -t` and `mkpack.py --tex` generate
  `shaderpack_tex.h`; the fragment fetch becomes the compiler's VAR_TEX
  message preload (RSD word 2 `0x10001`, word 15 `0x8002`), so the draw
  must carry the texture and sampler pointers (`0xa004100`/`0xa004200`).
  `quadtest` maps the texture 0..1 across a 128x128 rect and requires TL
  red / TR blue / BL green / BR white, the blit's proven orientation.
  `test_gpufs_fbd.py` checks the RSD counts and preload, the draw pointers,
  the texture/surface/sampler words and the UV varying.  `quadtex x y w h
  [u0 v0 u1 v1]` takes the source rectangle in texels (default `0 0 64 64`)
  and the UVs carry it across the quad, so the same draw blits any source
  rectangle into any screen rectangle (gpu-bringup item 3).  `quadtest`
  adds a 10x10 patch across the red/blue boundary (27,11..37,21) and
  requires red/blue/red/blue; ignoring the UVs gives red/blue/green/white.
  Board run 21 (image `aa4579aa`) passed the blend and both textured
  draws but lost the following solid quads: green's post-tiler positions
  stopped after four vertices and blue's varying buffer was all zero, with
  every descriptor and both job statuses correct.  The position/varying
  chunks are `drvdma`'s cached memory; the CPU zeroes them but gpufs never
  cleaned them, so a dirty line could be written back over the IDVS output.
  Image `fcc8c802` cleans `var` and `pos` next to the pool and heap and
  prints `fbd dma clean pool=… heap=… var=… pos=…`; the checker validates
  that line when present, and `testdata/quad-fbd-hw21-bad.log` is the
  negative fixture (truncated positions + zeroed varying must be named).
  Board run 22 (image `fcc8c802`) passed: seven quads, `fbd dma clean` on
  every draw, `test_gpufs_fbd.py` `PASS: 7 quad(s), 0 problem(s)`
  (`testdata/quad-fbd-hw22.log`).  Mode 11 (`echo surface [<w> <h>]`)
  renders the same quad into a cached DMA surface (base `SurfVa`, stride
  `w*4`) and reads the quadrants back; the checker validates the surface
  target, bases/stride/size, clean/invalidate pair and colours.  Board run
  23 (image `1aaa9122`) passed both: quadtest (seven quads, GPU QUAD PASS)
  and `surface 128 128` (TL 0xffff0000 TR 0xff0000ff BL 0xff00ff00
  BR 0xffffffff ok); logs `testdata/quad-fbd-hw23.log` and
  `quad-fbd-hw23-surf.log`; the bisect image `831269c0` also passed
  quadtest.  Two earlier attempts on the same image wedged after typing
  immediately at the prompt and were not reproduced after a ~10 s settle;
  open boot/console-timing risk.  Mode `present` renders a scanout-sized
  surface and hands it to the VOP: `vop2present()` ping-pongs the VOP-IOMMU
  view (`PresentIova0`/`PresentIova1`), stages `Smart0YrgbMst` and
  `Smart0Region0Ctrl=1` in one update, writes a single `VopCfgDone`
  (`0x8001`), waits for the VP0 done bit to clear, and only then unmaps the
  old slot; gpufs prints `sync=ok` and the software `frame` sequence.  The
  order is gate-tested by `util/arm64/test_vop_present.py` (the old
  disable/commit/enable order is rejected); see
  `doc/drivers/gpu-bringup.md`.  Board run 24 exercises it.
- The guest/panfrost route is parked (`util/arm64/lkl-gpu.config.pending`):
  LKL is nommu and panfrost needs MMU, and LKL's MMU mode maps pages at a
  fixed virtual address, which Harvey's user space cannot provide.  The
  `gpu` LKL family definition and DTS are kept in the tree, not started.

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
  Not yet tried on the phone.  `emmclog` (committed with the bring-up)
  maps the eMMC controller: it and the `bengal_usb` guest cannot both
  claim it.

## Rules for drivers

- Get DMA memory from `#P/dma/clone` (or `drvdma` in `drvkit`), never by
  mapping the arena: on `pdma` and after, there is no `dma` segment.
- Every `drvdma` chunk is cached: clean after the CPU writes it and before
  the device reads it, invalidate after the device writes it and before the
  CPU reads it.  gpufs's position/varying chunks missed the clean and run 21
  lost the IDVS output; the audit in `doc/drivers/gpu-bringup.md` lists the
  chunks.  `mapgpu` installs a fresh level-3 table per map and retires the
  previous generations (two live per VA), so repeated draws neither leak
  segments nor rewrite a live table; the QEMU ctl test's `dmatest` runs the
  draw's six mappings 24 times.
- Claim a device before mapping it or waiting on it, and keep the claim
  file open (`drvclaim`/`drvmap` in `drvkit` do this).
- Program devices only with physical addresses from your own chunks: the
  kernel isolates chunks from the CPU's side, not yet from devices.

## Building and testing (arm64)

- `python3 util/arm64/test_full_kernel.py` builds the kernel and userland
  and boots them in QEMU virt at 256/512 MiB with GICv2 and at 512 MiB
  with GICv3 with 1 and 8 CPUs.  It needs the earlier stages' outputs in
  `build/` (`util/arm64/build_emu.py` and others); in a fresh worktree,
  copy `build/` from a tree that has them (`cp -a`, not hard links).
- The committed `util/arm64/build_userland.py` compiles
  `sys/src/cmd/emmclog/emmclog.c`, which is committed too, so a clean
  checkout builds it.
- The build needs `../9vm` (for `mksys.py`) and `../purgatorio` (for the
  Dis runner, `util/arm64/build_emu.py`) beside the tree, and
  `util/arm64/build_libc.py` and `build_emu.py` run before the kernel; the
  CI job (`.github/workflows/aspera-quality.yml`) shows the commits it
  pins.  The limbo-generated headers are committed in
  `util/arm64/emu/gen` (regenerate with `gen/mkgen.sh`).
- LKL: `python3 util/arm64/build_lkl.py --lkl
  /tmp/opencode/lkl-install/lib/lkl.o --include
  /tmp/opencode/lkl-install/include`, then
  `util/arm64/test_lkl_boot.py --kernel build/arm64-kernel/harvey.img
  --elf build/arm64-lkl/lklboot`.
- QEMU tests that type at the shell must wait until after
  `HARVEY-ARM64 RC START` (init starts an LKL guest first; about 50 s).
- `python3 util/arm64/test_userentry_irq.py` builds a kernel with the
  ELR_EL1-to-SPSR_EL1 window in `arm64enteruser` widened
  (`ARM64_TEST_USERENTRY_WINDOW`) and boots it: the EL0 entry must survive
  a timer interrupt.  Without the `daifset` mask the IRQ vector restores
  ELR_EL1 to the interrupted kernel pc and the eret enters EL0 there; the
  test then panics at `FILE-EXEC START` with a user fault whose pc is
  inside `arm64enteruser` (seen once on a QEMU boot of image `9fa8059`,
  reproduced deterministically by this test).
- `build/arm64/test-fdt <dtb> inspect` prints the board class, early
  ranges and every device the kernel would discover.  A U-Boot control
  DTB may lack `/memory`; add one with `fdtput` before inspecting.  The
  Orange Pi 3B v1.1 DTB (with a synthetic 2 GiB `/memory`) reports
  `board rk3566` and 46 classified devices.
- `python3 util/arm64/test_sdimg.py` builds a two-board SD image,
  extracts the FAT contents, and checks `dtbs/`, `board.dtb`, `boot.cmd`,
  the stamped `/chosen` ranges and that the input DTBs are untouched.
- `python3 util/arm64/test_packboot.py` builds an Android boot image,
  checks the header sizes, the stamped `/chosen` ranges and the
  `harvey,lkl-arena-size` value.
- Multi-bank RAM: build with `ARM64_TEST_MULTIBANK=1` and boot QEMU virt
  with `-m 4G`; the banner must show `banks 2`, `total 0x80000000`, and
  `ARM64 multibank:` free pages well above 262144 (the first bank alone).
- A Plan 9 wait message is `"<prog> <pid>: <status>"`: match the status
  with `strstr`, not `strcmp`.

## Building and testing (arm32)

- `python3 util/arm/build_userland.py` builds the ARM32 libc and the
  embedded userland into `build/arm32-user/bin` (16 boot files).  Run it
  once in a fresh worktree before the kernel build: without it the kernel
  embeds no `/boot/init` and the guest exits at once.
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
