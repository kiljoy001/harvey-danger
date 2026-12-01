# goyave DWC OTG device-mode bring-up — vendor table

Status: table and gap list for the read-only probe and the CDC-ACM console.
Every row cites the vendor kernel source in this tree:

- `linux/` = `/home/scott/Repo/harvey/ports/goyave/upstream/linux`
- `vendor-usb/` = `ports/goyave/upstream/vendor-usb`
- `vendor-sc/` = `ports/goyave/upstream/vendor-sc`
- `DTS` = `ports/goyave/upstream/vendor-touch/dts/sprd-scx35_goyave3g_rev04.dts`

The two source corrections found while writing this table are marked
**[fixed]**: the AP clock address for `USB_REF_CFG`, and the PHY-tune field
decode.

## 1. Bases and access

| Item | Physical | Citation |
|---|---|---|
| DWC OTG core | `0x20200000`, 4 KiB | `vendor-sc/mach/__hardware-sc8830.h:55-57` (`SPRD_USB_PHYS`) |
| DWC IRQ | `IRQ_USBD_INT = SCI_IRQ(55)` -> GIC 87 (SPI 55) | `vendor-sc/mach/__irqs-sc8830.h:21,85` |
| AP AHB `EB`/`RST` | `0x20d00000` +0x00/+0x04 | `__hardware-sc8830.h:113-115`; `__regs_ap_ahb.h:30-31` |
| APB register block | `0x71300000`; `USB_PHY_TUNE` +0x08 | `__hardware-sc8830.h:431-433`; `__regs_ap_apb.h:31` |
| AP clock block | `0x71200000`; `USB_REF_CFG` +0x60 | `__hardware-sc8830.h:427-429`; `__regs_ap_clk.h:45` |
| AON APB | `0x402e0000`; `PWR_CTRL` +0x60 | `__hardware-sc8830.h:277-279`; `__regs_aon_apb.h:47` |
| ADI controller | `0x40030000`; `RD_CMD` +0x24, `RD_DATA` +0x28 | `__hardware-sc8830.h:474`; `adi.c:47-53` |
| ANA slave / ANA GLB | `0x40038000` / `0x40038800` | `__hardware-sc8830.h:477-478,545` |
| GPIO | `0x40280000`; 16 lines per group at +0x80 | `__hardware-sc8830.h:254`; `gpio-eic.c:32-50` |
| USB node | `gpios = <a_eic 0>, <d_gpio 72>`; `tune_value = 0x44073135`; `tune_value_host = 0x44073133` | `DTS:566-571` |

The `0xf5......` addresses in the vendor DTS are Linux `SCI_IOMAP`
virtual addresses; `SCI_IOMAP(x) = 0xF5000000 + x` (`__hardware-sc8830.h:27-29`).
The physical windows above are what the arm32 kernel maps.

## 2. Power, clock and reset (vendor order)

`usb_startup()` is `usb_ldo_switch(1)`, then `usb_enable_module(1)`, then
the three resets; `udc_enable()` is just `usb_startup()`
(`vendor-usb/.../usb_hw.c:243-269`).

| # | Action | Register / field | Value / polarity | Delay | Citation |
|---|---|---|---|---|---|
| 1 | `vddusb` on | PMIC `0x40038814` bit 8 = 0 (power-down clear); voltage `0x4003883c` bits 7:0 | 3.3 V -> trim 210 = 0xD2; `regulator_enable()` | 10 ms | `usb_hw.c:69-104,245-246`; `DTS sc2723-regulators.dtsi:306-315` |
| 2 | PHY power on | AON `PWR_CTRL` bit 0 `BIT_USB_PHY_PD` = 0 | 0 = powered | 2 ms (shared) | `usb_hw.c:121-136,247-248`; `__regs_aon_apb.h:280` |
| 3 | USB clock on | AP AHB `EB` bit 4 `BIT_USB_EB` = 1 | 1 = enable | 2 ms | `usb_hw.c:130,248`; `__regs_ap_ahb.h:68`; `__sc8830_clock_tree.h:254-256` |
| 4 | Assert resets | AP AHB `RST` bits 7/6/5 (`PHY`, `UTMI`, `USB` soft reset) = 1 | 1 = asserted | 5 ms | `usb_hw.c:250-251`; `__regs_ap_ahb.h:87-89` |
| 5 | Deassert resets | same bits = 0 | 0 = released | 3 ms | `usb_hw.c:252,262` |
| 6 | PHY tune write | APB `USB_PHY_TUNE` = `0x71300008` | `0x44073135` (device) | none | `usb_hw.c:150-171,222-231`; `__regs_ap_apb.h:31` |

