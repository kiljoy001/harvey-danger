# Time on the SM-T113 (SC8830): what is and is not clocked

Everything below was measured on the tablet with a diagnostic build that
prints a COUNTS/FROZEN verdict per counter, and cross-checked against the
vendor kernel source in `ports/goyave/upstream/linux` and the stock DTB.

## The counters the SoC advertises

| Block | Address | Role in the vendor kernel | IRQ |
|---|---|---|---|
| SYSCNT | `0xf5204000` | millisecond system counter: cmp `+0x00`, count `+0x04`, ctl `+0x08`, shadow `+0x0c` | 118 (GIC 150) |
| AON timer 0 | `0xf51f4000` | per-CPU clockevent (`sci_timer_init`) | 28 (GIC 60) |
| AON timer 1 | `0xf51f4000 + 0x20` | clocksource, `TIMER_NEW` (CTL bit 8), read `CNT_RD` (`+0x10`) inverted | - |
| APTIMER0 | `0xf5202000` | broadcast timer | 29 (GIC 61) |
| APTIMER1/2 | `0xf5292000` / `0xf5294000` | local timers | 119/121 |
| ARM generic | `CNTFRQ`/`CNTVCT` | not used by the vendor | - |

Register layout of the AON/AP timer blocks: LOAD `0x00`, VALUE `0x04`,
CTL `0x08` (bit 6 period, bit 7 enable, bit 8 `TIMER_NEW`), INT `0x0c`
(bit 0 enable, bit 3 write-1-to-clear), CNT_RD `0x10`.

`REG_AON_APB_APB_EB0/EB1` (`0xf5250000`, set alias `+0x1000`) enable the
timer APB clocks; `sci_enable_timer_early()` sets
`BIT_AON_TMR|BIT_AP_SYST|BIT_AP_TMR0` (EB0 bits 11/10/12) and
`BIT_AP_TMR1|BIT_AP_TMR2` (EB1 bits 9/10).

## What the tablet actually does

* The APB enables **stick** (EB0/EB1 read back the bits).
* Every counter still reads back the value that was written and never
  advances: AON timer 0 `VALUE`/`CNT_RD`, AON timer 1 `CNT_RD`, and the
  SYSCNT millisecond counter that the bootloader itself uses.
* `CNTFRQ` is 0 and `CNTVCT` does not advance either.
* Forcing the AON APB mux (`REG_AON_CLK_AON_APB_CFG` bits 1:0) to
  ext_26m changes nothing, and the vendor clock tree gives `ext_32k` no
  enable gate at all.

The common cause is therefore the count source, not the register bus,
the mux, the IRQ path or the programming sequence: the OS-visible clocks
are left off by the bootloader and are turned on by Linux-only init
(`of_clk_init`, `clk-sc.c`, the ANA/ADI 32 kHz), which we have not
reproduced.  In other words, writing the timer is fine; nothing is
ticking it.

## The clock we actually use

`PMCCNTR`, the PMU cycle counter, counts the core's own clock, so it
advances whenever instructions execute - it cannot be gated away from
under us.  Enabled with `PMCR.E` (`PMCNTENSET` bit 31 for CCNTR) and read
with `mrc p15, 0, r0, c9, c13, 0`; the helpers are `arm32pmcctl`,
`arm32pmcrread`, `arm32pmcntenset` and `arm32pmcread` in `l.S`.

Because there is no interrupt to hang a clock on, the clock is **polled**
(`arm32pollclock()` in `timer.c`):

* probe mode (`portclock == 0`): it advances `fasttime` and the probe
  `ticks` at `HZ`;
* port mode: it adds the elapsed microseconds to `fasttime` and calls
  `timerintr()` when the deadline set by `timerset()` is reached.

Poll sites: the boot spin and the `splprobe` calibration loop, syscall
entry, and `idlehands()`.  `arm32fastnow()` adds the not-yet-folded part
of the interval, so `fastticks()` has microsecond resolution between
polls.

Consequences worth remembering:

* Any kernel or user loop that never polls stops time for the machine.
  `kspin` (the preemption self-test) polls for that reason.
* There is no user-mode preemption: a CPU-bound user process is only
  interrupted when it traps.  A real interrupt source is still wanted.
* The nominal rate is 1.2 GHz (`PmcHz`), uncalibrated; time may run a
  few percent fast or slow until we can compare against a clocked
  reference.

## Hardware bugs QEMU hid

Two defects only appeared on the tablet:

1. **Page tables must be cleaned to PoC.**  They are written through the
   write-back cache and the table walker reads physical memory.
   `arm32cacheclean()` (`DCCMVAC`) is called for the L1 and L2 before
   TTBR0 is loaded in `arm32mmuswitch()`.  Without it the first switch
   into a process page table takes a translation fault; QEMU does not
   model caches, so virt never showed it.
2. **The panel is Normal Non-cacheable, not Device.**  Device memory made
   the console's scroll (a byte copy of ~530 KiB) stall the bus.  The
   buffer is now mapped `AttrNormalNC` and the scroll copies words.

Also: `kernmap()` must carry every window the kernel touches while a
process page table is active - it now includes the panel and the
`0xf5000000..0xf6000000` peripheral window, not just RAM, the vectors,
`uart1` and the GIC.

## Diagnostics

`arm32timerdiag()` prints one COUNTS/FROZEN verdict per counter
(`pmccntr`, `syscnt`, `aon t1`, `aon t0`) plus the APB readback, so one
boot answers which block is clocked.  A kernel fault prints `F1`-`F4`
with the last eight stage codes, the pc/far/dfsr/ifar, sp/lr and any
kernel-looking return addresses on the stack; `trace('X')` calls in
`start.c` leave a letter per step for hangs that never fault.
