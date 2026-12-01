# Step 4.3 — DWC endpoint/FIFO register encoder: vendor trace

Code: `usbgadget_depctl`, `usbgadget_grxfsiz`, `usbgadget_gnptxfsiz`,
`usbgadget_dtxfsiz`, `usbgadget_txfifo`, `usbgadget_data_fifo` in
`sys/src/9/arm/usbgadget_pure.c`; header `usbgadget.h`; host test
`util/arm/test_usbgadget.c`.  Written test-first and committed as
`6dd92df43`; this table is the vendor trace.

`DIEPCTL`/`DOEPCTL` share one layout (`dwc_otg_regs.h:1529-1621`):

| Field | Bits | Rule for this gadget | Vendor citation |
|---|---|---|---|
| `MPS` | 0:10 | data EP: `wMaxPacketSize` (64/512); EP0: 0 = 64 | `dwc_otg_regs.h:1532-1542` |
| `USBAtEp` | 15 | 1 for an active data EP; 0 in the EP0 arm | `dwc_otg_regs.h:1550-1553`; `dwc_otg_pcd.c:561-562` |
| `EPType` | 18:19 | 0 control, 2 bulk, 3 interrupt | `dwc_otg_regs.h:1568-1576` |
| `TxFIFONum` | 22:25 | IN data EP only; OUT/EP0 = 0 | `dwc_otg_regs.h:1585-1590` |
| `SNAK` | 27 | set for the EP0 OUT arm; clear for ready data EPs | `dwc_otg_regs.h:1594-1597` |
| `EPEna` | 31 | 1 to enable | `dwc_otg_regs.h:1617-1619` |

Endpoint rules:

| Step | Value / rule | Vendor citation |
|---|---|---|
| EP0 OUT arm | `DOEPTSIZ0 = SupCnt 3 \| PktCnt 1 \| XferSize 24`; `DOEPCTL0 = EPEnable \| SNAK`; MPS field 0 (=64) | `dwc_otg_pcd_intr.c:734-801`; `dwc_otg_pcd_if.h:49` |
| EP0 max packet | 64 | `dwc_otg_pcd.c:1023`; `dwc_otg_pcd_if.h:49` |
| Data EP class/max | from the endpoint descriptor, type 2/3, max 64/512 | `dwc_otg_pcd.c:1424-1480` |
| TX FIFO assignment | `assign_tx_fifo()` picks the first free mask bit; SCX35 pre-sets `tx_msk = 0x7`, so data FIFOs start at 4 | `dwc_otg_pcd.c:1424-1444`; `dwc_otg_cil.c:1709-1713` |

FIFO plan (device mode, dynamic FIFO):

| Register | Value / arithmetic | Vendor citation |
|---|---|---|
| `GRXFSIZ` | `dev_rx_fifo_size` = `0x320` (800) | `dwc_otg_cil.c:1700-1736`; `dwc_otg_driver.c:167`; `dwc_otg_core_if.h:195` |
| `GNPTXFSIZ` | `(depth << 16) \| start` = `(0x10 << 16) \| 0x320` | `dwc_otg_cil.c:1736-1750`; `dwc_otg_driver.c:168`; `dwc_otg_core_if.h:205` |
| `DTXFSTS[n]` | `(depth << 16) \| start`; depth 768; start = RX + NP TX + sum(previous data FIFOs) | `dwc_otg_cil.c:1750-1790`; `dwc_otg_core_if.h:379` |
| Data FIFO 4 start | 800 + 16 + 3*768 = 3120 | same, with `tx_msk = 0x7` |
| FIFO 1..3 | reserved, not usable for data | `dwc_otg_cil.c:1709-1713` |

The test checks EP0 `0x88000000`, bulk IN `0x81088040`, bulk OUT
`0x88088040`, notify IN `0x810c800a`, `GRXFSIZ=800`, `GNPTXFSIZ=0x00100320`,
`DTXFSTS=(768<<16)|3120`, start 3120, and that FIFO 3 is rejected while 4
is accepted.  It failed first with the encoders absent, then passed.
