# goyave reboot-to-download (Odin) — vendor bring-up table

Status: table and design.  No flash yet.  Goal: one flash proves that a
`reboot download` request reaches Samsung download mode (Odin,
`lsusb` `04e8:685d`) with no button sequence, and that a panic or a hung
kernel can be sent there without bricking the tablet.

Every register, base, bit and order below is read from the vendor kernel
source in this tree:

- `linux/` = `/home/scott/Repo/harvey/ports/goyave/upstream/linux`
- `vendor-sc/` = `ports/goyave/upstream/vendor-sc`
- `stockk/` = `ports/goyave/upstream/stockk`

The tablet is the SC8830 / `sprd,scx35` goyave board.

## 1. What the vendor does, in order

`sec_reboot_notifier()` is the reboot notifier; `arch_reset()` is the
machine reset:

- `linux/arch/arm/mach-sc/sec-reboot.c:68-70`: `REBOOT_MODE_PREFIX 0x12345670`,
  `REBOOT_MODE_NONE 0`, `REBOOT_MODE_DOWNLOAD 1`.
- `sec-reboot.c:93`: write `0x12345678` to `SPRD_INFORM2`.
- `sec-reboot.c:105-106`: write `REBOOT_MODE_PREFIX | REBOOT_MODE_DOWNLOAD`
  (`0x12345671`) to `SPRD_INFORM3`.
- `sec-reboot.c:127`: `flush_cache_all()`.
- `linux/arch/arm/mach-sc/include/mach/system.h:24-28`: `arch_reset()` =
  `sprd_set_reboot_mode(cmd); sprd_turnon_watchdog(50);`.
- `linux/arch/arm/mach-sc/watchdog.c:25-52`: `sprd_set_reboot_mode()`.
  **For `cmd = "download"` it matches no branch and writes
  `HWRST_STATUS_NORMAL` (0x40)**; the download request lives only in
  `SPRD_INFORM3`.
- `watchdog.c:55-70`: `sprd_turnon_watchdog(50)` arms the **chip watchdog**
  (below); `watchdog.c:72-83` is the off path.
- `linux/arch/arm/mach-sc/pm-scx35.c:1531-1538`: `sc8830_machine_restart()`
  disables IRQ/FIQ, calls `arch_reset()`, then waits.

So the reset is a watchdog reset, not a PMIC/PSCI reset:

| # | Register | Physical | Field / value | Order | Vendor |
|---|---|---|---|---|---|
| 1 | `SPRD_INFORM2` | `0x000000f8c` | `0x12345678` ("don't enter lpm mode") | before INFORM3 | `sec-reboot.c:93` |
| 2 | `SPRD_INFORM3` | `0x000000f90` | `0x12345671` = prefix `0x12345670` \| download `1` | before reset | `sec-reboot.c:68-70,105-106` |
| 3 | `ANA_REG_GLB_POR_RST_MONITOR` | `0x400388e8` | `0x40` (`HWRST_STATUS_NORMAL`) | at reset | `watchdog.c:48`; `watchdog.h:219` |
| 4 | `ANA_REG_GLB_ARM_MODULE_EN` | `0x40038800` | bit 2 `BIT_ANA_WDG_EN` = 1 | first WDG step | `watchdog.c:62`; `__regs_ana_glb.h:29,126` |
| 5 | `ANA_REG_GLB_RTC_CLK_EN` | `0x40038808` | bit 2 `BIT_RTC_WDG_EN` = 1 | first WDG step | `watchdog.c:64`; `__regs_ana_glb.h:31,148` |
| 6 | `WDG_LOCK` | `0x40038060` | `0xE551` (unlock) | before CTRL | `watchdog.c:65`; `watchdog.h:90,108` |
| 7 | `WDG_CTRL` | `0x40038048` | bit 2 `WDG_NEW_VER_EN` = 1 | before load | `watchdog.c:66`; `watchdog.h:112-114` |
| 8 | `WDG_LOAD_HIGH`/`LOW` | `0x40038044`/`0x40038040` | `cnt = (ms*1000)/32768`; `ms=50` -> `1` | before enable | `watchdog.c:59,67`; `watchdog.h:96-110` |
| 9 | `WDG_INT_RAW` | `0x40038050` | bit 4 `WDG_LD_BUSY_BIT`; poll until 0 | after load | `watchdog.h:115,124-135` |
| 10 | `WDG_CTRL` | `0x40038048` | set bit 1 `WDG_CNT_EN_BIT` \| bit 3 `WDG_RST_EN_BIT` | last | `watchdog.c:68`; `watchdog.h:112,124` |
| 11 | `WDG_LOCK` | `0x40038060` | `~0xE551` = `0x1AAE` (lock) | last | `watchdog.c:69` |