The LDO is `regulator_get(NULL, "vddusb")`; goyave's USB node has only
the two GPIOs, so `ldo_gpio` stays `0xffffffff` and the regulator path is
used (`usb_hw.c:69-104`; `dwc_otg_driver.c:763-794`).  The voltage formula
is `trim = DIV_ROUND_UP(uV - 1200000, 10000)` (`sc2723-regulator_dt.c:223-247`);
3.3 V -> 210.

`clk_usb_ref` is gated by AHB_EB bit 4 and selects `clk_12m`/`clk_24m`
through `USB_REF_CFG` bit 0 (`__sc8830_clock_tree.h:254-256`).  **The
parent is not fixed by the source**; the driver must read `0x71200060`
(gap 4).

`usb_phy_ahb_rst()` re-pulses AHB_RST bit 7 for 3 ms/3 ms when the core
soft reset does not complete (`usb_hw.c:233-240`; caller
`dwc_otg_cil.c:5034`).

## 3. PHY tune

`CONFIG_USB_CORE_IP_293A` + `CONFIG_ARCH_SCX35` reduces PHY init to one
raw 32-bit write (`usb_hw.c:150-172`), value from the DT `tune_value`
(`:157-168`), goyave `0x44073135` (`DTS:569`).  The static default is
`0x44073133` (`usb_hw.c:46-47`); the `usb_phy_tune=` handler substitutes
`0x44073e33` only when the parsed value is zero (`:54-66`).

**Corrected field decode** (`__regs_ap_apb.h:87-97`):

| Field | Bits | `0x44073135` |
|---|---|---|
| `OTGTUNE` | 30:28 | 4 |
| `COMPDISTUNE` | 26:24 | 4 |
| `TXPREEMPPULSETUNE` | 20 | 0 |
| `TXRESTUNE` | 19:18 | **1** |
| `TXHSXVTUNE` | 17:16 | **3** |
| `TXVREFTUNE` | 15:12 | **3** |
| `TXPREEMPAMPTUNE` | 11:10 | 0 |
| `TXRISETUNE` | 9:8 | 1 |
| `TXFSLSTUNE` | 7:4 | 3 |
| `SQRXTUNE` | 2:0 | 5 |

The earlier `usb-console.md` table listed `TXRESTUNE=0`, `TXHSXVTUNE=0`,
`TXVREFTUNE=7`; that is not what `0x44073135` contains.  The pure decoder
`usb_phytune_field()` and the host test now pin the correct values.

The device and host values differ only in `SQRXTUNE` (5 vs 3); host mode
writes `0x44073133` (`usb_hw.c:212-220`).  The vendor writes the tune
twice: `usb_phy_init()` at probe **before** `udc_enable()`
(`dwc_otg_driver.c:700` vs `:817`), then again after the clocks are up
(`dwc_otg_pcd_linux.c:1116-1117`).  A device driver should write it once,
after step 6.

## 4. Core identification, reset and device config

Vendor order is `udc_enable()` -> `dwc_otg_cil_init()` ->
`dwc_otg_core_init()` -> `dwc_otg_core_dev_init()`
(`dwc_otg_driver.c:817-843`).

| # | Step | Register / field | Value / rule | Citation |
|---|---|---|---|---|
| 4.1 | Identify | `GSNPSID` (`0x040`) | `(v & 0xFFFFF000) == 0x4F542000`; comment says `0x45F42XXX` (typo) | `dwc_otg_driver.c:830-843`; `dwc_otg_cil.c:250-255` |
| 4.2 | Core soft reset | `GRSTCTL` bit 31 `AHBIdle` = 1 first; set bit 0 `CSftRst`; poll clear; 1 ms | 100000 x 10 us idle, 10000 x 1 us reset | `dwc_otg_cil.c:5011-5054` |
| 4.3 | PHY select | `GUSBCFG`: `ULPIUtmiSel = 0` (UTMI), `PHYIF = 1` for 16-bit | params default UTMI/16 | `dwc_otg_cil.c:1349-1363`; `dwc_otg_core_if.h:295,311` |
| 4.4 | AHB config | `GAHBCFG`: slave -> `TXFEMPLVL`/`PTXFEMPLVL` half-empty, `DMAEnable=0`; internal DMA -> `HBstLen=INCR4`, `DMAEnable` from params | architecture from `GHWCFG2` | `dwc_otg_cil.c:1381-1434` |
| 4.5 | PHY clock on | `PCGCCTL` = 0 | "restart the PHY clock" | `dwc_otg_cil.c:1662-1663` |
| 4.6 | Device speed | `DCFG.DevSpd` = 0 for HS (1 = HS PHY at FS, 3 = FS PHY); `PerFrInt = 80%` | `init_devspd()` | `dwc_otg_cil.c:1124-1150,1666-1681` |
| 4.7 | FIFOs | `GRXFSIZ = 0x320`; `GNPTXFSIZ = (0x10 << 16) | 0x320`; per-TX `DTXFSTS[n] = 768` (dynamic FIFO); `tx_msk = 0x7` reserves FIFO 1..3 | values from driver params | `dwc_otg_cil.c:1700-1790`; `dwc_otg_driver.c:160-168`; `dwc_otg_core_if.h:195,205,379` |
| 4.8 | Flush | TX FIFO `0x10` (all), RX FIFO, `GRSTCTL.INTknQFlsh` | then wait | `dwc_otg_cil.c:1816-1825` |
| 4.9 | Clear state | `DIEPMSK=DOEPMSK=0`, `DAINT=0xffffffff`, `DAINTMSK=0`; every `DEPCTL=0` (or `EPDis|SNAK`), `DEPTSIZ=0`, `DEPDMA=0`, `DEPINT=0xff` | both directions | `dwc_otg_cil.c:1834-1900` |
| 4.10 | Interrupts | enable device interrupts; `DIEPMSK.TxFiFoUnderRn=1`; 2.94a+ clears `DCTL.SftDiscon` | `snpsid >= 2.94a` | `dwc_otg_cil.c:1908-1978` |
| 4.11 | EP0 OUT arm | `DOEPTSIZ0 = SupCnt 3 | PktCnt 1 | XferSize 24`; `DOEPCTL0 = EPEnable | SNAK` | `maxpacket = 64` | `dwc_otg_pcd_intr.c:734-801`; `dwc_otg_pcd_if.h:49`; `dwc_otg_pcd.c:1023` |
| 4.12 | SET_ADDRESS | write `DCFG.DevAddr = wValue`, then status phase | PCD handles it | `dwc_otg_pcd_intr.c:1714-1732` |

