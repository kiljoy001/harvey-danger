# goyave input plan: touch first

Status: the ARMv7 goyave kernel boots to the rc `%` prompt on the panel; the
UART is not attached and the screen is the only I/O.  The decision is that
**touch is the input**, as on the phone.  The earlier keypad-menu-first plan
is withdrawn.  Keypad support is only a cheap by-product if it falls out of
the same GPIO work; it is not a prerequisite.

The vendor touch sources are in `ports/goyave/upstream/vendor-touch/`
(read-only, gitignored).  They are GPL and are a **specification only**:
read them, write our own code, copy nothing.

## Hardware facts

### Touch node and bus

The rev04 DTS touch node is:

```
&i2c1 {
	mms_ts@48 {
		compatible = "melfas,mms_ts";
		reg = <0x48>;
		gpios = <&d_gpio_gpio 82 0>;
		mms_ts,max_x = /bits/ 16 <1024>;
		mms_ts,max_y = /bits/ 16 <600>;
	};
};
```

Source: `ports/goyave/upstream/vendor-touch/dts/sprd-scx35_goyavewifi_rev04.dts:353-359`.

- Chip address: I2C1, `0x48`.
- Panel: 1024x600.
- INT line: GPIO 82, active low, on the `d_gpio_gpio` controller.
- I2C1 physical base: `0x70600000` (`ports/goyave/docs/hardware.md:84`);
  the DTS `i2c@f536c000` is the SCI_IOMAP virtual address.
- The **real driver** for this DTS is `melfas_mms400` (MIP 4.0), not
  `mms_ts.c`.  The build option is `CONFIG_TOUCHSCREEN_MELFAS_MMS449`.

The first-flash probe should try `0x48` and then `0x20` (Zinitix BT532, used
by other DTB revisions; alternate protocol in
`ports/goyave/upstream/vendor-touch/drivers/input/touchscreen/bt532_ts.c`)
and print which address acknowledged.

### Interrupt: GPIO 82, not the I2C controller IRQ

`gpios = <&d_gpio_gpio 82 0>` (`rev04.dts:356`) puts the touch INT on the
256-line `sprd,d-gpio-gpio` controller (`gpio@f5220000` in the stock FDT,
phandle 0x34).  The vendor driver resolves it with `of_get_named_gpio(...,
"gpios", 0)` and `gpio_to_irq()` and requests it level-low, one-shot:

- `melfas_mms400_mod.c:373-381` (read `gpios`, request, input direction)
- `melfas_mms400_mod.c:417-418` (`gpio_to_irq(... gpio_intr)`)
- `melfas_mms400.c:940` (`IRQF_TRIGGER_LOW | IRQF_ONESHOT`)

The parent interrupt is therefore the **d-gpio controller's** interrupt
(`gpio@f5220000` in the stock FDT has `interrupts = <0 0x23 0>` = SPI 35,
GIC ID 67), not an I2C interrupt.

The EIC block (`a_eic_gpio`, `gpio@f5200000` in the stock FDT, gpiobase
0x120, 16 lines) is a separate wakeup/EIC controller.  GPIO 82 is outside
its 0x120..0x12f range, so the source DTS does **not** route this line
through EIC.  If the d-gpio parent never asserts on hardware, check the
board's EIC routing as a fallback; do not assume it.

**Reconciliation of the earlier numbers:** the old plan said "SPI 12 / GIC
44".  That is the i2c1 **controller's own** interrupt in the stock FDT
(`i2c@f536c000`, `interrupts = <0 0x0c 0>`), not the touch INT.  The touch
INT is GPIO 82 on d-gpio (parent SPI 35 / GIC 67).

### Power: `vddsim2`, no reset GPIO

- Regulator: `vddsim2` (SC2723 LDO), enabled by the driver; the driver
  sets 3.3 V, while the DTS default is 1.8 V.
  `sc2723-regulators.dtsi:251-260`:
  `reg = <0x40038814 0x8 0x4003882c 0xff00 0 0>`, default 1800000 uV,
  max 3760000 uV.
