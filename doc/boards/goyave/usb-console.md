# goyave USB console (CDC-ACM on the SC8830 DWC OTG)

Status: plan only.  No driver code, nothing written to the tablet.  This
document is the step-1 deliverable of the USB serial-gadget console, run in
parallel with the touch work; touch results take priority when they arrive.

Goal: a plain USB cable from the tablet to pop-os gives `/dev/ttyACM0` with
the live kernel console, later an rc shell (and later still 9P over USB).
The tablet has no exposed UART, so this is the only console that does not
need the screen or the keypad.

Every register access below cites the vendor source it comes from.  The
exported trees are git-ignored copies:

- `vendor-usb/` = `ports/goyave/upstream/vendor-usb/drivers/...`
- `vendor-sc/`  = `ports/goyave/upstream/vendor-sc/...`
- `DTS`         = `ports/goyave/upstream/vendor-touch/dts/sprd-scx35_goyave3g_rev04.dts`

Where the sources do not settle a value it is listed in the gaps section
instead of being chosen silently.

## 1. Hardware map

| Item | Value | Citation |
| --- | --- | --- |
| OTG controller | `0x20200000`, 4 KiB | `vendor-sc/mach/__hardware-sc8830.h:55-57` (`SPRD_USB_PHYS`, `SPRD_USB_SIZE`) |
| Controller platform resource | mem `SPRD_USB_BASE`..`+SIZE-1`, IRQ `IRQ_USBD_INT` | `vendor-sc/devices-sc8830.c:364-375` |
| IRQ | `IRQ_USBD_INT = SCI_IRQ(55)`, `IRQ_GIC_START = 32` -> GIC ID 87 (SPI 55) | `vendor-sc/mach/__irqs-sc8830.h:21,85` |
| MMU mapping | inside the 1 MiB Device section loop `0x20000000..0x22000000` | `sys/src/9/arm/mmu.c:82-83` |
| AP AHB global | `0x20D00000` (`SPRD_AHB_PHYS`), `AHB_EB` +0x00, `AHB_RST` +0x04 | `vendor-sc/mach/__hardware-sc8830.h:113-115`; `vendor-sc/mach/chip_x35/__regs_ap_ahb.h:30-31` |
| APB register block | `0x71300000` (`SPRD_APBREG_PHYS`), `USB_PHY_TUNE` +0x08 | `vendor-sc/mach/__hardware-sc8830.h:431-433`; `vendor-sc/mach/chip_x35/__regs_ap_apb.h:31` |
| AON APB | `0x402E0000`, `PWR_CTRL` +0x60 | `vendor-sc/mach/__hardware-sc8830.h:277-279`; `vendor-sc/mach/chip_x35/__regs_aon_apb.h:47` |
| AP clock block | `0x71200000`, `USB_REF_CFG` +0x60 | `vendor-sc/mach/__hardware-sc8830.h:425-427`; `vendor-sc/mach/chip_x35/__regs_ap_clk.h:45` |
| ANA/PMIC block | `0x40038000` + offsets (`0x40038814`, `0x4003883c`) | `vendor-sc/mach/__hardware-sc8830.h:477-478`; `DTS` regulators |
| MUIC (SM5504) | I2C address `0x14`, IRQ `d_gpio 149` | `DTS:148-153` |
| MUIC bus | bit-banged `i2c-gpio`: SDA `d_gpio 150`, SCL `d_gpio 151`, 10 us delay | `DTS:140-147` |
| VBUS / charger detect | A-EIC pin 0 (`EIC_CHARGER_DETECT`), `a_eic_gpio 0` | `vendor-sc/mach/__board-goyave3g.h:53`; `DTS:566-571` |
| OTG ID | `d_gpio 72` (`USB_OTG_CABLE_DETECT`), `d_gpio_gpio 72` | `vendor-sc/mach/__board-goyave3g.h:51`; `DTS:566-571` |
| USB LDO | `vddusb`, PD `0x40038814` bit 8, voltage `0x4003883c` bits 7:0 | `DTS` `sc2723-regulators.dtsi:306-315` |

The two `gpios` entries in the DTS are consumed in order as
`gpio_chgdet` then `gpio_otgdet` (`vendor-usb/.../dwc_otg_driver.c:763-773`),
and `gpio_chgdet` is what `usb_alloc_vbus_irq()` is called with
(`vendor-usb/.../dwc_otg_pcd_linux.c:1439`).

## 2. Power, clock and reset sequence

Vendor order (`vendor-usb/drivers/usb/gadget/dwc_otg/usb_hw.c:243-263`,
`udc_enable()` at `:265-269`):

