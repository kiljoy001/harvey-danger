# USB EP0 setup/data handler — vendor sequence table

Status: table first; the pure handler and the `ARM32USBNUM` wiring
follow.  No hardware run.

| Step | Vendor | Our pure handler |
|---|---|---|
| Setup packet | two DWORDs from DFIFO0 (`dwc_otg_cil.c:3168-3184`) | 8 bytes parsed into `UsbSetup` (type/request/value/index/length) |
| Dispatch | `composite_setup` `composite.c:1287-1356`; `acm_setup` `f_acm.c:340-407` | `usbgadget_setup` (descriptors, SET_ADDRESS, SET_CONFIGURATION, line coding, stall) |
| Data IN | `dwc_otg_ep0_start_transfer` `dwc_otg_cil.c:4026-4220`: xfersize/pktcnt, `DIEPCTL0` epena/cnak; EP0 maxpacket 64 (`dwc_otg_pcd_if.h:49`) | `usbep0_in`: 64-byte chunks until `wLength`/data end |
| Data OUT | `dwc_otg_pcd_intr.c` EP0 OUT; `do_setup_out_status_phase` `:1378-1400` | `usbep0_out`: accumulate `wLength`, then run the class request |
| Status IN (OUT request) | `do_setup_in_status_phase` `dwc_otg_pcd_intr.c:1345-1375` (ZLP) | `usbep0_in` returns 0, state Idle |
| Status OUT (IN request) | `do_setup_out_status_phase` `:1378-1400` (host ZLP) | `usbep0_out` expects 0, state Idle |
| SET_ADDRESS | `do_set_address` `dwc_otg_pcd_intr.c:1714-1732` (`DCFG.DevAddr` after status) | pending; `usbenum_setup_ops` applies DCFG clear/set after status |
| SET_CONFIGURATION | `set_config` `composite.c:629-723` | pending; `usbenum_config_ops` FIFO/DEPCTL after status |
| Stall | `ep0_do_stall` `dwc_otg_pcd_intr.c:1272-1330` | state Stall on any rejected request |
| EP0 arm/reset | `ep0_out_start` `:734-801`; `DCTL.SftDiscon` `dwc_otg_cil.c:1967-1978` | `usbenum_connect_seq` |

The pure state machine owns the packet/status phases and the deferred
SET_ADDRESS/SET_CONFIGURATION register ops; the DFIFO/IRQ transport is
the next hardware step (the connect image's self-test runs the handler
in software).