- Driver: `melfas_mms400_mod.c:26` gets `"vddsim2"`;
  `melfas_mms400_mod.c:34-45` sets the voltage and enables/disables it;
  `melfas_mms400_mod.c:107-129` `mms_power_on()` enables it and waits
  `msleep(50)`.
- There is **no reset GPIO** in this DTS: the `reset-gpio` code is
  commented out (`melfas_mms400_mod.c:383-390`).  Reset is regulator
  off/on, plus the 50 ms settling time.
- PMIC access is through SC2723's ADI space; the `vddsim2` bits are in the
  registers above.  The ADI bus/window base and access protocol are not in
  the provided vendor-touch files; read them from the vendor
  `__hardware-sc8830.h`/ADI driver before writing.  Do not guess a
  constant offset from the `0xf5......` VAs.

The first probe can read 0x48/0x20 **before** touching the PMIC, because the
bootloader may already have left the rail on.  Power it only if the probe
gets no ACK.

### I2C controller

The DT-compatible controller is `i2c-sprd.c`: it matches `sprd,i2c`
(`i2c-sprd.c:668-669`) and carries the "tiger and later chipset" register
block (`i2c-sprd.c:39-78`).  `i2c-sprd-v1.c` is the older platform-driver
variant with no `sprd,i2c` OF match; it is not the one for this DTS.

Register map used by `i2c-sprd.c:42-48`:

| Offset | Register |
|---|---|
| 0x0000 | `I2C_CTL` (enable/interrupt/ACK/busy) |
| 0x0004 | `I2C_CMD` (START/STOP/READ/WRITE/data) |
| 0x0008/0x000c | `I2C_CLKD0`/`I2C_CLKD1` |
| 0x0010 | `I2C_RST` |
| 0x0014/0x0018 | command buffer / control |

Clock: APB 26 MHz, divider `apb_clk / (4 * freq) - 3` (`i2c-sprd.c:379-390`).
The touch driver changes I2C1 to 400 kHz after probe
(`sprd_i2c_ctl_chg_clk(1, 400000)`, `melfas_mms400.c:949`; definition
`i2c-sprd.c:396-416`).  Enable `clk_i2c1` before register access
(`i2c-sprd.c:418-434`).

### Register protocol (MIP 4.0)

Read/write are a write of `[reg0, reg1]` followed by a read of N bytes, as
two `i2c_msg`s in one transfer (repeated start, no STOP between them):
`melfas_mms400.c:61-81`.  A write is `[reg0, reg1, data...]`
(`melfas_mms400.c:135-160`).

**Info** (`R0 = 0x01`, `melfas_mms400_reg.h:13-39`):

| Address | Contents |
|---|---|
| 0x00 | product name, 16 bytes |
| 0x10 | resolution X, LE u16 |
| 0x12 | resolution Y, LE u16 |
| 0x14/0x15/0x16 | node count X/Y/keys |
| 0x20..0x27 | boot/core/custom/param versions, 8 bytes, byte pairs swapped |
| 0x70 | IC ID |

The driver reads product name (16 bytes), resolution/X/Y and node counts
(`melfas_mms400.c:764-785`), and reads versions at 0x20 and swaps each pair
(`melfas_mms400.c:331-346`).  It does not read IC ID; read it ourselves
from `MIP_R1_INFO_IC_ID` (`melfas_mms400_reg.h:39`).

**Events** (`R0 = 0x02`, `melfas_mms400_reg.h:41-46`):

- Read `R1 = 0x10` for one packet-info byte plus the first event.
- Packet info: bit 7 = alert, low 7 bits = size
  (`melfas_mms400.c:496-509`).