| # | Action | Delay | Citation |
| --- | --- | --- | --- |
| 1 | `vddusb` on: clear PD bit 8 of `0x40038814` | 10 ms | `usb_hw.c:245-246`; `DTS` `sc2723-regulators.dtsi:308`; `vendor-sc/sc2723-regulator_dt.c:137-156` (turn-on = clear PD bit) |
| 2 | PHY power on: clear `AON_APB_PWR_CTRL` bit 0 `BIT_USB_PHY_PD` | 2 ms | `usb_hw.c:129,247-248`; `vendor-sc/mach/chip_x35/__regs_aon_apb.h:47,280` |
| 3 | USB clock on: set `AP_AHB_EB` bit 4 `BIT_USB_EB` | 2 ms (shared with step 2) | `usb_hw.c:130,248`; `__regs_ap_ahb.h:30,68`; `vendor-sc/mach/__sc8830_clock_tree.h:254-256` (`clk_usb_ref`) |
| 4 | assert `AP_AHB_RST` bits 5,6,7 (`USB_SOFT_RST`, `USB_UTMI_SOFT_RST`, `USB_PHY_SOFT_RST`) | 5 ms | `usb_hw.c:250-251`; `__regs_ap_ahb.h:87-89` |
| 5 | deassert the same three bits | 3 ms | `usb_hw.c:252,262` |
| 6 | PHY tune write, see section 3 | none | `usb_hw.c:222-231` |

Notes:

- The LDO is `regulator_get("vddusb")` when no `ldo_gpio` is given
  (`usb_hw.c:69-104`); goyave's `usb` node has only two `gpios`, so
  `ldo_gpio` stays `0xffffffff` (`dwc_otg_driver.c:766-773,788-794`) and the
  regulator path is the one in use.
- Voltage: `trim = DIV_ROUND_UP(uV - 1200000, 10000)`
  (`sc2723-regulator_dt.c:223-247`); the DTS default is 3.3 V
  (`sc2723-regulators.dtsi:310`), i.e. trim 210 = 0xD2 into
  `0x4003883c[7:0]`.  Same formula as the vddsim2 rail used by the touch
  diagnostic.
- `clk_usb_ref` is gated by `AHB_EB` bit 4 and sourced from `clk_12m` or
  `clk_24m` through `USB_REF_CFG` bit 0
  (`__sc8830_clock_tree.h:254-256`).  Neither the vendor source nor the DTS
  says which parent the bootloader selects; the driver must read
  `0x71200060` rather than assume (gap 4).
- `usb_phy_ahb_rst()` re-pulses `AHB_RST` bit 7 for 3 ms/3 ms and is called
  when the core soft reset does not complete
  (`usb_hw.c:233-240`; caller `vendor-usb/.../dwc_otg_cil.c:5034`).

The vendor writes the tune value twice: once in probe, *before* `udc_enable()`
(`dwc_otg_driver.c:700` vs `:817`), and once after the clocks are up
(`dwc_otg_pcd_linux.c:1116-1117`).  Harvey should write it once, after step 5.

## 3. PHY tuning

`CONFIG_USB_CORE_IP_293A` + `CONFIG_ARCH_SCX35` reduces PHY init to one
register write (`usb_hw.c:152-172`):

- value from DT `tune_value` (`usb_hw.c:157-168`), goyave `0x44073135`
  (`DTS:569`); the static default is `0x44073133` (`usb_hw.c:46-47`) and the
  `usb_phy_tune=` cmdline handler substitutes `0x44073e33` only if the parsed
  value is zero (`usb_hw.c:54-66`)
- written to `AP_APB_USB_PHY_TUNE` = `0x71300008`
  (`__regs_ap_apb.h:31`), by a raw 32-bit store (`usb_hw.c:170`)

Field decode (`vendor-sc/mach/chip_x35/__regs_ap_apb.h:86-97`):

| Field | Bits | 0x44073135 |
| --- | --- | --- |
| `OTGTUNE` | 30:28 | 4 |
| `COMPDISTUNE` | 26:24 | 4 |
| `TXPREEMPPULSETUNE` | 20 | 0 |
| `TXRESTUNE` | 19:18 | 0 |
| `TXHSXVTUNE` | 17:16 | 0 |
| `TXVREFTUNE` | 15:12 | 7 |
| `TXPREEMPAMPTUNE` | 11:10 | 0 |
| `TXRISETUNE` | 9:8 | 1 |
| `TXFSLSTUNE` | 7:4 | 3 |
| `SQRXTUNE` | 2:0 | 5 |

The device value differs from the host value (`tune_value_host = 0x44073133`,
`DTS:570`) only in `SQRXTUNE` (5 vs 3).  The vendor's `usb_phy_tune_host()`
writes the host value when the port goes host
(`usb_hw.c:212-220`) and `usb_phy_tune_dev()` the device value
(`usb_hw.c:222-231`).

The non-293A path programs `USB_PHY_CTRL` bits instead
(`usb_hw.c:173-210`); it is listed only to show that the register layout
differs between IP variants, and is not used here.

