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