Base arithmetic:

- `SPRD_IRAM0_PHYS 0x0`, size 4 KiB (`vendor-sc/mach/__hardware-sc8830.h:451-453`);
  `SPRD_IRAM0_BASE = SCI_IOMAP(0x3d0000)` = virtual `0xf53d0000`
  (`__hardware-sc8830.h:27-29`).
- `SEC_DEBUG_MAGIC_VA = SPRD_IRAM0_BASE + 0xf80`;
  `SPRD_INFORM0 = +4`, `INFORM2 = +0xc`, `INFORM3 = +0x10`
  (`vendor-sc/mach/sec_debug.h:47-58`).  Physical:
  `0xf88`, `0xf8c`, `0xf90`.
- `SPRD_ADISLAVE_PHYS 0x40038000` (`__hardware-sc8830.h:477-478`);
  `ANA_WDG_BASE = +0x40` -> `0x40038040` (`:532`);
  `ANA_CTL_GLB_BASE = +0x800` -> `0x40038800` (`:545`).

`SPRD_INFORM3` is in the on-chip IRAM at physical 0x0.  The arm32 kernel
does not map that section today (`sys/src/9/arm/mmu.c:60-110`), so the
write needs a kernel-only `L1[0] = section(0, AttrDevice)`; `kernmap()`
does not copy `L1[0]` into a process, so the user text at `0x20000` keeps
its own coarse L2 table.

## 2. Vendor access method (and the polarity that matters)

The watchdog and the ANA GLB are in the ADI/ANA slave space.  The vendor
uses `sci_adi_raw_write()` / `sci_adi_set()` / `sci_adi_clr()`:

- `sci_adi_raw_write()` = `sci_adi_write_fast(reg, val, 1)`;
  `__adi_write()` builds a 32-bit write of the 16-bit value to the register
  address (`linux/arch/arm/mach-sc/adi.c:244-266`).
- `sci_adi_set/clr()` = read-modify-write through the ADI read command
  (`adi.c:282-296`; read `:163-192`, `REG_ADI_RD_CMD`/`RD_DATA`).
- `ADI` base `0x40030000`, `RD_CMD +0x24`, `RD_DATA +0x28`
  (`vendor-sc/mach/__hardware-sc8830.h:474`; the register map used by the
  touch/ADI code).

Polarity:

- Reset is asserted by **enabling** `WDG_RST_EN_BIT` (bit 3), not by a
  separate reset register.  There is no kick in `sprd_turnon_watchdog`:
  the counter is loaded once and allowed to expire.
- `WDG_CTRL` bit 0 `WDG_INT_EN_BIT` is left clear on this path (no
  interrupt); `WDG_NEW_VER_EN` (bit 2) is set before the load.
- `WDG_LOCK` must be `0xE551` for the CTRL/LOAD writes and `0x1AAE`
  afterwards.
- `ANA_AGEN` bit 2 and `ANA_RTC_CLK_EN` bit 2 are both **1 = enable**.
- `HWRST_STATUS_NORMAL` is `0x40`; `panic` would be `0x80`, but the
  download path writes normal because `sprd_set_reboot_mode()` has no
  "download" case.

## 3. Disagreements and gaps (not guessed)

1. **No separate USB/reboot firmware-RE file exists in this tree.**  The
   only RE notes are the touch M4HP/G1F files.  This table is vendor
   source + stock DTS.  The Odin USB ID `04e8:685d` is the observed
   Samsung download-mode ID, not something the vendor source states.
2. **The `watchdog.c:59` count formula is dimensionally wrong for a
   timeout in milliseconds**: `ms*1000/32768` gives 1 for `ms=50`
   (~30 us of 32.768 kHz ticks), not 50 ms.  For the reboot path this is
   harmless (an immediate reset is the goal) and we copy it exactly.  For
   the hang watchdog we use the corrected `ms*32768/1000` and say so.
3. **`sprd_set_reboot_mode("download")` writes `HWRST_STATUS_NORMAL`**
   (`watchdog.c:47-49`), because "download" matches no branch.  The
   download mode is carried by `SPRD_INFORM3` only.
4. **The DTS `sprd,watchdog` node is a different watchdog.**  The stock
   DTB has `watchdog@40` (`stockk/dt/stock.dts:1720-1724`), used by the
   Linux `sprd,watchdog` driver (AP/AON watchdog).  `sprd_turnon_watchdog`
   uses the **chip** watchdog at `ANA_WDG_BASE` (`0x40038040`), not that
   node.  We follow the reboot path, not the DT node.
