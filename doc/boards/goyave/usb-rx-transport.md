# USB RxFLvl transport (IRQ 87) — vendor table

Status: table first; the pure decoder/dispatcher and the `ARM32USBNUM`
wiring follow.  No hardware run.  Scope is the EP0 control path only;
the bulk endpoints are the next stage.

## 1. Interrupt and global enable

| Item | Vendor | Value |
|---|---|---|
| DWC IRQ | `IRQ_USBD_INT = SCI_IRQ(55)`, `IRQ_GIC_START = 32` | GIC ID 87 (SPI 55): `vendor-sc/mach/__irqs-sc8830.h:21,28,85` |
| RxFLvl status bit | `gintsts.b.rxstsqlvl` is bit 4 | `dwc_otg_regs.h:471-490` |
| RxFLvl mask bit | `gintmsk.b.rxstsqlvl` is bit 4 | `dwc_otg_regs.h:431-469` |
| Global interrupt gate | `dwc_otg_enable_global_interrupts` sets `GAHBCFG.glblintrmsk` (bit 0) | `dwc_otg_cil.c:331-338`; called after `core_init` at `dwc_otg_pcd_linux.c:1119-1123` and `dwc_otg_pcd.c:1064` |
| Our slave core-init | writes `GAHBCFG = 0` and never sets bit 0 | `usbinit_pure.c` step 4 — **gap this stage closes** |

The controller's interrupt line is gated by `GAHBCFG` bit 0, so the
`GINTMSK` bit alone is not enough.  The core-init table keeps the slave
value; the connect path ORs in bit 0.

## 2. RxFLvl handler order

`dwc_otg_pcd_handle_rx_status_q_level_intr` (`dwc_otg_pcd_intr.c:332-393`):

| Step | Action | Citation |
|---|---|---|
| 1 | clear `GINTMSK.rxstsqlvl` (no re-entry while draining) | `:336-338` |
| 2 | pop one entry: read `GRXSTSP` | `:340-342` |
| 3 | dispatch on `pktsts` (below) | `:349-385` |
| 4 | set `GINTMSK.rxstsqlvl` again | `:387-388` |
| 5 | clear `GINTSTS.rxstsqlvl` by writing 1 | `:389-392` |
| loop | the comment requires repeating until the queue is empty | `:320-330` |

The vendor code pops once per interrupt; the documented order is a drain
loop.  Our handler drains, bounded, and stops on an all-zero status word.

## 3. GRXSTSP decode

`device_grxsts_data_t` (`dwc_otg_regs.h:522-541`): `epnum` bits 3:0,
`bcnt` 14:4, `dpid` 16:15, `pktsts` 20:17, `fn` 24:21, reserved 31:25.

| `pktsts` | Name | FIFO action |
|---|---|---|
| 1 | `DWC_DSTS_GOUT_NAK` (`:534`) | none |
| 2 | `DWC_STS_DATA_UPDT` (`:531`) | read `ceil(bcnt/4)` words |
| 3 | `DWC_STS_XFER_COMP` (`:532`) | none |
| 4 | `DWC_DSTS_SETUP_COMP` (`:535`) | none |
| 6 | `DWC_DSTS_SETUP_UPDT` (`:536`) | read 8 bytes (2 words) |

## 4. FIFO read order and sizes

| Item | Vendor | Value |
|---|---|---|
| DFIFO0 | `reg_base + DWC_OTG_DATA_FIFO_OFFSET`; stride `DWC_OTG_DATA_FIFO_SIZE` | `0x20201000`, stride `0x1000`: `dwc_otg_cil.c:162-168`; `dwc_otg_cil.h:838-843` |
| Word count | `word_count = (bytes + 3) / 4`; only 32-bit reads | `dwc_otg_cil.c:4578-4601` |
| SETUP | `dest[0] = RD(DFIFO0); dest[1] = RD(DFIFO0)` = 8 bytes | `dwc_otg_cil.c:3168-3175` |
| SETUP extra pop | for `snpsid >= OTG_CORE_REV_3_00a` the vendor pops `GRXSTSP` once more, consuming the `SETUP_COMP` entry | `dwc_otg_cil.c:3176-3183` |
| RX FIFO depth | `GRXFSIZ = 0x320` words | `usb-core-init.md` row 7; `dwc_otg_cil.c:1700-1790` |
| EP0 max packet | 64 bytes | `dwc_otg_pcd_if.h:49` |

Our drain loop pops `SETUP_COMP` as its own ignored entry, which is the
same queue consumption as the vendor's extra pop.

## 5. Data flow into `usbep0`

| Packet | Pure call | Effect |
|---|---|---|
| `SETUP_UPDT`, EP0, `bcnt = 8` | `usbep0_setup(e, fifo, 8)` | parses the request, enters data/status phase |
| `DATA_UPDT`, EP0, `bcnt > 0` | `usbep0_out(e, fifo, bcnt)` | accumulates the OUT data stage |
| `SETUP_COMP` / `XFER_COMP` / `GOUT_NAK` | none | ignored |
| non-EP0 `DATA_UPDT` | none | ignored until the bulk EP stage |

`usbep0_in` is still driven by the IN-endpoint path (next stage); this
table only covers packets arriving in the RX FIFO.

## 6. GIC setup for ID 87

Same shape as the touch line (`touchirq_pure.c:49-56`, `timer.c:141-153`):

| Register | Offset | Value |
|---|---|---|
| priority (`GICD_IPRIORITYR`) | `0x400 + (87 & ~3) = 0x454` | `0xa0a0a0a0` |
| target (`GICD_ITARGETSR`) | `0x800 + 84 = 0x854` | `0x01010101` |
| clear pending (`GICD_ICPENDR`) | `0x280 + (87/32)*4 = 0x288` | bit 23 |
| enable (`GICD_ISENABLER`) | `0x100 + 8 = 0x108` | bit 23 |