## 4. SM5504 MUIC

The MUIC is what decides whether D+/D- reach the SoC, the modem, or the
charger.  Without it nothing enumerates.

Bus and address:

- `sm5504@14` on `i2c_gpio@2`, a **bit-banged** bus: SDA `d_gpio 150`,
  SCL `d_gpio 151`, `i2c-gpio,delay-us = <10>` (~100 kHz)
  (`DTS:140-153`).  It is not on any of the SC8830 I2C controllers.
- IRQ `d_gpio 149`, `interrupt-parent = d_gpio_gpio` (`DTS:151-152`), and
  the driver configures the pin as `IRQF_TRIGGER_LOW`
  (`vendor-usb/drivers/mfd/sm5504.c:47`).

Registers used by the vendor driver (`sm5504.c:50-70`):

| Name | Addr | Vendor use |
| --- | --- | --- |
| `CHIP_ID` | `0x01` | probe check, `(id & 7) == 1` (`sm5504.c:1317-1327`) |
| `CONTROL` | `0x02` | reset default `0xE5`; bit 0 = INT enable; bit 2 = USBCHDEN; bit 6 = AutoConfig (`sm5504.c:1326-1329,1380-1386,816-834`) |
| `INT_FLAG1/2` | `0x03/0x04` | dummy read before init (`sm5504.c:1379`); status source |
| `INTERRUPT_MASK1/2` | `0x05/0x06` | `0x20` / `0x24` (`sm5504.c:1401-1404`) |
| `ADC` | `0x07` | cable type by ID ADC (`sm5504.c:457`) |
| `DEVICE1` | `0x0A` | type bits: OTG `0x01`, SDP `0x04`, UART `0x08`, CDP `0x20`, DCP `0x40` (`sm5504.c:66-70,120-146`) |
| `MANUAL_SW1/2` | `0x13/0x14` | switch matrix (`sm5504.c:751-758,806-836`) |
| `RESET` | `0x1B` | not used; the driver writes defaults instead (`sm5504.c:1325-1329`) |
| `CHG_TYPE` | `0x24` | charger type (`sm5504.c:62`) |
| `0x20` | `0x20` | written `0x06` (`sm5504.c:1405`) |

Reset/default state the vendor establishes at probe (`sm5504.c:1317-1329`):

1. read `CHIP_ID` (`0x01`), require `(v & 0x07) == 0x01`
2. write `CONTROL` (`0x02`) = `0xE5`
3. write `MANUAL_SW2` (`0x14`) = `0x01`

The comment is explicit that this is "write default value instead of sending
reset command" (`sm5504.c:1325-1326`).

Then, deferred work (`sm5504.c:1352-1391`):

4. dummy read `INT_FLAG1`
5. clear `CONTROL` bits `0x60`, 1 ms, set `CONTROL` bits `0x60`
6. clear `CONTROL` bit 0 to enable the interrupt
7. `sm5504_irq_work()` to read the current cable state
8. `init_regs()`: `INTERRUPT_MASK1 = 0x20`, `INTERRUPT_MASK2 = 0x24`,
   `reg 0x20 = 0x06` (`sm5504.c:1392-1407`)

Switch behaviour:

| Cable | Driver action | Citation |
| --- | --- | --- |
| USB SDP (device) | **no switch write**; only `usb_callback(1)` | `sm5504.c:839-858` |
| OTG (host) | `MANUAL_SW1 = 0x24`, clear `CONTROL` bits 2 and 6 | `sm5504.c:803-818` |
| OTG detach | `MANUAL_SW1 = 0`, set `CONTROL` bits 2 and 6 | `sm5504.c:820-835` |
| DCP (charger) | `MANUAL_SW1 = 0x04`, `MANUAL_SW2 = 0x01`, clear `CONTROL` bit 2 (board-specific `CONFIG_MACH_GRANDNEOVE3G`) | `sm5504.c:747-761` |
| UART | only when rustproof forces the path: `MANUAL_SW1 = 0`, clear `CONTROL` bit 2 | `sm5504.c:865-900` |

So the vendor's answer for "route USB to the SoC" is: **do nothing to the
switch matrix**.  It relies on `CONTROL` bits 6 (AutoConfig) and 2 (USBCHDEN)
being set, which the reset default `0xE5` does, plus `MANUAL_SW1 = 0`.  The
source never names the bit that selects the AP path, only the bits that
disable autoconfig for host/charger modes.  That is a real gap (gap 2), and
the first diagnostic must read back `CHIP_ID`, `CONTROL`, `MANUAL_SW1/2`,
`DEVICE1`, `ADC` before writing anything, to see what the bootloader left.

## 5. VBUS / session detect and charger type