5. **`sec_debug.h` and `sprd_debug.h` define two different INFORM3
   regions**: `0xf90` (`sec_debug.h`, used by `sec-reboot.c`) and
   `0x4f74` (`sprd_debug.h`, `SPRD_IRAM_BASE + 0x3f74`).  We follow
   `sec-reboot.c`: `0xf90`.  If the bootloader checks the other region,
   the first flash will show it; the design keeps the magic write
   isolated so the address is a one-line change.
6. **The bootloader's own check address is not in the tree.**  The
   physical `0xf90` is derived from `SPRD_IRAM0_PHYS 0x0` and the
   `sec_debug.h` layout; the bootloader source is not exported.
7. **INFORM3 persistence.**  IRAM survives a warm/watchdog reset while
   the rail is on; a full power loss may lose it.  The vendor only writes
   it for the requested mode.  For the hang watchdog the magic must be
   set before the hang, so the design sets it at arm time and a normal
   `reboot` clears it first.  A power loss while armed may leave it set;
   that is the documented tradeoff (and would land in Odin, which is
   recoverable, not a brick).
8. **`writel(0x12345678, SPRD_INFORM2)`** is documented only by the vendor
   comment "Don't enter lpm mode"; there is no register spec.  We copy
   the value and order.

## 4. Design on top of the vendor path

### Hardware result (2026-11-30)

Image `ca3c12c4a5d5f9515675f0ba03d79b41a2f1cba0e318689211629c70a2645546`
was flashed at 19:58; the tablet re-entered download mode (`lsusb`
`04e8:685d`) after 26 s, with no button sequence.  The mechanism is the
vendor's: `sec-reboot.c:93` (INFORM2 `0x12345678`), `:105-106` (INFORM3
`0x12345671`), `:127` (cache flush), then `arch_reset()` =
`system.h:24-28` -> `sprd_set_reboot_mode()` (`watchdog.c:47-49`) and
`sprd_turnon_watchdog(50)` (`watchdog.c:55-70`).

`#c/reboot` with `download` and panic/fault through `hardhalt()` are
default.  The **hang watchdog is opt-in only** (`ARM32WATCHDOG=1`): the
21:08 probe image with it on by default looped, so it must not arm until
the kick and the magic sequence are proven on hardware.
`ARM32NODOWNLOAD=1` also disables the automatic panic/fault arm (the
explicit `#c/reboot download` command remains).  `ARM32TESTREBOOTDL=1`
remains only as a build-only 15 s countdown.

- `arm32rebootdownload()`: disable interrupts, switch `TTBR0` to the
  kernel L1, write INFORM2/INFORM3, `dsb`, write `ANA_RST_STATUS` 0x40,
  arm the chip watchdog exactly as the vendor (count 1), then spin.  The
  watchdog resets the SoC.
- `arm32rebootnormal()`: write INFORM3 `0x12345670` (NONE) first, then the
  same watchdog reset.  This keeps the hang-watchdog magic from turning a
  normal reboot into a download boot.
- **Panic/fault**: `die()`/`hardhalt()` call `arm32rebootdownload()` when
  the path is ready, so a panic or an unexpected exception resets to Odin.
  Before the IRAM/ADI setup the flag is clear and `hardhalt()` just waits
  (an early-boot fault cannot use the path yet).
- **Hang watchdog** (default on goyave): set the download magic **before**
  arming, arm with a 15 s corrected timeout, and kick once a second from
  the timer interrupt.  Normal running keeps kicking; a hang stops the
  kicks and the watchdog resets to Odin.  A normal `reboot` clears the
  magic first.  The sequence is the host-tested table below.
- **Command**: port `rebootcmd` gets a hook; the arm32 hook uses
  `rebootdl_mode()` (host-tested) to map `download` to the download path
  and plain `reboot`/nil to a normal reset that clears the magic.  This
  makes `echo reboot download > '#c/reboot'` work, and the USB console can
  call the same hook later.
- **Proof image**: `ARM32TESTREBOOTDL=1` (build-only) auto-calls the
  command after a 15 s printed countdown.

## 5. Host tests

Pure C, no kernel: `util/arm/test_reboot.c` checks

- `rebootdl_magic(DOWNLOAD)` = `0x12345671`,
- `rebootdl_magic(NONE)` = `0x12345670`,
- `rebootdl_wdgcount(50)` = `1` (vendor formula),
- `rebootdl_wdgcount_hang(15000)` = `491520` (corrected formula),
- the INFORM2 constant `0x12345678`,
- the whole register sequence table (`rebootdl_reboot_seq`,
  `rebootdl_wdg_seq`, `rebootdl_hang_seq`): order, register, value and
  polarity for INFORM2/3, `ANA_RST_STATUS`, ANA WDG enable/RTC clock,
  WDG lock/unlock, NEW_VER, load high/low, LD_BUSY poll, CNT_EN|RST_EN;
  download and normal modes, and the hang sequence.
