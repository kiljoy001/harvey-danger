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

## Root cause & verified hardware timer setup (2026-11-29)

1. **`SCI_IOMAP` virtual vs physical addresses**: Every `0xf5......` address
   in Spreadtrum's 3.10 DTS (`0xf51f4000`, `0xf5204000`, `0xf5250000`,
   `0xf5362000`) is a static Linux virtual address (`SCI_IOMAP_BASE =
   0xf5000000` in `arch/arm/mach-sc/include/mach/__hardware-sc8830.h`), not
   a physical MMIO address. Identity-mapping `0xf5000000` hit unallocated
   physical space above DRAM, which latched written values and never
   counted. The real SC8830 / SCX30G physical addresses are:
   - `SPRD_GPTIMER0_PHYS` (`AonTmrBase`): `0x40050000` (Timer 0 `+0x00`, Timer 1 `+0x20`, GIC SPI 28 = ID `60`)
   - `SPRD_INT_PHYS` (`SprdInt` AON wakeup INTC): `0x40200000`
   - `SPRD_APTIMER0_PHYS`: `0x40220000` (GIC SPI 29 = ID `61`)
   - `SPRD_SYSCNT_PHYS` (`Syscnt`): `0x40230000` (GIC SPI 118 = ID `150`)
   - `SPRD_AONCKG_PHYS`: `0x402d0000`
   - `SPRD_AONAPB_PHYS` (`AonApb`): `0x402e0000`
   - `SPRD_UART1_PHYS`: `0x70100000`
   - `SPRD_APBREG_PHYS`: `0x71300000`
   - `SPRD_INTC0_PHYS`: `0x71400000`
2. **32.768 kHz count-clock & WFI wakeup gates**:
   - `REG_AON_APB_APB_EB0` (`0x402e0000 + 0x1000` set alias): `BIT_AON_TMR_EB (1<<11) | BIT_AP_SYST_EB (1<<10) | BIT_AP_TMR0_EB (1<<12) | BIT_INTC_EB (1<<15)`
   - `REG_AON_APB_APB_RTC_EB` (`0x402e0000 + 0x1010` set alias): `BIT_AON_TMR_RTC_EB (1<<4) | BIT_AP_SYST_RTC_EB (1<<3) | BIT_AP_TMR0_RTC_EB (1<<5)`
   - Because GIC-400 stops its clock when all cores enter `WFI` (`arch/arm/mach-sc/irq.c`), SPI 28 (`IRQ_AONTMR0_INT`) must also be unmasked in `SPRD_INTC0` (`0x71400008 = 1<<28`) and `SPRD_INT` (`0x40200008 = 1<<2`).
3. **Live configuration in `sys/src/9/arm/timer.c`**:
   - **AON Timer 1** (`0x40050020`, `32768 Hz`, `PERIOD | ENABLE | TIMER_NEW`, `~CNT_RD`) provides monotonic hardware `fastticks()`.
   - **AON Timer 0** (`0x40050000`, `32768 Hz`, GIC ID `60`) delivers real hardware timer interrupts (`arm32timerack` clears `TIMER_INT_CLR`, `timerset` programs one-shot deadlines) and wakes `WFI`, preempting CPU-bound threads (`kspin`) and user processes cleanly.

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