- Fixed `event_size = 6` (`melfas_mms400.c:810`).
- Each 6-byte event starts at buffer offset 1; the vendor loop is
  `for (i = 1; i < sz; i += event_size)` (`melfas_mms400_mod.c:179`):
  - `b0`: press `0x80`, screen `0x40`, id in `0..0xf`
    (`melfas_mms400_reg.h:98-102`).  Firmware RE also has bit 5 set in
    both press and release; the parser ignores it.
  - `id = (b0 & 0xf) - 1` (`melfas_mms400_mod.c:182`).
  - `x = b2 | ((b1 & 0xf) << 8)` (`melfas_mms400_mod.c:183`).
  - `y = b3 | (((b1 >> 4) & 0xf) << 8)` (`melfas_mms400_mod.c:184`).
  - `b4` touch major, `b5` pressure, clipped to 255
    (`melfas_mms400_mod.c:185-186`).
  - screen bit clear: touchkey; key number `b0 & 0xf`, state `b0 & 0x80`
    (`melfas_mms400_mod.c:188-206`).
  - screen bit set: finger slot; press bit clear = release
    (`melfas_mms400_mod.c:232-240`), press set = press/move
    (`melfas_mms400_mod.c:260-277`).
- Alert: byte 1 is type, 1 = ESD, 2 = wake
  (`melfas_mms400.c:528-543`, `melfas_mms400_reg.h:104-105`).

**Ready status** (`R0 = 0x06`, `R1 = 0x00`): 0x05 none, 0xA0 ready,
0x77 log (`melfas_mms400.c:293-302`, `melfas_mms400_reg.h:107-109`).  For
0x77, write `R0 = 0x10`, `R1 = 0x14`, value 0 to skip the log
(`melfas_mms400.c:312-315`).  Firmware RE: the CHIP writes 0xA0 when a
packet is queued and spins until the host reads it, so the host must drain
the packet promptly.

**Firmware:** the vendor driver force-updates the firmware at probe:
`MMS_USE_AUTO_FW_UPDATE 1` and `MMS_EXT_FW_FORCE_UPDATE 1`
(`melfas_mms400.h:120,124`), and the probe calls
`mms_fw_update_from_kernel()` (`melfas_mms400.c:909-925`).  The blob it
asks for is `melfas/melfas_mms400.fw`, built from
`firmware/melfas/melfas_mms400.fw.ihex`
(`firmware/Makefile:138-139`, `CONFIG_TOUCHSCREEN_MELFAS_MMS449`), **not**
the `KANAS_*.mfsb` files.  Our driver **must never write firmware** and
must not use either the M4HP ihex or the M1HS `.mfsb`.  Read-only register
access only; no `R0=0x0a/0x0c` write paths, no flash commands.

## From the firmware

Firmware facts from Scott's RE.  The image in the tree is
`ports/goyave/upstream/vendor-touch/firmware/melfas/melfas_mms400.fw.ihex`;
its first bytes decode to `MBN\x01M4HP`, and the `KANAS_*.mfsb` files
start `MBN\x01M1HS`.

- The requested blob is `melfas/melfas_mms400.fw`, built from
  `firmware/melfas/melfas_mms400.fw.ihex` (`firmware/Makefile:138-139`,
  `CONFIG_TOUCHSCREEN_MELFAS_MMS449`).  The `KANAS_*.mfsb` files are tag
  `M1HS`, another chip; do not use them.
- MMS449 image: tag `MBN\x01 M4HP`, `0xc000` bytes of binary, four
  sections: boot v0x122, core v0x118, custom v0x113, param v0x113.  These
  match the version registers at INFO 0x20..0x27.
- Cortex-M0 class core (Thumb, SP 0x20003800, I2C slave peripheral at
  0x50000000), protocol string `MIP` at payload 0x9338 followed by version
  0x0400 (= MIP 4.0).  The ihex container has a 0x60-byte MBN header, so
  the same string is at file offset 0x9398.
- The param section (flash 0xac00) carries the tag `GOYA` and the
  600/1024 panel values; the image is goyave-specific.
- Ready-status byte: the chip writes 0xA0 (READY) when a packet is queued
  and spins until the host reads it; 0x77 is log status.  Matches
  `R0 = 0x06`, `R1 = 0x00`.
- The 6-byte event layout was checked on the M1HS image, not M4HP: byte 1
  low nibble = x high, high nibble = y high; byte 2 = x low; byte 3 = y
  low; byte 4 = major; byte 5 = pressure clipped to 255; byte 0 has bit 5
  set in both press and release, bit 6 = screen, bit 7 = press.  Treat as
  **likely** for M4HP and verify on the device.