| Signal | Meaning in the vendor code | Citation |
| --- | --- | --- |
| `gpio_chgdet` = A-EIC pin 0 | level high = VBUS present (`usb_get_vbus_state()` returns `!!value`) | `usb_hw.c:306-311`; `dwc_otg_pcd_linux.c:1299-1308` |
| same pin, IRQ | armed `IRQ_TYPE_LEVEL_HIGH` for plug-in, then flipped to `LEVEL_LOW` for plug-out | `usb_hw.c:314-327`; `dwc_otg_pcd_linux.c:1301-1306` |
| `gpio_otgdet` = D-GPIO 72 | `usb_get_id_state() == 0` means host mode, so ID **high = device** | `usb_hw.c:383-403`; `dwc_otg_pcd_linux.c:1283-1286` |
| ID IRQ | `IRQ_TYPE_LEVEL_LOW` for cable plug-in, `LEVEL_HIGH` for plug-out | `usb_hw.c:405-417` |
| MUIC `DEVICE1` (`0x0A`) | cable classification: OTG/SDP/UART/CDP/DCP | `sm5504.c:66-70,120-146` |
| MUIC `ADC` (`0x07`) | ID-ADC cable type: `0x16` UART, `0x1f` USB (no ID), `0x00` OTG with `DEVICE1` bit 0 | `vendor-usb/include/linux/mfd/sm5504.h:24-31`; `sm5504.c:457` |
| Charger vs PC | `cable2pc_detect_works()`: if not a USB cable, shut the UDC down; "cable is ac adapter" | `dwc_otg_pcd_linux.c:1347-1375` |

The vendor's `cable_is_usb()` is not a MUIC query at all: it returns
`pcd->ep0state != EP0_DISCONNECT` (`dwc_otg_pcd_linux.c:1227-1233`), i.e.
"did we get far enough through enumeration".

On this board the charger-detect pin is on the **analog** die: `A-EIC` at
`SPRD_ADISLAVE_PHYS + 0x100` = `0x40038100`
(`vendor-sc/mach/__hardware-sc8830.h:477-478,534`), enabled by
`AON_APB_EB0` bits 3/14 plus ADI `ANA_REG_GLB_ARM_MODULE_EN`
`BIT_ANA_EIC_EN` (`vendor-sc/gpio-eic.c:650-660`).  The A-EIC interrupt is
`IRQ_ANA_EIC_INT = SCI_EXT_IRQ(5)` (`vendor-sc/mach/__irqs-sc8830.h:186`),
which reaches the GIC through the analog INTC on `IRQ_ANA_INT`
(`SCI_IRQ(38)`, `__irqs-sc8830.h:68`, `SCI_IRQ(x) = 32 + x`,
`:21-28`).  Routing that chain is more work than the console is worth at
first, so step 1 should **poll** the pin.

## 6. DWC OTG device initialisation

Register offsets (`vendor-usb/.../dwc_otg_regs.h:71-135,1078-1160,1465-1520`;
`dwc_otg_cil.h:838,842-843`):

```
GOTGCTL 0x000  GAHBCFG 0x008  GUSBCFG 0x00c  GRSTCTL 0x010
GINTSTS 0x014  GINTMSK 0x018  GRXFSIZ 0x024  GNPTXFSIZ 0x028
GSNPSID 0x040  GHWCFG1 0x044  GHWCFG2 0x048  GHWCFG3 0x04c  GHWCFG4 0x050
DCFG 0x800  DCTL 0x804  DSTS 0x808
DIEPMSK 0x810  DOEPMSK 0x814  DAINT 0x818  DAINTMSK 0x81c
DIEPCTL 0x900+0x20n  DOEPCTL 0xb00+0x20n
PCGCCTL 0xe00   DFIFO 0x1000+0x1000n
```

Vendor sequence, in order:

1. **Identify the core.** `GSNPSID` must match `0x4F542xxx`
   (`dwc_otg_driver.c:830-835`).
2. **Soft reset.** Wait for `GRSTCTL.AHBIdle` (bit 31), set `CSftRst`
   (bit 0), poll it clear, then wait 1 ms (`dwc_otg_cil.c:5011-5050`).  If
   it hangs, pulse `AHB_RST` bit 7 and retry (`:5034`).
3. **PHY select.** `GUSBCFG.ULPIUtmiSel = 0` (UTMI) and
   `PHYIF = 1` for a 16-bit UTMI (`dwc_otg_cil.c:1349-1360`); the parameters
   default to `DWC_PHY_TYPE_PARAM_UTMI` and width 16
   (`dwc_otg_core_if.h:295,311`).  A soft reset follows the PHY select
   (`dwc_otg_cil.c:1361-1363`).
4. **AHB config.** `GAHBCFG`: internal DMA uses `INCR4`
   (`dwc_otg_cil.c:1408-1415`), `DMAEnable` from the architecture, global
   interrupt left off until handlers exist (`dwc_otg_driver.c:855-858`).
