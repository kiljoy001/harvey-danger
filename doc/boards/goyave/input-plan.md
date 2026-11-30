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
    (`melfas_mms400_reg.h:98-102`).  Firmware RE: bit 5 is clear for
    M4HP press/move/release; bit 4 is the cfgflag and the parser ignores
    it.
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

**Ready status** (`R0 = 0x06`, `R1 = 0x00`): 0x05 none, 0xA0
test/image ready, 0x77 log (`melfas_mms400.c:293-302`,
`melfas_mms400_reg.h:107-109`).  For
0x77, write `R0 = 0x10`, `R1 = 0x14`, value 0 to skip the log
(`melfas_mms400.c:312-315`).  M4HP firmware observation: normal touch
events do **not** write 0xA0; 0xA0 is written by the test/image data
sender.  The normal status is 0x05, and reading `R0 = 0x06`, `R1 = 0x00`
sets it to 0x05.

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

From the firmware RE (REA).  The image in
the tree is
`ports/goyave/upstream/vendor-touch/firmware/melfas/melfas_mms400.fw.ihex`;
its first bytes decode to `MBN\x01M4HP`, and the `KANAS_*.mfsb` files
start `MBN\x01M1HS`.

### Observed in the M4HP image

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
- Register dispatch: the boot I2C slave ISR at 0x94 calls the RAM
  read/write callbacks installed by core (0x611c/0x60bc).  The register
  address is `R0<<8 | R1`; the callback returns a RAM address for the
  `R0` descriptor, and the last `R1` start at or below the request wins.
  Descriptor table (R0 and the R1 starts that matter here):

| R0 | R1 starts / fields |
|---|---|
| 0x01 INFO | 0x00 name (16 B), 0x20 versions, 0x30 section bounds, 0x40 build date, 0x50 `"MIP"` (version at 0x58), 0x70 IC id |
| 0x02 EVENT | 0x00; event format u16 at 0x04, event size at 0x06; 0x10 info byte; 0x11 data |
| 0x06 CTRL | 0x00 status, 0x01 event-ready, 0x10 mode, 0x11 trigger type |
| 0x08 PARAM | R1 starts 0, 0x10, 0x20, ... |
| 0x0A TEST | test buffer registers |
| 0x0C IMAGE | image buffer registers |
| 0x10 LOG | log registers (0x00, 0x10, 0x20, 0x30, 0x31, ...) |

- Event format/size: a table at flash 0x8d60 is `{6, 8}`; the index is the
  event-format u16 (0 -> size 6, 1 -> size 8).  Firmware reports them at
  `R0=0x02`, `R1=0x04` (format) and `R1=0x06` (size).  The vendor driver
  hardcodes 6 because this image's format is 0.  The 8-byte layout is
  inferred from the MIP4 driver: b0 status, b1 x/y high, b2 x low, b3 y low,
  b4 pressure, b5 size, b6 major, b7 minor; the 6-byte layout keeps b4
  major and b5 pressure.  Verify format 1 on the device; the parser accepts
  both.
- Event builder: each 6-byte event is appended to the data buffer; the
  info byte is `total length & 0x7f` (bit 7 is the alert flag).
  - press/move: `b0 = 0xC0 | (cfgflag << 4) | slot(1..N)`; press 0x80,
    screen 0x40, **bit 5 CLEAR**.
  - release: `b0 = 0x40 | (cfgflag << 4) | slot`; press bit clear.
  - `b1 = (x>>8 & 0xf) | ((y>>8) << 4)`.
  - `b2 = x & 0xff`, `b3 = y & 0xff`.
  - `b4 = min(area, 255)`, 0 on release.
  - `b5 = min(pressure, 255)` when format is 0.
  - key press: `b0 = 0x80 | key` (key 1..); key release: `b0 = key`
    (screen bit clear); `b1..b4 = 0`, `b5 = value`.
  - alert: info bit 7 set and a size; type byte 1 = ESD, 2 = wake.
- Trigger type: read `R0=0x06`, `R1=0x11`; the default is 1 = INT pin.
  2 = register-ready mode, where the chip sets the event-ready byte at
  `R0=0x06`, `R1=0x01` instead of asserting INT.