DMA vs slave is **not fixed**: the parameter default is DMA on
(`dwc_otg_core_if.h:103,124`), but the driver follows `GHWCFG2.Architecture`
(0 slave, 2 buffer DMA) (`dwc_otg_cil.c:1381-1434`).  Read it at runtime
(gap 1).

## 5. Enumeration and CDC-ACM descriptors

`usb-console.md` §7 is the descriptor/setup contract (VID `0x0525`, PID
`0xa4a7`, IAD + CDC ACM control/data interfaces, notify 10 bytes, bulk
64/512).  Setup ownership: composite handles GET_DESCRIPTOR /
SET_CONFIGURATION, PCD handles SET_ADDRESS/GET_STATUS/CLEAR_FEATURE, f_acm
handles SET/GET_LINE_CODING and SET_CONTROL_LINE_STATE
(`serial.c`, `composite.c`, `f_acm.c`, `dwc_otg_pcd_intr.c`).  Endpoint
numbers must be fixed by us; the vendor uses `usb_ep_autoconfig()`
(`f_acm.c:671-685`).

## 6. MUIC and VBUS (console needs this, separate block)

`usb-console.md` §4-5 has the SM5504 table.  For the device console the
vendor's switch answer is: **do not write the switch matrix for SDP**;
rely on `CONTROL` (`0x02`) bits 6/2 being set and `MANUAL_SW1=0`
(`sm5504.c:839-858`).  The switch-matrix semantics are a gap
(`usb-console.md` gap 2).  VBUS is A-EIC pin 0, polled at first (`DTS:566-571`;
`usb_hw.c:306-327`).

## 7. Gaps

1. `GHWCFG1..4` on this part: architecture (slave vs DMA), FIFO depth,
   IN/OUT EP counts, dedicated FIFO, HS PHY.  Read at runtime.
2. SM5504 switch matrix: which `MANUAL_SW1/2` bits connect D+/D- to the AP.
3. MUIC state left by the bootloader.
4. `clk_usb_ref` parent (12 vs 24 MHz): read `USB_REF_CFG` bit 0.
5. `bMaxPower` / `CONFIG_USB_GADGET_VBUS_DRAW`; no `.config` in the export.
6. VBUS-change IRQ: analog EIC chain (`IRQ_ANA_INT` -> `IRQ_ANA_EIC_INT`),
   poll only for now.
7. ID polarity is inferred from the vendor handler ("ID low = host").
8. Endpoint addresses: ours to choose and document.
9. Whether `vddusb` alone powers the PHY; `gpio_boost` is invalid on
   goyave and `charge_pump_set()` is compiled out under `DWC_DEVICE_ONLY`.
10. No USB firmware/stock-kernel RE file exists in the tree; the Odin ID
    and the bootloader's own check are external observations.

## 8. Probe corrections

**[fixed]** `USB_REF_CFG` is at AP clock base + 0x60 = `0x71200060`, not
`0x71300060` (APB register block).  `usb_refcfg_addr()` now returns it and
`test_usbprobe.c` pins both goyave and virt values.

**[fixed]** the PHY-tune field decoder now matches `__regs_ap_apb.h:87-97`
and the host test checks all ten fields against `0x44073135`.
