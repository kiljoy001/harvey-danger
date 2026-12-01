# USB device-mode core init — vendor sequence table (step 4.5 start)

Status: table first.  The pure `UsbInitOp` sequence and its host test
follow; no hardware.  This is the part after power/clock/reset/PHY tune
(covered in `usb-dwc-bringup.md` and the read-only probe) and before
enumeration.

Vendor order is `udc_enable()` -> `dwc_otg_cil_init()` ->
`dwc_otg_core_init()` -> `dwc_otg_core_dev_init()`
(`linux/drivers/usb/gadget/dwc_otg/dwc_otg_driver.c:817-843`).

| # | Action | Register / field | Value / rule | Vendor citation |
|---|---|---|---|---|
| 1 | Identify | `GSNPSID` (`0x040`) | `(v & 0xFFFFF000) == 0x4F542000` (comment says `0x45F42XXX`, a typo) | `dwc_otg_driver.c:830-843`; `dwc_otg_cil.c:250-255` |
| 2 | PHY select | `GUSBCFG`: `ULPIUtmiSel=0` (UTMI), `PHYIF=1` (16-bit) | params default UTMI/16; a core reset follows | `dwc_otg_cil.c:1349-1363`; `dwc_otg_core_if.h:295,311` |
| 3 | Core soft reset | `GRSTCTL` bit 31 `AHBIdle`=1 first; set bit 0 `CSftRst`; poll clear; 1 ms | 100000 x 10 us idle, 10000 x 1 us reset; re-pulse AHB_RST bit 7 on hang | `dwc_otg_cil.c:5011-5054`; `usb_hw.c:233-240` |
| 4 | AHB config | `GAHBCFG`: slave -> `TXFEMPLVL`/`PTXFEMPLVL` half-empty, `DMAEnable=0`; internal DMA -> `HBstLen=INCR4` | architecture from `GHWCFG2` (gap 1) | `dwc_otg_cil.c:1381-1434` |
| 5 | PHY clock | `PCGCCTL` = 0 | "restart the PHY clock" | `dwc_otg_cil.c:1662-1663` |
| 6 | Device speed | `DCFG.DevSpd` = 0 (HS; 1 = HS PHY at FS, 3 = FS PHY); `PerFrInt=80%` | `init_devspd()` | `dwc_otg_cil.c:1124-1150,1666-1681` |
| 7 | FIFOs | `GRXFSIZ=0x320`; `GNPTXFSIZ=(0x10<<16)\|0x320`; `DTXFSTS[n]=(768<<16)\|start`; `tx_msk=0x7` reserves 1..3 | start = RX + NP TX + sum(previous) | `dwc_otg_cil.c:1700-1790`; `dwc_otg_driver.c:160-168`; `dwc_otg_core_if.h:195,205,379` |
| 8 | Flush | `GRSTCTL`: TX FIFO `0x10` (all), RX FIFO, `INTknQFlsh` | wait clear | `dwc_otg_cil.c:1816-1825` |
| 9 | Clear endpoints | `DIEPMSK=DOEPMSK=0`, `DAINT=0xffffffff`, `DAINTMSK=0`; each `DEPCTL=0` (or `EPDis\|SNAK`), `DEPTSIZ=0`, `DEPDMA=0`, `DEPINT=0xff` | both directions | `dwc_otg_cil.c:1834-1900` |
| 10 | Interrupts | enable device interrupts; `DIEPMSK.TxFiFoUnderRn=1`; 2.94a+ clears `DCTL.SftDiscon` | `snpsid >= 2.94a` | `dwc_otg_cil.c:1908-1978` |
| 11 | EP0 OUT arm | `DOEPTSIZ0 = SupCnt 3 \| PktCnt 1 \| XferSize 24`; `DOEPCTL0 = EPEnable \| SNAK`; MPS field 0 (64) | `maxpacket = 64` | `dwc_otg_pcd_intr.c:734-801`; `dwc_otg_pcd_if.h:49`; `dwc_otg_pcd.c:1023` |

Gaps carried from `usb-dwc-bringup.md`:

1. `GHWCFG1..4` (slave vs DMA, FIFO depth, EP counts) are read at runtime;
   the table cannot fix them.
2. `clk_usb_ref` parent (12 vs 24 MHz) is read from `USB_REF_CFG` bit 0.
3. The FIFO depth must fit `GHWCFG3.DFIFO Depth`; 800/16/768 is the
   vendor starting point.
4. The vendor writes the PHY tune before `udc_enable()` and again after
   it (`dwc_otg_driver.c:700` vs `:817`; `dwc_otg_pcd_linux.c:1116-1117`);
   we write it once after the power/clock/reset step.

Host-test plan (next code step): a pure `UsbInitOp { op, reg, val }`
sequence mirroring this table, compared op-by-op in
`util/arm/test_usbgadget.c` (or a new `test_usbinit.c`), then a hardware
executor.  The fixed values already host-tested today are the EP0
`DEPCTL = 0x88000000` (`usbgadget_depctl`), `GNPTXFSIZ = 0x00100320` and
`DTXFSTS = 0x03000c30` (`usbgadget_gnptxfsiz`/`usbgadget_dtxfsiz`), plus
the EP0 band 800/16/768 start 3120.