- INT deassert: with trigger type 1, INT is asserted until the host reads
  to the end of the packet (`addr 0x210 + size`).  The driver must read
  the info byte plus all `size` data bytes in one transfer.
- Status: normal touch status is 0x05; reading `R0=0x06`, `R1=0x00` sets
  it to 0x05.  0xA0 is written by the test/image data sender, not by
  normal touch events.

### Inferred / design consequences

- Probe prints event format/size and their I2C errors; it chooses 6 for
  format 0, 8 for format 1, and falls back to 6 if the reads fail (the
  vendor driver's behaviour).  It never stops on an unexpected value.
- Read `1 + size` bytes in one transfer from `R0=0x02`, `R1=0x10`
  (max 1 + 0x7f); do not split the first event from the rest.
- Default to trigger type 1 (INT pin).  If it reads 2, poll
  `R0=0x06`, `R1=0x01` for the event-ready byte instead of waiting on the
  GPIO.
- The M4HP parser must not expect bit 5 in `b0`; only bits 7 (press),
  6 (screen) and the low nibble (slot/key) are meaningful.  Bit 4 is the
  cfgflag and is a don't-care for the fixtures (use 0).
- A key event has the screen bit clear; a key release is `b0 = key`
  (no 0x80/0x40 bits).
- The earlier M1HS-derived note (bit 5 set in press and release) is wrong
  for M4HP.

### Unverified on hardware

- The exact `cfgflag` value the panel config produces (0 in the fixtures).
- Slot numbering and whether slot 0 is ever emitted; parser rejects it.
- Area/pressure scaling and the release values the panel actually sends.
- Trigger type 2/event-ready behaviour and whether the GPIO INT is
  level-low as the vendor driver requests.
- Whether the bootloader leaves `vddsim2` powered; probe first.
- Panel orientation/calibration in the final on-screen keyboard.

Never write the touch firmware.

## Touch as a user-level `#P` driver (architecture, 2026-11-30)

Decision: the kernel owns the **interrupt and the I2C transaction**; a user
process owns the **MIP parse and the input9core feed**.  The panel map is
input9core's profile (one place); the driver passes the raw `MipEvent` x/y
and nothing in the driver applies `x = W - ry`.  No gesture or policy code
goes into the kernel, and the driver never writes touch firmware.

The vendor bring-up this is built from is in the harvey-goyave commits
`6444a8ba8` ("cite the vendor touch bring-up and diff touchhw against it")
and `dfb4337f1` ("power-cycle the touch chip and read packets like the
vendor"), with the firmware RE in `touch-firmware-findings.txt` and
`M4HP-findings.txt` (event builder `0x738c`, info byte `0x5bb4`, INT assert
`0x372c` / deassert `0x375c`, trigger type CTRL 0x11 init 1, event size
table `{6,8}`).  The chip runs the plain `mms400.fw` (0x122/0x122/0x117/0x117),
so no firmware update is needed or allowed.

### Split

| Bring-up step (vendor / commits above) | Kernel | User driver |
|---|---|---|
| `vddsim2` 3.3 V, off 10 ms / on 50 ms / 10 ms cycle (`melfas_mms400.c:38-54`) | **yes** (PMIC/ADI; `#P/<node>/ctl reset`) | requests the reset |
| GPIO82 input, level-low, IE/IS/IEV/IC, parent SPI 35 = GIC 67 (`gpio-eic.c:352,360,411`; `stock.dts:1690`) | **yes** (IRQ handler) | waits on `packet` |
| I2C1 controller, probe 0x48, versions, CTRL/EVENT config (`melfas_mms400.c:761-810`) | **yes** | reads the facts from `#P` |
| Packet: `1+event_size` at R0=2/R1=0x10, continuation for the rest (`melfas_mms400.c:493-524`) | **yes** (raw bytes; end read deasserts INT) | parses |
| MIP 6/8-byte events, slot/key, alert | no | **yes** (pure parser in `touch.c`) |
| Panel map `x = W - ry; y = rx`, xmax 600, ymax 1024 (`DEVICE-PROFILE.md:17-19`) | no | **input9core profile only**; `touchin` passes raw x/y and does not map |
| input9core: down/move/up/hold/key, 250 ms hold | no | **yes** |
| Input service (`/srv/input`, `events` + `ctl`) | no | **yes** |
| ESD/retry policy, bad-packet drop | queue reset only | **yes** |

The kernel keeps the I2C read because the first userland has no trap/IRQ
mapping and the vendor INT deassert is a property of the transfer end; a
later `regs` window can move the read to userland without changing the
packet queue or the driver above it.

### Data flow

```
GPIO82 level-low (GIC 67) -> kernel: ack MIS/IC, mask IE
   -> kernel I2C read: info + 1+size (+ continuation) -> packet queue
   -> user #P driver: read(#P/<node>/packet)
   -> mip_parse() -> MipEvent{id,x,y,down,key,...}
   -> In9Event{type,code,value} (input9core.h)
   -> input9core profile map + hold -> "down/move/up/hold/key"
   -> /srv/input/events -> WM/tilegrid
```

### Device nodes

Hardware side, under `#P` (the arm32 devpnp in `sys/src/9/arm/devpnp.c`):

| File | Meaning |
|---|---|
| `#P/enumerate` | unit list; touch unit by `compatible = "melfas,mms_ts"`, `reg = 0x48` |
| `#P/<node>/claim` | open is the exclusive claim; writing a name sets `owner` |
| `#P/<node>/owner` | claimant name (new) |
| `#P/<node>/class` | `touch` |
| `#P/<node>/reg`, `size` | first I2C window (bring-up/debug) |
| `#P/<node>/irq` | GIC 67 status; read returns the level/count (new) |
| `#P/<node>/packet` | one raw MIP packet per read, blocking; EOF on release (new) |
| `#P/<node>/ctl` | `reset` (rail cycle + queue reset), `rearm` (IE/IC) (extend) |

User side: the driver posts `/srv/input` with `events` (raw `In9Event`
records, one per line or binary) and `ctl` (profile, enable/disable).  The
WM binds `/srv/input` to `/dev/input`.

### Lifecycle and errors

- Claim before reset: the reset is refused while another open holds the
  unit.  Release closes the packet queue and masks the IRQ.
- The kernel packet queue is bounded (one in-flight packet plus a small
  ring); a full queue masks IE until the driver reads, so the level-low INT
  cannot storm.
- On an I2C error the kernel resets the queue and reports `error` on the
  next read; the driver re-claims and re-arms.  No firmware write, ever.
- The driver re-arms only after the vendor read to the packet end, so INT
  deassert timing is preserved.

### Tests

1. Host: `util/arm/test_touchin.c` feeds `mip_parse()` fixtures and checks
   the slot sequence (SLOT/TRACKING_ID/X/Y, BTN_TOUCH only on the 0<->1
   transition, one SYN per packet, key+touch mix); no kernel, no map.
2. QEMU virt: extend `util/arm/test_pnp.sh` with a fake touch unit and a
   packet file; the driver claims, reads one packet and prints the decoded
   `In9Event` records.
3. Goyave: the `irqdiag` image proves GPIO82 IRQ + packet read first
   (`irq selftest`, `irq` rising, packet hex); then the driver runs with
   the same parser and input9core profile.

## Plan

### 1. Physical bases and controller facts (no device)

Everything in the `0xf5......` range in the DTS is an SCI_IOMAP virtual
address.  The physical facts are in the vendor-sc tree; the diagnostic uses
these and nothing else.

| Item | Physical / register fact | Source |
|---|---|---|
| i2c1 | `0x70600000`; controller IRQ SPI 12 / GIC 44; `I2C_CTL 0x00`, `CMD 0x04`, `CLKD0/1 0x08/0x0c`, `RST 0x10`; 26 MHz APB divider `26e6/(4*f)-1` | `hardware.md:84`; `i2c-sprd.c:42-48,379-390` |
| d-gpio | `0x40280000`; 256 lines; 16 per group at `+0x80`; registers `DATA 0x00`, `DMSK 0x04`, `DIR 0x08`, `IS 0x0c`, `IBE 0x10`, `IEV 0x14`, `IE 0x18`, `RIS 0x1c`, `MIS 0x20`, `IC 0x24`, `INEN 0x28` | `__hardware-sc8830.h:254`; `gpio-eic.c:32-50` |
| EIC | `0x40210000`; 8 per group; same base registers plus `EIC_TRIG 0x28` and `EIC_*CTRL 0x40..`; not used for the source-DTS touch line | `__hardware-sc8830.h:226`; `gpio-eic.c:52-72` |
| ADI control | `0x40030000`; `CTRL0 0x04`, `CHNL_PRI 0x08`, `INT_RAW 0x10`, `RD_CMD 0x24`, `RD_DATA 0x28`, `FIFO_STS 0x2c`, `CHNL_EN 0x3c` | `__hardware-sc8830.h:474`; `adi.c:47-53` |
| ADI slave/ANA | `0x40038000`; `ANA_REGS_GLB_BASE = ADISLAVE + 0x800` (`0x40038800`) | `__hardware-sc8830.h:478,545,562` |
| ADI clocks | `AON_APB_EB0` at `0x402e0000`; `clk_adi` bit 16, `clk_i2c` bit 31 | `__sc8830_clock_tree.h:468,516`; `__hardware-sc8830.h:278` |
| touch power | `vddsim2`: PD `0x40038814` bit 3 (0x8); voltage `0x4003882c` bits 15:8 (0xff00); DTS default 1.8 V, driver 3.3 V; trim for 3.3 V = (3300-1200)/10 = 210 | `sc2723-regulators.dtsi:253`; `chip_x30g/__regs_ana_sc2723_glb.h:219,244` |
| GPIO82 | group 5 (`82/16`), bit 2 (`82%16`); base `0x40280280`; `DATA 0x00`, `MIS 0x20`, `RIS 0x1c`; level-low = `IS=1, IBE=0, IEV=0`; `IE=1`, `INEN=1`, `DIR=0`, clear `IC`; DMSK is set (1) on request and 0 on free | `gpio-eic.c:40-50,170,177,411-414`; `__hardware-sc8830.h:254` |
| GPIO clock | `AON_APB_EB0` at `0x402e0000`, `BIT_GPIO_EB BIT(3)`; `BIT_EIC_EB BIT(14)` only if EIC is used | `chip_x35/__regs_aon_apb.h:90,101`; `gpio-eic.c:652` |
| I2C1 clock | `AP_APB_EB` at `0x71300000`, `BIT_I2C1_EB BIT(9)`; AON `BIT(31)` is the AON I2C, not I2C1 | `__regs_ap_apb.h:29,50`; `__hardware-sc8830.h:432` |
| bootloader power | whether `vddsim2` is left on | **unknown; probe first** |

Conflict recorded: the generic `__sc8830_regulator_map.h:99-101` lists
`vddsim2` PD `BIT(4)` and `V_CTRL1` bits 8:9, while the SC2723 header
(`chip_x30g/__regs_ana_sc2723_glb.h:219,244`) and the rev04 DTS
(`sc2723-regulators.dtsi:253`) give PD bit 3 and `V_CTRL5` (0x4003882c)
bits 15:8.  The diagnostic uses the DTS/header values; if no ACK and no
power after that, the map is the next thing to compare on hardware.

The diagnostic enables `BIT_GPIO_EB` in `AON_APB_EB0`, `BIT_I2C1_EB` in
`AP_APB_EB`, and the ADI clock; it probes 0x48/0x20, and only after both
fail does it touch `vddsim2` (PD bit 3 and the 3.3 V trim).  No other
regulator is touched.  Before probing a new block it prints a start line,
and a data abort there is caught by `arm32touchfault()`/`gotolabel` and
printed as `touch: fault at <addr>` so a gated block cannot panic the
boot.

### Register provenance and gaps

Every access in `sys/src/9/arm/touchhw.c` has a provenance block naming the
vendor-sc source:

- I2C1 CTL/CMD/CLKD/RST and command order: `i2c-sprd.c:42-70,145-174,
  205-231,243-309,440-441`; divider `i2c-sprd.c:379-390`; I2C1 gate
  `__regs_ap_apb.h:29,50`.
- ADI RD_CMD/RD_DATA/CHNL_EN and read/write order: `adi.c:47-53,163-190,
  244-266,303-340`; clock `__sc8830_clock_tree.h:468`.
- GPIO group/register order, DMSK, input, level-low, IE/IC and clock:
  `gpio-eic.c:32-50,170,177,183-184,352,360,368,411-414,652`;
  `__regs_aon_apb.h:101`.
- vddsim2 PD/voltage: `sc2723-regulators.dtsi:253`; SC2723
  `chip_x30g/__regs_ana_sc2723_glb.h:219,244`; 50 ms
  `melfas_mms400_mod.c:128`.

**Gaps that are not settled by the sources:**

- The 10 us waits after the clock enables and after I2C reset are not in
  vendor-sc; they are kept only as a bring-up guard.
- `__sc8830_regulator_map.h:99-101` says vddsim2 PD `BIT(4)` and
  `V_CTRL1`; the board DTS and SC2723 header say PD `BIT(3)` and
  `V_CTRL5`.  The code follows the board DTS; the map conflict is
  unresolved.
- The 0x20 BT532 alternate address is from the RE/plan, not vendor-sc.
- `adi.c:244-266` writes the ANA address directly; there is no separate
  latch timing spec in the provided sources.

### What the abort guard can and cannot do

The guard is tested for real in QEMU virt with a build-only hook
(`ARM32TESTGUARD=1` guarded, `=2` unguarded; the hook is not compiled into
the goyave image):

- Unguarded read of `0x90000000` (an unmapped section) panics:
  `arm32: kernel read fault addr 90000000` then `panic: cpu0: kernel fault`.
- Guarded read and write of the same address print
  `touch: fault at 0x90000000 (read)` / `(write)`, return, the boot reaches
  `HARVEY-ARM32 RC START` and `%`, and a following 50 ms `tsleep` completes
  (`guard: sleep ok`), so the SPL and timer state are intact.
- A mapped Device address with no responder on virt (`0x10000000`) raises
  **no abort at all**; QEMU returns `0x5a5a5a5a`.  The guard cannot see a
  dead block that answers with data.

Limits, stated rather than assumed:

- On goyave the whole SC8830 windows are mapped as 1 MiB Device sections
  (`mmu.c:84,86`), so a gated block is **not** a translation fault: the
  access reaches the bus.  The test above proves the recovery mechanism,
  not that a gated block faults synchronously.
- A bus error on a read is normally reported as a precise external data
  abort, which this guard catches.  A buffered write can report an
  imprecise external abort, whose DFAR is UNKNOWN; the guard would still
  longjmp, but the printed address can be stale or wrong.  This kernel
  never sets CPSR.A (`context.S:87-91` masks only I and F), so imprecise
  aborts are taken whenever the bus reports them.
- A slave that never responds (bus hang) raises no abort; only the
  per-block start/done prints localise it.  The RK3566 NPU bring-up hit
  exactly this: with the rail off the block took the bus down and the
  fault surfaced later as an external abort with stale ESR/FAR
  (`doc/drivers/npu.md:8-15`).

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

The driver reads `1 + size` bytes in one transfer from `R0=0x02`,
`R1=0x10`; the parser receives that whole buffer.  Parse one packet:

- `info = buf[0]`; `size = info & 0x7f`; `alert = info >> 7`.
- Alert: type `buf[1]`; return an alert event (1 ESD, 2 wake), no touch.
- Touch: events at `buf[1]`, `buf[1+6]`, ... while offset < `size`; a
  packet may contain more than one event (`size` 12 = two events).
- Reject/ignore: `size < 6`, `size` not a multiple of 6, offset+6 beyond
  the supplied buffer, `id < 0` or `id >= max`, key number 0/unknown.
- `down = (b0 & 0x80) != 0`; `screen = (b0 & 0x40) != 0`; key when
  screen is clear.  Bit 5 is clear for M4HP; bit 4 is the cfgflag and is
  ignored.  A key release has `b0 = key` (no press/screen bits).

Table-driven unit test with exact M4HP bytes.  `cfgflag = 0`; slot 1 is
id 0; slot 2 is id 1; x=0x123, y=0x234, area=10, pressure=20 for the first
press.

| Case | Packet bytes | Expect |
|---|---|---|
| press slot 1 | `06 C1 21 23 34 0A 14` | id 0, x 0x123, y 0x234, down, major 10, pressure 20 |
| move slot 1 | `06 C1 21 45 56 0B 15` | id 0, x 0x145, y 0x256, down |
| release slot 1 | `06 41 21 45 56 00 00` | id 0, up, major 0 |
| key press 1 | `06 81 00 00 00 00 05` | key 1, down, no id |
| key release 1 | `06 01 00 00 00 00 05` | key 1, up, no id |
| two slots press | `0C C1 21 23 34 0A 14 C2 43 45 56 0B 15` | id 0 at 0x123/0x234, id 1 at 0x345/0x456, both down |
| two slots release | `0C 41 21 23 34 00 00 42 43 45 56 00 00` | id 0 and id 1 up |
| 8-byte press | `08 C1 21 23 34 14 0A 0B 0C` | id 0, x 0x123, y 0x234, down, pressure 20, major 11 |
| 8-byte release | `08 41 21 23 34 00 00 00 00` | id 0, up |
| 8-byte key press | `08 81 00 00 00 00 00 00 00` | key 1, down |
| alert ESD | `86 01 00 00 00 00 00` | alert type 1, no touch |
| alert wake | `86 02 00 00 00 00 00` | alert type 2, no touch |
| truncated | `03 C1 21` | no events, error/ignore |
| size > buffer | `0C C1 21 23 34 0A 14` | reject, missing second event |
| id 0 | `06 C0 21 23 34 0A 14` | reject (`id = -1`) |
| high x/y bits | `06 C1 F3 45 56 0A 14` | x 0x345, y 0xF56 |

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
3. Read `R0=0x02`, `R1=0x04` (event format) and `R1=0x06` (event size).
   Print both and the I2C error (`-1` on a failed read), choose 6 for
   format 0, 8 for format 1, and fall back to 6 when the reads fail.  Do
   not stop on an unexpected value.
4. Read `R0=0x06`, `R1=0x11` (trigger type); print it.  Default 1 is the
   INT pin.  If it is 2, poll `R0=0x06`, `R1=0x01` (event-ready) instead
   of waiting on the GPIO.
5. Enable `AON_APB_EB0` bit 3 (GPIO) before any GPIO register, with a
   short delay.  Configure GPIO 82 as level-low (`IS=1`, `IBE=0`,
   `IEV=0`, `IE=1`, `INEN=1`, `DIR=0`, set `DMSK`, clear `IC`).  The
   first diagnostic polls `MIS` bit 2 instead of routing the d-gpio
   parent through the GIC; the GIC route is the next step.  It prints
   `DATA` for the pin level and `MIS`/`RIS` for the IRQ, plus an IRQ
   counter, once a second for 10 s so a dead INT is visible.  On each
   event it prints the packet-info byte, reads `1 + size` bytes from
   `R0=0x02`, `R1=0x10` in one transfer, prints the full raw packet, and
   parses with the chosen 6/8-byte event size.  Each new register block
   has a start/done line, and a data abort is caught and printed as
   `touch: fault at <addr>`.
6. No firmware writes, no flash commands, no `#m`/keyboard in this image.
7. If touch events never arrive, the printed status/format/size/trigger
   and the raw GPIO `MIS` value make the next step measurable.  Normal
   status is 0x05; 0xA0 is the test/image sender, not a touch event.

The implemented diagnostic (`sys/src/9/arm/touchhw.c`) prints:

```
touch: i2c1 0x70600000, probe 0x48 then 0x20
touch: 0x48 ack
touch: product '...'
touch: ic id 0x..
touch: versions ....
touch: x 1024 y 600 nodes ../.. keys .
touch: ready status 0x05
touch: event format 0 (err 0) size 6 (err 0) chosen 6 trigger 1
touch: gpio clock on
touch: gpio clock ok
touch: GPIO82 level-low; 10 s level/counter:
touch: gpio82 data 1 mis 0 ris 0 irqs 0
touch: ... (once a second; data/MIS/RIS/IRQ count)
touch: raw events follow
touch: info 06 size 6 irqs 1
touch: raw 06 c1 ...
touch: event id 0 key -1 x ... y ... down 1
```

If neither address ACKs, it prints the vddsim2 read values, enables only
vddsim2 (PD bit 3, 3.3 V trim 210), waits 50 ms, retries once, and stops if
still silent.  No other regulator is touched.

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
