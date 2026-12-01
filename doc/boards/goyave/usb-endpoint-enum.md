# USB endpoints, FIFO, CDC-ACM descriptors and enumeration — vendor table

Status: table first; the pure host-tested sequence follows.  No hardware
writes.  This is the stage after the core-init table
(`usb-core-init.md`): activate the data endpoints, program their FIFOs
and drive Default -> Addressed -> Configured.

Vendor sources:

- `vendor-usb/` = `ports/goyave/upstream/vendor-usb`
- `vendor-sc/` = `ports/goyave/upstream/vendor-sc`
- `usb-console.md` §7 is the descriptor contract; `usbgadget_config_desc`
  already implements it.

## 1. Fixed endpoint map

The vendor leaves endpoint numbers to `usb_ep_autoconfig()`
(`f_acm.c:671-685`); we fix them, consistently with the descriptors.

| Endpoint | Address | Type | Max packet | Interval | Vendor |
|---|---|---|---|---|---|
| Notify | `0x81` (EP1 IN) | interrupt | 10 | 32 FS / 4 HS | `f_acm.c:92-93,166-173,204-211` |
| Bulk IN | `0x82` (EP2 IN) | bulk | 64 FS / 512 HS | 0 | `f_acm.c:175-181,213-219` |
| Bulk OUT | `0x02` (EP2 OUT) | bulk | 64 FS / 512 HS | 0 | `f_acm.c:182-188,220-226` |

## 2. FIFO assignment

| Item | Value / rule | Vendor citation |
|---|---|---|
| Reserved TX FIFOs | `tx_msk = 0x7` (FIFO 1..3 reserved) | `dwc_otg_cil.c:1709-1713` |
| Assignment | `assign_tx_fifo()` returns the first free mask bit, so the first data EP gets FIFO 4 and the next FIFO 5 | `dwc_otg_pcd.c:1424-1444` |
| Depth | `dev_tx_fifo_size = 768` | `dwc_otg_driver.c:160-168`; `dwc_otg_core_if.h:379` |
| Register layout | `DTXFIZ[n] = (depth << 16) \| start`, at `0x104 + (n-1)*4` | `dwc_otg_regs.h:146-150`; `dwc_otg_cil.c:1750-1790` |
| FIFO 4 | start `0x320 + 0x10 + 3*768 = 3120`, depth 768 -> `0x03000c30` | same |
| FIFO 5 | start `3120 + 768 = 3888`, depth 768 -> `0x03000f30` | same |
| RX / NP TX | `GRXFSIZ = 0x320`, `GNPTXFSIZ = (0x10 << 16) \| 0x320` (core-init) | `dwc_otg_cil.c:1700-1750` |

## 3. Endpoint activation

`dwc_otg_pcd_ep_enable()` reads the endpoint descriptor, sets
`maxpacket`/`type`, assigns the TX FIFO for IN endpoints and calls
`dwc_otg_ep_activate()` (`dwc_otg_pcd.c:1482-1608`).

`dwc_otg_ep_activate()` reads DEPCTL; if `USBActiveEndpoint` is clear it
sets `MPS`, `EPType`, `TxFIFONum` (IN), `SetD0PID = 1`, `USBActiveEndpoint
= 1`, and writes the register (`dwc_otg_cil.c:3268-3292`).  It does **not**
set `EPEna`; the request path enables the endpoint per transfer.

DEPCTL bits (`dwc_otg_regs.h:1529-1621`): `MPS` 0:10, `USBActEp` 15,
`EPType` 18:19, `TxFIFONum` 22:25, `SetD0PID` 28, `EPEna` 31.

| Endpoint | DEPCTL value (FS) | DEPCTL value (HS) | Fields |
|---|---|---|---|
| Notify EP1 IN | `0x114c800a` | same | mps 10, type 3, fifo 5, setd0pid, usbactep |
| Bulk IN EP2 | `0x11088040` | `0x11088200` | mps 64/512, type 2, fifo 4, setd0pid, usbactep |
| Bulk OUT EP2 | `0x10088040` | `0x10088200` | mps 64/512, type 2, fifo 0, setd0pid, usbactep |

## 4. Enumeration states

| State | Entered by | Address / config | Requests accepted | Vendor |
|---|---|---|---|---|
| Default | reset | 0 / 0 | GET_DESCRIPTOR, SET_ADDRESS | `composite_setup` `composite.c:1287-1344`; `do_set_address` `dwc_otg_pcd_intr.c:1714-1732` |
| Addressed | SET_ADDRESS | `DCFG.DevAddr = wValue` / 0 | GET_DESCRIPTOR, GET_CONFIGURATION, SET_CONFIGURATION | same; `composite.c:1347-1356` |
| Configured | SET_CONFIGURATION(2) | address / 2 | data endpoints enabled; CDC class requests (line coding, control line) | `set_config` `composite.c:629-723`; `f_acm.c:340-407` |

The setup machine (`usbgadget_setup`) already records `address` and
`configured`.  Endpoint/FIFO programming is valid only in Configured; the
pure sequence returns an error before that.

## 5. Descriptors

Already host-tested by `usbgadget_device_desc` / `usbgadget_config_desc`
(device 18 bytes, config 75 bytes, IAD, CDC header/call/ACM/union,
notify 10, bulk 64/512).  Vendor sources: `serial.c:66-81`,
`f_acm.c:97-242`, `composite.c:1287-1356`.  This table does not repeat
them.

## 6. Gaps

1. `GHWCFG1..4`: EP counts, dedicated FIFO, actual `dev_tx_fifo_size` and
   DMA/slave are runtime.  The table uses the vendor 768 depth and
   `tx_msk 0x7`; the probe photo is still pending.
2. Endpoint numbers are our fixed choice (vendor autoconfig).
3. HALT/clear-feature and the notify endpoint's serial-state packets are
   not part of this stage.
