# USB gadget bring-up wiring — vendor sequence table

Status: table first; the pure power/stage sequences and the
`ARM32USBGADGET` driver follow.  No hardware run; the probe photo is
still pending.

This composes the two existing tables:

- `usb-core-init.md` rows 1-11 (reset, GUSBCFG, GAHBCFG, DCFG, FIFO,
  flush, EP clear, interrupts, EP0).
- `usb-endpoint-enum.md` (FIFO 4/5, DEPCTL notify/bulk, states).

## 1. Power, clock, reset, PHY tune (vendor `usb_hw.c`)

Vendor order is `usb_startup()`: LDO on, 10 ms; module/clock on, 2 ms;
three resets asserted 5 ms, released 3 ms; PHY tune
(`usb_hw.c:243-263`, `:265-269`).

| # | Action | Register | Value / bit | Delay | Vendor |
|---|---|---|---|---|---|
| 0 | ADI clock on (ANA reads use the ADI command) | AON `APB_EB0` `0x402e0000` | bit 16 = 1 | 10 us | `adi.c:351`; `__regs_aon_apb.h:88` |
| 1 | `vddusb` power-down clear | ANA `0x40038814` | bit 8 = 0 | none | `usb_hw.c:69-104,245`; DTS `sc2723-regulators.dtsi:306-315` |
| 2 | `vddusb` voltage | ANA `0x4003883c` | bits 7:0 = `0xD2` (3.3 V, trim 210) | none | same; `sc2723-regulator_dt.c:223-247` |
| 3 | LDO settle | — | — | 10 ms | `usb_hw.c:245-246` |
| 4 | PHY power on | AON `PWR_CTRL` `0x402e0060` | bit 0 `BIT_USB_PHY_PD` = 0 | none | `usb_hw.c:121-136,247-248`; `__regs_aon_apb.h:280` |
| 5 | USB clock | AP AHB `EB` `0x20d00000` | bit 4 `BIT_USB_EB` = 1 | none | `usb_hw.c:130,248`; `__regs_ap_ahb.h:68` |
| 6 | Clock settle | — | — | 2 ms | `usb_hw.c:248` |
| 7 | Assert resets | AP AHB `RST` `0x20d00004` | bits 7/6/5 set | 5 ms | `usb_hw.c:250-251`; `__regs_ap_ahb.h:87-89` |
| 8 | Release resets | AP AHB `RST` | bits 7/6/5 clear | 3 ms | `usb_hw.c:252,262` |
| 9 | PHY tune | APB `0x71300008` | `0x44073135` | none | `usb_hw.c:150-172`; DTS `:569`; `__regs_ap_apb.h:31` |

The read-only probe split the 2 ms between PWR_CTRL and AHB_EB; the
gadget follows the vendor order (both writes, then 2 ms).

## 2. Stage order

| Stage | What runs | Vendor | Note |
|---|---|---|---|
| 1 | Power/clock/reset/PHY tune (table 1) | `usb_hw.c:243-263` | before any core access |
| 2 | Core init `usbinit_seq` rows 1-11 | `dwc_otg_cil.c:1235-1265,1646-1978` | GSNPSID check, reset, FIFO, EP0 |
| 3 | No-connect: `DCTL.SftDiscon = 1` | `dwc_otg_cil.c:1967-1978`; plan §13.3 step 2 | vendor clears it at the end; the diagnostic sets it back |
| 4 | SET_CONFIGURATION (self-test): FIFO 4/5 + DEPCTL | `dwc_otg_pcd_ep_enable` `dwc_otg_pcd.c:1482-1608`; `dwc_otg_ep_activate` `dwc_otg_cil.c:3268-3292` | pretend Configured, no host traffic |
| 5 | Stop | — | leave the bus disconnected |

The endpoint values are exactly `usb-endpoint-enum.md`: notify
`0x114c800a`, bulk IN `0x11088040` / HS `0x11088200`, bulk OUT
`0x10088040` / HS `0x10088200`, FIFO 4 `0x03000c30`, FIFO 5 `0x03000f30`.

## 3. Runtime gaps (unchanged)

- `GHWCFG2` architecture: the self-test uses the vendor-supported slave
  path until the probe reports the value.
- `GHWCFG` EP counts: the fixed gadget needs EP1/EP2, so the sequence
  uses `nin = nout = 2`; the probe photo will confirm the core has at
  least that.
- `dev_tx_fifo_size` 768 and FIFO 4/5 come from the vendor defaults; the
  probe GHWCFG3/4 will confirm the depth.

## 4. Build flag

`ARM32USBGADGET=1` compiles the goyave bring-up self-test.  It runs after
the read-only probe (if that is also built), powers/resets the core, runs
the core-init and the fake SET_CONFIGURATION, and leaves `SftDiscon = 1`
so nothing appears on the host.  Default off; no flash without the
probe result.
