# Hang watchdog kick/magic — root cause and vendor comparison

Trigger: the 21:08 usbprobe image `e4b47c86`, the first image with the
hang watchdog armed by default, entered a reboot loop and never appeared
on USB, so its resets did not reach download mode.  The watchdog is now
opt-in (`ARM32WATCHDOG=1`); this is the analysis of the kick and magic.

## Vendor sequence

The stock kernel starts and feeds **three** watchdogs
(`linux/drivers/watchdog/sprd_wdt_sys.c`):

| Watchdog | Margin | Feed/enable |
|---|---|---|
| chip (ANA WDG) | 15 s | `WDG_LOAD_TIMER_VALUE` (`watchdog.h:99-111`) |
| AP | 12 s | `AP_WDG_LOAD_TIMER_VALUE` (`watchdog.h:113-122`) |
| CA7 | 10 s, IRQ 9 s | `CA7_WDG_LOAD_TIMER_VALUE` (`watchdog.h:124-133`) |

- `sprd_wdt_sys.c:47-58`: margins and `wdt_feed_all()` =
  `FEED_ALL_WDG(chip, ap, ca7, ca7_irq)`.
- `watchdog.h:127-133`: `FEED_ALL_WDG` feeds AP, chip and CA7 in that
  order; **no lock writes**.
- `watchdog.h:146-151`: `DISABLE_ALL_WDG` clears chip `CNT_EN|RST_EN`,
  AP `CNT_EN|RST_EN`, CA7 `CNT_EN|RST_EN|INT_EN`.
- `watchdog.h:175-200` (`watchdog_start`): chip via ADI, AP/CA7 via
  `sci_glb_*`; it unlocks the locks, loads, sets `NEW_VER` and
  `CNT_EN|RST_EN` (CA7 also `INT_EN`).  AP/CA7 locks are not re-locked.
- `watchdog.c:55-70` (`sprd_turnon_watchdog`): chip WDG unlock
  (`WDG_LOCK=0xE551`), `NEW_VER`, load, `CNT_EN|RST_EN`, lock
  (`~0xE551`).
- `glb.c:69-78`: `sci_glb_clr` on SCX35 is a direct read/AND/write to
  the physical register (the `__is_glb` branch is compiled out).

## Download magic

- `sec-reboot.c:93`: `SPRD_INFORM2 = 0x12345678` ("don't enter lpm mode").
- `sec-reboot.c:105-106`: `SPRD_INFORM3 = 0x12345670 | 1 = 0x12345671`.
- `watchdog.c:47-49`: `ANA_RST_STATUS = 0x40` (`HWRST_STATUS_NORMAL`).
- `sec_debug.h:47-58`: `SPRD_INFORM3 = SPRD_IRAM0_BASE + 0xf90`;
  `SPRD_IRAM0_PHYS 0x0` (`__hardware-sc8830.h:451-453`).
- **Survival:** no vendor line states IRAM retention across a WDG reset.
  Hardware evidence: `ca3c12c4` armed the **chip** WDG with the full
  INFORM2/3 + `ANA_RST_STATUS` sequence and reached `04e8:685d`.  The
  AP/CA7 reset path has no such evidence; it is therefore avoided below.

## Step-by-step comparison

| Step | Vendor | Ours before | Ours now |
|---|---|---|---|
| Magic | INFORM2, INFORM3, `ANA_RST_STATUS` | **INFORM3 only** | INFORM2, INFORM3, `ANA_RST_STATUS` |
| Watchdogs armed/left | chip 15 s, AP 12 s, CA7 10 s; fed together | bootloader/vendor AP+CA7 still armed; we fed **chip only** | AP/CA7 controls cleared (`DISABLE_ALL_WDG`), then chip armed |
| Kick | `FEED_ALL_WDG`: AP load, chip load, CA7 load; no lock write | chip load only, every 1 s | chip load only; AP/CA7 are disabled, so no un-fed dog |
| Lock | chip unlock/load/enable/lock (`watchdog.c:55-70`) | matches chip | matches chip |
| Reset source | chip WDG (proven) | AP/CA7 fire first (10/12 s) | chip WDG only |

**Why it looped:** the stock/bootloader AP (12 s) and CA7 (10 s) watchdogs
were still enabled.  `arm32watchdogtick()` wrote only the chip load
registers, so those two expired before the 15 s chip margin; their reset
does not carry the proven chip-WDG download handoff, and the hang
sequence also omitted INFORM2/`ANA_RST_STATUS`.  The reset was therefore
a normal reboot, not download mode.

**Fix:** `rebootdl_hang_seq` now writes the full magic and clears the
AP/CA7 controls (`AP_WDG_CTRL` `0x40290008` = CNT|RST, `CA7_WDG_CTRL`
`0x40320008` = CNT|RST|INT, direct MMIO per `glb.c:69-78`) before arming
the chip WDG.  `test_reboot` checks the 14-op order, values and masks.
The watchdog remains opt-in (`ARM32WATCHDOG=1`) until the chip kick is
proven on hardware.

## Read-back gate and deliberate-hang test

`arm32watchdoginit()` now runs the magic/AP-CA7 prepare sequence, reads
back `SPRD_INFORM2`, `SPRD_INFORM3`, `ANA_RST_STATUS`, `AP_WDG_CTRL` and
`CA7_WDG_CTRL`, and calls `rebootdl_verify()`.  Any mismatch (1 INFORM2,
2 INFORM3, 3 RST status, 4 AP still enabled, 5 CA7 still enabled) prints
the values, clears the chip `CNT|RST` and refuses to arm.  Only a verified
sequence reaches `rebootdl_wdg_seq()` and sets `rebootdl_armed`.

`ARM32WATCHDOG=1 ARM32TESTHANG=1` builds the deliberate-hang test: after
a successful verified arm it calls `arm32hangtest()`, disables interrupts
and waits with no timer kicks, so the chip watchdog must reset into
download mode.  Until that image is observed at `04e8:685d`, the hang
watchdog stays off in every default image.