- Never write the touch firmware.

## Plan

### 1. Physical bases and controller facts (no device)

Resolve and write down, before any driver code:

- i2c1 physical `0x70600000` (`ports/goyave/docs/hardware.md:84`) and the
  VC/clock enable for `clk_i2c1`.
- PMIC/ADI access for `vddsim2`: the `reg` tuple
  `0x40038814`/`0x4003882c` (`sc2723-regulators.dtsi:253`) plus the ADI
  controller base/protocol from the vendor header; the provided DTS gives
  register addresses, not the bus access.
- d-gpio (`gpio@f5220000`, phandle 0x34) and EIC (`gpio@f5200000`)
  physical bases, pin mux and level-interrupt programming.  These are
  SCI_IOMAP VAs in the FDT; the physical values are not in the provided
  vendor-touch files.
- Confirm whether the bootloader leaves `vddsim2` on: the first probe reads
  before enabling anything.

### 2. Pure parser, test-first (no kernel dependency)

Write the parser before the I2C driver: bytes in, touch events out.  It must
not call I2C or print.

```c
struct touchevent {
	int	id;		/* 0..max-1, -1 for a touchkey */
	int	x, y;		/* screen coordinates */
	int	down;		/* 1 press/move, 0 release */
	int	key;		/* touchkey number, -1 if not a key */
	int	major, pressure;
};
```

Parse one packet:

- `info = buf[0]`; `size = info & 0x7f`; `alert = info >> 7`.
- Alert: type `buf[1]`; return an alert event (1 ESD, 2 wake), no touch.
- Touch: events at `buf[1]`, `buf[1+6]`, ... while offset < `size`; a
  packet may contain more than one event; `size > 6` means more data than
  one event and needs the next read.
- Reject/ignore: `size < 6`, `size` not a multiple of 6, offset+6 beyond
  the supplied buffer, `id < 0` or `id >= max`, key number 0/unknown.
- `down = (b0 & 0x80) != 0`; `screen = (b0 & 0x40) != 0`; key when
  screen is clear.

Table-driven unit test with synthetic packets:

| Case | Packet | Expect |
|---|---|---|
| one finger down | `down,id1,b1,b2,b3,4,5` | id 0, x/y, down |
| one finger move | same with new x/y | id 0, down, new x/y |
| one finger up | press bit clear | id 0, up |
| two fingers interleaved | two 6-byte events | two ids, independent slots |
| multi-event packet | `size=12`, two events | two events |
| touchkey | screen bit clear, key 1..4 | key event, no finger |
| alert ESD | bit7 set, type 1 | alert, no touch |
| alert wake | bit7 set, type 2 | alert, no touch |
| truncated | `size=3` | no events, error/ignore |
| size > buffer | `size=12`, only 6 bytes | reject, ask for more |
| id 0 | `id=(b0&0xf)-1 = -1` | reject |
| high x/y bits | b1 nibbles set | full 10-bit x/y |

Run the test on the host (a small C or Python model of the same table) and
under QEMU as a kernel self-test with `ARM32TESTINPUT=1`; no hardware.

### 3. `#m` / touchfs

- Add `&mousedevtab` to the arm `devtab[]`; feed `mousetrack(x, y,
  buttons, msec)` from parsed events.  `#m` already exists in the shared
  port (`sys/src/9/port/devmouse.c`, `.dc = 'm'`), so this is a small arm
  config change plus the touch event source.
- The on-screen keyboard and any GUI read `#m`; rc does not need it.
  A raw `#t`/touchfs can be added later if `#m` is too lossy for
  multi-touch.
- Test in QEMU first with `ARM32TESTINPUT=1`: synthetic events through the
  parser into `mousetrack`, and the existing `#m`/`/dev/mouse` path.
- Later, a QEMU `virtio-tablet-device`/`virtio-input` driver can replace the
  fake source; the first version does not need it.

### 4. First tablet flash: probe and raw events

The first input image is a **read-only diagnostic**, not the keyboard:

1. Try I2C 0x48, then 0x20.  If neither ACKs, enable `vddsim2` to 3.3 V
   (or verify 1.8 V), wait 50 ms, retry.
