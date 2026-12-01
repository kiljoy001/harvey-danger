# USB probe: MUIC I2C and PHY tune — vendor diff

Trigger: the `usbprobe-nowd` photo (sha `4315a6d5`) shows the USB AHB
clock on, the controller out of reset, `DSTS` full-speed, PHY tune
`0x00000000`, and **every** SM5504 read failing with `err -1` (no ACK at
0x14).  Boot is otherwise clean.

## 1. Bus definition and our sequence

Vendor DTS `i2c_gpio@2` (`vendor-touch/dts/sprd-scx35_goyave3g_rev04.dts:139-154`;
stock `stockk/dt/stock.dts:2430-2453`):

| Item | Vendor | Ours | Diff |
|---|---|---|---|
| SDA pin | `d_gpio 150` (`:143`) | `GpioSda = 150` | match |
| SCL pin | `d_gpio 151` (`:144`) | `GpioScl = 151` | match |
| Delay | `i2c-gpio,delay-us = <10>` (`:145`) | `bbdelay` `microdelay(10)` | match |
| Address | `sm5504@14`, `reg = <0x14>` (`:148-150`) | `MuicAddr = 0x14` | match |
| Open-drain | no `i2c-gpio,sda-open-drain` / `scl-open-drain` | input release / output low | match (see below) |
| Pull-ups | no pinctrl/pull property in the DTS | not configured; board-level | **unknown; add idle-level print** |
| Pinmux | `gpio_request` DMSK=1, input DIR=0/INEN=1 | `muicinit` DMSK=1, DIR=0, INEN=1 | match |

The vendor `i2c-gpio` property handling (`drivers/i2c/busses/i2c-gpio.c:116-121`)
defaults both `sda_is_open_drain` and `scl_is_open_drain` to false when
the property is absent.  In that case the driver sets the pin **input**
and uses `i2c_gpio_setsda_dir`/`i2c_gpio_setscl_dir` (`:166-180`,
`:28-59`): input = release (external pull-up), output-low = drive.
`gpio_get_value` reads the line (`:74-85`).  Our `bbset`/`bbget` do the
same: release = DIR input + INEN, drive = DIR output + DATA 0
(`gpio-eic.c:178-195`).  So the electrical mode is not the difference.

The GPIO controller has no pull-up register in the vendor map
(`gpio-eic.c:32-50`); the pull-ups are board-level (or in the pinctrl
block at `f5224000`, physical `0x40284000`, whose DTS node has no pin
groups).  The probe never checked the idle levels, so this is the first
thing the next image must show.

## 2. PHY tune

Vendor `usb_hw.c:150-172` writes the DTS `tune_value` (`:569`,
`0x44073135`) to `REG_AP_APB_USB_PHY_TUNE` (`0x71300008`, `:170`);
`usb_phy_tune_dev()` repeats it (`:222-231`).  Our read-only probe only
read it, so `0x00000000` is expected when the bootloader left it unset.
The gadget bring-up writes it, but the probe should write and read back
so the photo shows whether the register accepts the value.  Fix: write
`0x44073135`, read back, print.

## 3. Why every MUIC read fails

All static parameters (pins, address, timing, input/open-drain, DMSK,
DIR/INEN) match the vendor.  Remaining candidates, in the order the next
image distinguishes them:

1. **Bus stuck low** (a previous transfer left SDA/SCL low): add a
   9-clock recovery and print the idle SDA/SCL levels.
2. **No pull-up / wrong pinmux**: if the idle levels are 0, the release
   is not reaching a high; the board pull-up/pinctrl is the issue.
3. **MUIC power/address/mode**: if the idle levels are 1 and the scan
   finds no address, the chip is unpowered or not at 0x14.
4. **Address**: scan 0x08..0x77 (address-only probe) and print what ACKs;
   the DTS says 0x14, but the scan is the evidence.

The next probe image adds: idle SDA/SCL/DIR/INEN/DMSK, a 9-clock
recovery, an address scan, the PHY-tune write/readback, and a final
GHWCFG2/3/4 line followed by a 15 s pause so the panel keeps it.

## 4. Host-testable parts

`usb_i2c_recover()` and `usb_smbus_scan()` are pure over `UsbBus`; the
host test drives a fake slave (ACK at 0x14, none elsewhere) and a stuck
SDA line.  The PHY tune value is already pinned by `usbpower_seq` and its
host test; the probe uses the same constant.

## 5. Vendor root cause: vddsim2 pin-power group

The MUIC pins are group 4 (pins 128..159) of the `sprd,pinctrl`
power-domain map:

| Evidence | Vendor citation |
|---|---|
| SDA/SCL/IRQ pins 150/151/149 | `arch/arm/mach-sc/include/mach/__board-goyave3g.h:30-32` |
| i2c-gpio bus alias `i2c_gpio7`, node `i2c_gpio@2` (bus 7) | `stockk/dt/stock.dts:37,2430-2443` |
| pin power domains, 8 entries over 32-pin groups | `stockk/dt/stock.dts:1700-1706` (`pwr_domain`, `ctrl_desc`) |
| group 4 -> `vddsim2`, ctrl reg `0x10` bit 4 | `ctrl_desc = <0x10 0x04 0x01 ...>`; `pin_switch.c:415-450` |
| notifier: high voltage (> threshold) clears bit 4, low sets it | `pin_switch.c:312-345` |
| `pinmap_set` = `writel(value, SPRD_PIN_BASE + reg)`; base from `reg = <0xf5224000>` (physical `0x40284000`) | `pin_switch.c:135-147,405-412` |
| `vddsim2` PD `0x40038814` bit 3, V `0x4003882c` bits 15:8, default 1.8 V | `vendor-touch/dts/sc2723-regulators.dtsi:251-260` |
| the touch driver enables vddsim2 and sets 3.3 V | `touchhw.c:114-115,258-276` |

So pins 150/151 are powered by **vddsim2**, and the pad-voltage select is
`0x40284010` bit 4 (3.3 V is the high-voltage branch, bit clear).  The
USB probe enables the GPIO block clock but **never enables vddsim2 or the
pin switch**; the touch diagnostic is what powers that rail.  An
unpowered bus explains every `err -1` and the idle pins still to be
photographed.

Other candidates, resolved:

| Candidate | Evidence | Verdict |
|---|---|---|
| MUIC power/enable GPIO | DTS has only `sm5504,irq-gpio` 149 (`stock.dts:2442`); no enable/reset GPIO | none; the rail is vddsim2 |
| Address 0x14 vs 0x25 | DTS `reg = <0x14>` (`stock.dts:2441`); driver id `"sm5504"` (`vendor-usb/drivers/mfd/sm5504.c:1310-1314`); the only `0x14` in the driver is register `MANUAL_SW2` | **0x14 confirmed; no 0x25 evidence in the vendor tree** |
| i2c-gpio bus number | alias `i2c_gpio7` = bus 7; the probe bit-bangs the same pins directly | pins match; bus number unused |

**Fix:** before the MUIC reads, clear `vddsim2` PD bit 3, set the 3.3 V
trim (`0xd2` in bits 15:8), clear `0x40284010` bit 4, settle 50 ms, then
run the existing idle/recovery/scan/read sequence.
