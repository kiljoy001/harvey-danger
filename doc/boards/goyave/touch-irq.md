# GPIO82 touch interrupt — vendor/RE table

Status: table first.  The pure sequence and the driver follow.  Hardware
already proved the path once: the rforkprobe image reported `irq 85`
during the watch with 164 packets and parsed release events.  **`irq 85`
there is the interrupt count, not the GIC ID**; the touch line is SPI 35
= GIC 67.

Sources: `vendor-sc/gpio-eic.c`, `vendor-sc/mach/__regs_aon_apb.h`,
`stock.dts`, and the vendor MMS-449 driver under
`ports/goyave/upstream/vendor-touch`.  The firmware RE (M4HP) gives the
INT assert/deassert addresses `0x372c`/`0x375c`: the vendor ISR reads the
packet to its end and that deasserts INT.

## 1. Pin and controller

| Item | Value | Citation |
|---|---|---|
| Pin | `d_gpio 82`, active low | `stock.dts:1894-1902` (touch node `gpios`); `rev04.dts:353-359` |
| Controller | `sprd,d-gpio-gpio`, phandle `0x34`, gpiobase 0, 256 pins | `stock.dts:1681-1691` |
| Parent interrupt | `interrupts = <0 0x23 0>` -> SPI 35 -> GIC 67 | `stock.dts:1690`; `input-plan.md` |
| GPIO physical base | `0x40280000` | `__hardware-sc8830.h:254` |
| Group / bit | 16 lines per group at +0x80; pin 82 -> group 5 (+0x280), bit 2 (`0x4`) | `gpio-eic.c:32-50` |
| GPIO clock | `AON_APB_EB0` (`0x402e0000`) bit 3 | `gpio-eic.c:652`; `__regs_aon_apb.h:101` |
| Vendor request | `gpio_request(82)`, `gpio_direction_input(82)`, `gpio_to_irq(82)` | `melfas_mms400_mod.c:394-399,417` |
| Trigger | `IRQF_TRIGGER_LOW \| IRQF_ONESHOT` | `melfas_mms400.c:940` |

## 2. GPIO register setup and polarity

Offsets are group-relative (`gpio-eic.c:32-50`): DATA 0x00, DMSK 0x04,
DIR 0x08, IS 0x0c, IBE 0x10, IEV 0x14, IE 0x18, RIS 0x1c, MIS 0x20,
IC 0x24, INEN 0x28.

| Order | Register | Bit/value | Meaning | Citation |
|---|---|---|---|---|
| 1 | `AON_APB_EB0` +0 | bit 3 = 1 | GPIO block clock | `gpio-eic.c:652`; `__regs_aon_apb.h:101` |
| 2 | `DMSK` +0x04 | bit = 1 | claim/mask the pin from the GPIO function | `gpio-eic.c:170,177` |
| 3 | `DIR` +0x08 | bit = 0 | input | `gpio-eic.c:183-184` |
| 4 | `INEN` +0x28 | bit = 1 | input enable | `gpio-eic.c:183-184` |
| 5 | `IS` +0x0c | bit = 1 | level, not edge | `gpio-eic.c:411-414` |
| 6 | `IBE` +0x10 | bit = 0 | not both edges | `gpio-eic.c:411-414` |
| 7 | `IEV` +0x14 | bit = 0 | vendor level-low selection | `gpio-eic.c:411-414` |
| 8 | `IC` +0x24 | bit = 1 | clear any pending | `gpio-eic.c:352` |
| 9 | `IE` +0x18 | bit = 1 | unmask | `gpio-eic.c:360,368` |

The pin is level-low: `IS=1`, `IBE=0`, `IEV=0` is the vendor's
`IRQF_TRIGGER_LOW` configuration.  `MIS`/`RIS` (+0x20/+0x1c) are the
masked/raw status used for diagnosis.

## 3. GIC (SPI 35 = GIC 67)

| Order | Register | Offset / bit | Value | Citation |
|---|---|---|---|---|
| 10 | `GICD_IPRIORITYR` | `0x400 + (67 & ~3)` = `0x440` | `0xa0a0a0a0` | kernel `timer.c:arm32gicinit`; current `touchhw.c` |
| 11 | `GICD_ITARGETSR` | `0x800 + (67 & ~3)` = `0x840` | `0x01010101` (CPU0) | same |
| 12 | `GICD_ICPENDR` | `0x280 + (67/32)*4` = `0x288`, bit 3 | `1 << 3` | GIC-400; same |
| 13 | `GICD_ISENABLER` | `0x100 + (67/32)*4` = `0x108`, bit 3 | `1 << 3` | GIC-400; same |

## 4. Ack / rearm order

The handler is a top half plus a bottom half, matching
`IRQF_ONESHOT`: the top half acknowledges and masks, the bottom half reads
the vendor packet to its end and only then re-arms.

| Phase | Order | Action | Why | Citation |
|---|---|---|---|---|
| Top half | 1 | GPIO `IC` bit = 1 | acknowledge the GPIO | `gpio-eic.c:352` |
| Top half | 2 | GPIO `IE` bit = 0 | level-low would re-fire until the packet is read | `gpio-eic.c:360,368` |
| Top half | 3 | wake the read kproc; GIC `EOIR` | EOI is issued by `main.c` after the handler | kernel `main.c:arm32irqhandler` |
| Bottom half | 4 | read `1+event_size` at R0=2/R1=0x10, then continuation | reading to the packet end deasserts INT | `melfas_mms400.c:493-524`; M4HP `0x5bf0 -> 0x375c` |
| Bottom half | 5 | GPIO `IC` bit = 1 | clear any latched edge | `gpio-eic.c:352` |
| Bottom half | 6 | GPIO `IE` bit = 1 | re-arm only after the read | `gpio-eic.c:360,368` |

The setup order is IC before IE and GIC pending-clear before enable; the
ack is IC then mask; the rearm is IC then unmask.  The pure table below
pins those orders.

## 5. Fallback flag

`ARM32TOUCH=1` selects the interrupt driver (default).
`ARM32TOUCHPOLL=1` selects a 10 ms polling kproc instead, for a hardware
fallback while the IRQ path is being proved; it does not touch the GPIO
IE/GIC enable.