2. Print on the screen: which address ACKed, IC ID (0x70), product name,
   firmware versions (0x20..0x27), resolution X/Y, node counts, ready
   status.
3. Configure the GPIO 82 INT as level-low, one-shot; on each IRQ read the
   event packet and print `id x y down` (plus key/alert).
4. No firmware writes, no flash commands, no `#m`/keyboard yet.
5. If touch events never arrive, print the ready status, IRQ count and raw
   packet-info byte so the next step is measurable.

This is the smallest flash that proves the chip, power, bus, INT and event
format.  It uses the existing `KERNEL` boot-image path and the same
mkbootimg pipeline.

### 5. Later: on-screen keyboard

Draw a keyboard in the bootloader framebuffer, hit-test touch, inject ASCII
into the console kbdq (`addkbdq`/`kbdputc`).  This needs the framebuffer
drawing/scroll work and touch calibration (`0 1 0 -1 0 1`, landscape);
`#m` is the pointer source.

### 6. USB OTG keyboard: last

DWC OTG at `0x20200000`, gadget-oriented, no host/HID stack; host mode needs
PHY/VBUS/ID/PMIC and is unproven.  Do not make it a dependency.

### Keypad

The keypad is a separate `sprd,sci-keypad` controller, not I2C, so it does
not fall out of the touch/I2C work.  The GPIO home key (GPIO 113,
`rev04.dts:56-63`) shares GPIO work and could be a cheap Enter key, but it
is not the plan.  No keypad-menu image.

## Risks

- **Screen-only debugging.**  No UART; a failed probe is invisible unless
  the diagnostic prints.  Keep the screen log short and keep
  `ARM32DIAG`/`ARM32DIAGSPIN` available.
- **PMIC/ADI access.**  `vddsim2` is in SC2723 ADI space; the base and
  access protocol are not in the provided sources.  A wrong write can
  brown out the panel or the card.  Probe before powering, and never touch
  unrelated regulators.
- **VA/physical confusion.**  Every `0xf5......` address in the vendor DTS
  is SCI_IOMAP.  Resolve the physical keypad/GPIO/EIC/I2C/ADI bases from
  `__hardware-sc8830.h`; do not infer a constant offset.
- **No reset GPIO.**  Reset is regulator off/on; a failed probe must not
  leave the rail in an unknown state.
- **Firmware.**  The vendor probe force-updates; ours must never write
  firmware or use the `.mfsb`/ihex images.
- **Interrupt routing.**  GPIO 82 is d-gpio in the source DTS, not EIC;
  the i2c1 controller IRQ (SPI 12) is unrelated.  If the d-gpio parent
  does not assert, check EIC routing on hardware.
- **I2C clocking.**  `clk_i2c1` and the 400 kHz change
  (`i2c-sprd.c:396-416`, `melfas_mms400.c:949`); a wrong divider gives
  NAKs.
- **Protocol edges.**  Multi-finger packets, split reads, touchkeys,
  alerts and truncated packets are the parser test matrix.
- **Calibration.**  1024x600 raw; landscape transform `0 1 0 -1 0 1`.

## Sources

Vendor (spec only, GPL, copy nothing):

- `ports/goyave/upstream/vendor-touch/drivers/input/touchscreen/melfas_mms400/`
- `ports/goyave/upstream/vendor-touch/drivers/input/touchscreen/bt532_ts.c`
- `ports/goyave/upstream/vendor-touch/drivers/i2c/i2c-sprd.c`,
  `i2c-sprd-v1.c`
- `ports/goyave/upstream/vendor-touch/dts/sprd-scx35_goyavewifi_rev04.dts`,
  `sc2723-regulators.dtsi`

Repo docs and board data:

- `ports/goyave/docs/hardware.md` (physical addresses, SCI_IOMAP warning)
- `ports/goyave/upstream/fw/stock.dtb` (stock FDT: `i2c@f536c000`,
  `gpio@f5220000`, `gpio@f5200000`)
- `doc/boards/goyave/README.md` (boot result, MMU fix, DIAG build)