5. **Device config.** `PCGCCTL = 0` ("restart the PHY clock",
   `dwc_otg_cil.c:1662-1663`); `DCFG.DevSpd = 0` for high speed
   (`dwc_otg_cil.c:1124-1150,1666-1681`); `DCFG.PerFrInt = 0` (80%,
   `:1667-1668`).
6. **FIFOs** (dynamic FIFO enabled, `dwc_otg_core_if.h:175`):
   `GRXFSIZ = 0x320` and `GNPTXFSIZ = (0x10 << 16) | 0x320`
   (`dwc_otg_cil.c:1700-1736`; values from
   `dwc_otg_driver.c:167-168`, overriding the 1064/1024 defaults at
   `dwc_otg_core_if.h:195,205`).  If dedicated TX FIFOs are on, each
   `DTXFSTS[n]` is programmed from `dev_tx_fifo_size[n]`, default 768
   (`dwc_otg_core_if.h:379`), and SCX35 reserves TX FIFO numbers 1..3
   because "first 3 txfifos are 0x40 in shark, too small"
   (`dwc_otg_cil.c:1709-1713`).
7. **Flush.** TX FIFO `0x10` (all), RX FIFO, and `GRSTCTL.INTknQFlsh`
   (`dwc_otg_cil.c:1816-1825`).
8. **Clear state.** `DIEPMSK = DOEPMSK = 0`, `DAINT = 0xffffffff`,
   `DAINTMSK = 0`, then for every EP `DEPCTL = 0` (or `EPDis|SNAK` if
   enabled), `DEPTSIZ = 0`, `DEPDMA = 0`, `DEPINT = 0xff`
   (`dwc_otg_cil.c:1834-1900`).
9. **Enable device interrupts**, then `DIEPMSK.TxFiFoUnderRn = 1`
   (`dwc_otg_cil.c:1908-1930`); 2.94a and later also clears
   `DCTL.SftDiscon` here (`:1969-1978`).
10. **EP0 OUT arm** for setup packets: `DOEPTSIZ0 = SupCnt 3 | PktCnt 1 |
    XferSize 24`, `DOEPCTL0 = EPEnable | SNAK`
    (`dwc_otg_pcd_intr.c:734-801`).  EP0 max packet is 64
    (`dwc_otg_pcd_if.h:49`, set at `dwc_otg_pcd.c:1023-1025`).
11. **Data EPs** are enabled at `SET_CONFIGURATION` from the endpoint
    descriptors, with the FIFO number assigned from a mask
    (`dwc_otg_pcd.c:1424-1480,1550-1580`).

DMA vs slave mode: the parameter default is DMA on
(`dwc_otg_core_if.h:103`, `dma_burst_size` 32 at `:124`), but the actual
mode comes from `GHWCFG2.Architecture`: `0` forces slave mode, `2` uses
buffer DMA with INCR4 (`dwc_otg_cil.c:1381-1434`).  The vendor prints
"Using Slave mode" or "Using Buffer DMA" at that point.  Which architecture
this SC8830 has is **not** in the sources (gap 1), so the driver must read
`GHWCFG2` and follow the vendor's own branch.  Slave mode is fully supported
by the vendor driver (`dwc_otg_cil.c:1384-1391`), so starting there is a
supported path, not an invention.

Vendor quirk worth knowing: `dwc_otg_cil_init()` briefly forces host mode to
read `HPTXFSIZ`, with 100 ms delays on each side
(`dwc_otg_cil.c:180-192`).  A device-only driver can skip it; if a value is
wanted it can be read from the core after the host-mode poke, but the poke
itself is what the vendor does and what would need testing.

## 7. Enumeration: descriptors and setup handling

The vendor's function is `f_acm` in the `g_serial` composite
(`vendor-usb/drivers/usb/gadget/serial.c`, `f_acm.c`).  Device descriptor
(`serial.c:66-81`), patched at init (`serial.c:242-272`):

| Field | Value | Citation |
| --- | --- | --- |
| `bLength/Type` | 18, `USB_DT_DEVICE` | `serial.c:67-68` |
| `bcdUSB` | `0x0200` | `serial.c:69` |
| `bDeviceClass` | `0x02` (CDC) when `use_acm` | `serial.c:70,251` |
| `bMaxPacketSize0` | EP0 max packet, 64 | `composite.c:1297-1299`; `dwc_otg_pcd_if.h:49` |
| `idVendor` | `0x0525` (NetChip) | `serial.c:39,74` |
| `idProduct` | `0xa4a7` (CDC-ACM) | `serial.c:41,252-253` |
| `bcdDevice` | `0x2400` | `serial.c:26,76` |
| `bNumConfigurations` | 1 | `serial.c:80` |

Configuration (`serial.c:119-124,193-196,247-248`):

- `bConfigurationValue = 2`, label "CDC ACM config"
- `bmAttributes = 0x80 | 0x40` = self-powered (plus `0x20` wakeup and an OTG
  descriptor when `gadget_is_otg()`; the vendor's controller is OTG-capable,
  but a device-only console should omit both)
- `bMaxPower` = `DIV_ROUND_UP(CONFIG_USB_GADGET_VBUS_DRAW, 2)`
  (`composite.c:345-361`) — value unknown, gap 6

Function descriptor set, full speed (`f_acm.c:97-202`), with the high-speed
variant differing only in bulk `wMaxPacketSize` and the notify interval
(`f_acm.c:204-242`):

| # | Descriptor | Fields | Citation |
| --- | --- | --- | --- |
| 1 | IAD | first iface dynamic, count 2, class `0x02`, subclass `0x02`, protocol `0x01` | `f_acm.c:97-108` |
| 2 | control interface | 1 EP, class `0x02`, subclass `0x02`, protocol `0x01` | `f_acm.c:111-120` |
| 3 | CDC header | subtype 0, `bcdCDC 0x0110` | `f_acm.c:133-138` |
| 4 | call management | subtype 1, `bmCapabilities 0`, data iface dynamic | `f_acm.c:140-147` |
| 5 | ACM | subtype 2, `bmCapabilities 0x02` (`USB_CDC_CAP_LINE`) | `f_acm.c:149-154` |
| 6 | union | master = control iface, slave = data iface | `f_acm.c:156-162` |
| 7 | notify EP | IN, interrupt, `wMaxPacketSize 10`, `bInterval 32` (hs: `USB_MS_TO_HS_INTERVAL`) | `f_acm.c:92-93,166-173,204-211` |
| 8 | data interface | 2 EPs, class `0x0a`, subclass 0, protocol 0 | `f_acm.c:122-131` |
| 9 | bulk IN | max packet 64 (fs) / 512 (hs) | `f_acm.c:175-181,213-219` |
| 10 | bulk OUT | max packet 64 (fs) / 512 (hs) | `f_acm.c:182-188,220-226` |

Interface numbers are allocated in order (control then data,
`f_acm.c:643-660`); endpoint addresses come from `usb_ep_autoconfig()`
(`f_acm.c:671-685`), so the vendor never fixes EP numbers.  Harvey must fix
them and patch the descriptors consistently; on this core do not put a data
EP on TX FIFO 1..3 (section 6, item 6).

Strings: manufacturer/product/serial from `serial.c:48-58`, function strings
"CDC Abstract Control Model (ACM)", "CDC ACM Data", "CDC Serial"
(`f_acm.c:284-290`), language `0x0409` (`serial.c:57`).

Setup handling split:

| Request | Handled by | Notes | Citation |
| --- | --- | --- | --- |
| GET_DESCRIPTOR device/config/string/qualifier/other-speed | composite | `bMaxPacketSize0` patched from the gadget | `composite.c:1287-1338` |
| SET_CONFIGURATION | composite | `set_config()` enables the function's EPs | `composite.c:1347-1356` |
| SET_ADDRESS | UDC (PCD) | writes `DCFG.DevAddr = wValue`, then status phase | `dwc_otg_pcd_intr.c:1714-1732` |
| GET_STATUS / CLEAR_FEATURE / SET_FEATURE | PCD | standard device/endpoint handling | `dwc_otg_pcd_intr.c:1881-1912` (device request dispatch) |
| SET_LINE_CODING | f_acm | length must be 7 and `wIndex` the control iface; stores the struct | `f_acm.c:361-372` |
| GET_LINE_CODING | f_acm | returns the stored struct | `f_acm.c:374-383` |
| SET_CONTROL_LINE_STATE | f_acm | stores `wValue`; the vendor notes it does not gate data on DTR | `f_acm.c:384-393` |
| other class requests | f_acm | stall (`-EOPNOTSUPP`) | `f_acm.c:340-407` |

## 8. Data path

- Notify endpoint: interrupt IN, 10-byte packet buffer
  (`f_acm.c:671-691`), used for serial-state notifications; optional for a
  console.
- Bulk IN: console output.  Bulk OUT: console input.
- Vendor transfer model is request queues on the gadget side
  (`vendor-usb/drivers/usb/gadget/u_serial.c` for the tty glue,
  `dwc_otg_pcd.c` for `start_next_request()`).  Slave mode writes packets to
  `DFIFO` (`0x1000 + 0x1000*n`, `dwc_otg_cil.h:842-843`); DMA mode programs
  `DIEPDMA`/`DOEPDMA` plus `DEPTSIZ`.
- For the first console driver only bulk IN/OUT and the notify endpoint need
  to exist; the notify endpoint can stay permanently NAKed if it complicates
  the FIFO budget.

## 9. Console hookup

Current path: `print()` -> kernel `write(1)` -> `arm32conswrite()` ->
`uartputc()` (`sys/src/9/arm/console.c:17-30`,
`sys/src/9/arm/arch.c:122-127`, goyave `uartputc` at `arch.c:42-50`).

Plan:

- Add `usbconsfeed(char *s, int n)` called from `uartputc()` (or from
  `arm32conswrite()`), copying into a fixed ring buffer (start with 8 KiB).
- The feed is non-blocking and drop-on-full; it never touches the
  controller, only the buffer, so it is safe with locks held and before the
  gadget exists.
- A single kernel proc drains the ring into bulk IN requests, only when the
  device is configured (`SET_CONFIGURATION` done); if the host has set DTR
  it may drain immediately, otherwise it waits for the first control-line
  state.  Until then bytes stay in the ring and are counted as dropped.
- The same proc feeds bulk OUT bytes to a console input queue, exposed later
  as a `/dev` entry (and then as the rc shell), in the same way touch
  exposes `#t`.
- Everything is enabled by a boot-time probe: with no cable, or ID low, or
  `SNPSID` mismatch, the hook is never armed and the ring is not allocated —
  boot cost is a few register reads at most.

With no host: nothing blocks.  The ring fills and wraps, `ndrop` increments,
the screen/UART console is unaffected.

## 10. Failure behaviour

- Never wait on the cable.  Probe, then either arm the gadget or leave it
  off; no boot path may spin for USB.
- Every controller poll is bounded (vendor bounds: 10000 iterations of 1 us
  for reset, `dwc_otg_cil.c:5038-5044`; 100000 x 10 us for AHB idle,
  `:5021-5028`).  Copy the bounds, and on timeout print and abandon.
- All USB register reads/writes go through the data-abort guard added for
  the touch diagnostic (`sys/src/9/arm/touchhw.c` `rd`/`wr`,
  `arm32touchfault()`), so a gated or wrong-mapped block prints
  `fault at <addr>` instead of panicking the boot.  This matters more here
  than for touch: the USB block has its own clock and power gate.  The
  helpers are static in `touchhw.c` today and have to move to a shared file
  before the USB code can use them.
- If `vddusb` cannot be enabled, or `SNPSID` is wrong, print the register
  values and stop; do not retry forever.
- If the MUIC is unreachable over the bit-banged bus, print the I2C error
  and continue with the rest of the boot.

## 11. Risks

1. The MUIC route is the single biggest unknown.  If the AP path is not
   selected, the host sees nothing and the driver cannot tell why.
2. The DWC core may be wired for host-only or its PHY may be shared with the
   modem; `GUSBCFG` and `GOTGCTL` after reset will say (read-only probe).
3. Bit-banging I2C on `d_gpio 150/151` at boot touches pins the charger path
   may also use; a wrong sequence could disturb charging.  The first
   diagnostic must be read-only on the MUIC.
4. FIFO sizing is easy to get wrong and shows up as hangs in EP0 or bulk IN;
   the vendor's 800/16/768/`tx_msk 0x7` numbers are the starting point, not
   a proof they fit this part's `GHWCFG3.DFIFO Depth`.
5. A wrong PHY tune value can produce a port that enumerates at all speeds
   but fails at high speed; the DTS value differs from the code default, so
   use the DTS one.
6. pop-os may take the port and only open it when something reads
   `/dev/ttyACM0`; output before the first open can be dropped by the tty
   layer.  Not a driver bug, but it will look like one.
7. The console must never be the only way to see a USB failure: keep the
   screen and UART output until the CDC path has been seen working.

## 12. Gaps (sources do not settle these)

1. **`GHWCFG1..4` on this part**: architecture (slave vs DMA), total FIFO
   depth, IN/OUT EP counts, dedicated FIFO enable, HS PHY type.  Read them at
   runtime; do not hardcode.
2. **SM5504 switch matrix semantics**: which `MANUAL_SW1/2` bits connect
   D+/D- to the AP.  The driver only shows the OTG (0x24), DCP (0x04) and
   default (0x00) cases, and routes SDP by *not* writing the switch.  The
   datasheet is not in the tree.
3. **MUIC state left by the bootloader**, before any Linux driver runs.
4. **Stock kernel config**: `CONFIG_USB_CORE_IP_293A`,
   `CONFIG_USB_INTERRUPT_BY_MUIC`, `CONFIG_MUIC_CABLE_DETECT`,
   `CONFIG_USB_GADGET_VBUS_DRAW` — no `.config` in the export.  The DTS
   supplying `tune_value` suggests the 293A path, but that is inference.
5. **`clk_usb_ref` parent** (12 MHz vs 24 MHz) as left by the bootloader;
   `USB_REF_CFG` bit 0 must be read.
6. **`bMaxPower`** for the config descriptor (depends on gap 4).
7. **VBUS-change interrupt**: needs the analog EIC chain
   (`IRQ_ANA_INT` -> `IRQ_ANA_EIC_INT` -> pin 0).  Polling only, for now.
8. **ID polarity** is inferred from the vendor handler ("ID low = host",
   `dwc_otg_pcd_linux.c:1283-1286`), not from a board schematic.
9. **Endpoint addresses**: the vendor leaves them to `usb_ep_autoconfig()`;
   Harvey must choose and document fixed numbers.
10. **Whether the AP's USB PHY is powered by `vddusb` alone**, or also needs
    a boost/charge-pump rail.  `gpio_boost` exists in the platform data
    (`devices-sc8830.c:371-380`) but is `0xffffffff` on goyave, and
    `charge_pump_set()` is compiled out under `DWC_DEVICE_ONLY`
    (`usb_hw.c:326-337`).

## 13. Test plan

### 13.1 Host tests (pure C, same shape as `util/arm/test_touch.c`)

`util/arm/test_usb.c`, built with `cc` against a header-only descriptor
builder plus the setup-request state machine:

1. **Descriptor build**: device descriptor bytes for FS and HS; config
   descriptor `wTotalLength` equals the sum of its descriptors; IAD
   `bFirstInterface`/`bInterfaceCount` match the two interfaces; union master
   and slave match the interface numbers; endpoint addresses in the data
   interface match the ones programmed; bulk `wMaxPacketSize` 64/512 by
   speed; notify 10 bytes at interval 32 (fs) / 4 (hs).
2. **Setup state machine**: GET_DESCRIPTOR(device, config, string 0,
   unknown string), SET_ADDRESS, SET_CONFIGURATION(0), SET_CONFIGURATION(1),
   SET_LINE_CODING (7 bytes, wrong length, wrong wIndex),
   GET_LINE_CODING, SET_CONTROL_LINE_STATE, an unknown class request (must
   stall), and a GET_DESCRIPTOR with a short `wLength` (must truncate).
3. **Endpoint/FIFO encoder**: the register write sequence for enabling one
   IN and one OUT EP in slave mode, checked against the vendor values
   (FIFO start/depth arithmetic, `DIEPCTL` type/maxpacket/fifo number,
   `DOEPCTL`), including the "no TX FIFO 1..3" rule.
4. **Ring buffer**: wraparound, drop counting, feed-before-init, drain with
   no configured endpoint.
5. **Fake UDC**: an in-memory endpoint backend so the state machine can run a
   full enumeration sequence (reset, GET_DESCRIPTOR x3, SET_ADDRESS,
   SET_CONFIGURATION, first bulk IN) without hardware.

A test-only build switch (like `ARM32TESTINPUT`) may wire the state machine
to the virt machine's serial for an end-to-end run, but that is optional.

### 13.2 QEMU

Not usable for this driver, and this was checked rather than assumed:
QEMU 8.2.2 `qemu-system-arm -device help` lists no `dwc2`/`dwc-hsotg`
device.  The DWC2 model in QEMU is the bcm2835 SoC-internal host controller
(`-M raspi*`), i.e. host mode only, and it cannot be attached to `-M virt`.
There is therefore no QEMU path that exercises DWC device mode; the virt
machine keeps its existing console for boot tests only.

### 13.3 Hardware order

1. **Read-only probe** (no cable writes, no gadget): enable `vddusb` and the
   USB clocks/resets as in section 2; print `GSNPSID`, `GHWCFG1..4`,
   `GUSBCFG`, `GOTGCTL`, `DCTL`, `DSTS`; print `USB_REF_CFG`, the AHB
   `EB`/`RST` values, VBUS and ID levels; read the MUIC `CHIP_ID`,
   `CONTROL`, `MANUAL_SW1/2`, `DEVICE1`, `ADC`.  Expect
   `SNPSID & 0xfffff000 == 0x4f542000`.
2. **Core reset + device init** with no connect: soft reset, FIFO sizing,
   DCFG, interrupts masked, EP0 armed, and `DCTL.SftDiscon` held at 1 so
   nothing appears on the bus (the vendor clears it at the end of
   `core_dev_init()`, `dwc_otg_cil.c:1969-1978`; we clear it only in step 3).
   Confirm no hangs and that `DSTS` reports speed.
3. **Connect with a fixed descriptor set**: clear soft disconnect, watch
   pop-os `dmesg` for `idVendor 0525 idProduct a4a7` and `cdc_acm`.
4. **CDC data**: echo bulk OUT back to bulk IN to prove the data path before
   attaching the console.
5. **Console**: feed `print()` into the ring, verify on `/dev/ttyACM0` from
   a second terminal, including output produced before the port is opened.
6. **Shell**: reuse the console input queue for a small rc line discipline.
7. **9P over USB**: only after the shell works.

Each hardware step needs the previous one's line on the screen or the UART;
the USB console cannot be the only witness to its own bring-up.
