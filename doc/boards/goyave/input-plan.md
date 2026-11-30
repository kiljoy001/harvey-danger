# goyave input plan: a shell with only the screen

Status: the ARMv7 goyave kernel boots to the rc `%` prompt on the panel; the
UART is not attached and the screen is the only I/O.  This plan gets input
into rc in increasing order of risk.  Nothing here is implemented yet.

## What the hardware offers

Facts below are from the packed stock DTB
(`ports/goyave/upstream/fw/stock.dtb`, entries 2/3/4) and
`ports/goyave/docs/hardware.md`.

### Buttons

| Item | Detail |
|---|---|
| Keypad controller | `keypad@f5208000`, `sprd,sci-keypad` (DTS uses the SCI_IOMAP VA; resolve `SPRD_KEYPAD_PHYS` in the vendor `__hardware-sc8830.h` before register access) |
| Matrix | 2 rows x 3 columns |
| Keys in DTS | volume down (code 0x72), volume up (0x73), volume up alias, home (0x66) |
| IRQ | DTS `interrupts = <0 0x24 0>` = SPI 36, GIC ID 68 |
| Extra home key | GPIO 113 (docs), separate from the matrix |
| Power key | PMIC SC2723; not a keypad node, and the PMIC is not driven yet |

The keypad is the lowest-risk input source: it needs one small MMIO driver
and no I2C, touch protocol, drawing or USB stack.

### Touch

| Item | Detail |
|---|---|
| Controller | Melfas MMS-449 (`melfas,mms_ts`) at I2C1 address 0x48 |
| Bus | `i2c1` physical `0x70600000` (DTS `i2c@f536c000` is the VA); no I2C master driver in the arm port yet |
| IRQ | DTS `interrupts = <0 0x0c 0>` = SPI 12, GIC ID 44 |
| Panel | max 1024x600; calibration `0 1 0 -1 0 1` (landscape) |
| Driver reference | vendor `drivers/input/touchscreen/mms_ts.c` |
| GPIOs | DTS `gpios`, `tsp_vendor_1/2` use GPIO controller phandle 0x34 (`gpio@f5220000`, 256 lines); resolve the physical GPIO block first |

Touch is needed for an on-screen keyboard, but it is a much larger step: I2C
master, MMS-449 protocol, IRQ/GPIO handling, then a drawing/hit-test layer.

### USB

`usb` is a DWC OTG core at `0x20200000` (`sprd,usb`), not xHCI.  The vendor
driver is gadget-oriented; host mode needs the PHY, VBUS, ID pin and PMIC
work, and the arm port has no USB host or HID stack.  A USB keyboard is the
last option, not the first.

### Display

The console is text on the bootloader's 1024x600 RGB565 framebuffer at
`0x9eef4000` (see `arm32conswrite`/`fbputc`).  There is no draw device
(`#i`) or window system in the arm port, so an on-screen keyboard must
either draw directly into the framebuffer or grow a small console/UI layer.

## What Harvey 32-bit already has

- `devcons` (`#c`) owns the console key path: `addkbdq(Queue *, int)` attaches
  a raw input queue, and `kbdputc()`/`consinput()` feed it.  The goyave
  `consoleuartpoll()` already uses `addkbdq()` for UART input.
- A driver can create a `Queue`, call `addkbdq(q, -1)`, and inject ASCII (or
  raw keycodes through `kbdputc`) without touching the UART path.
- `devmouse` (`#m`) exists in `sys/src/9/port/devmouse.c` with
  `mousetrack(dx, dy, buttons, msec)`, but it is not in the arm `devtab[]`
  and there is no touch driver.
- There is no input/event framework beyond the console kbd queue; no
  virtio-input, USB HID, evdev or `/dev/input`.

## Options and recommendation

1. **Buttons as a command menu (first).**  Read the keypad, map volume
   up/down to "previous/next command" and home to "run".  This gives a
   usable shell without touch or USB.  A small character picker can follow
   (up/down cycles a letter group, home commits), but arbitrary typing is
   slow.
2. **Touch + on-screen keyboard (second).**  The natural end state: draw a
   keyboard in the framebuffer, hit-test touch, inject ASCII into the
   console queue.  Requires I2C, MMS-449, touch calibration and a minimal
   draw/UI layer.
3. **USB OTG keyboard (last).**  Only if host mode is proven on this board;
   it needs the DWC OTG host driver, PHY/VBUS/PMIC setup and a HID stack.
   Do not block the shell on it.

Recommended minimal path to "type into rc": **buttons -> command menu** now,
then **touch -> on-screen keyboard**.  The command menu should also offer a
few canned operations (`ls /bin`, `cat /boot/rcmain`, `ps`, `date`, `mount`,
`echo`), so the shell is useful before arbitrary typing exists.

## Steps, each tested in QEMU first

### 1. Console injection plumbing (QEMU only)

- Add a small input-injection API (`inputinject(char *s)`) that writes into a
  kbd queue attached with `addkbdq`.
- Add a QEMU-only test source (`ARM32TESTINPUT=1`) that runs a kproc/timer
  and injects `echo hello\nls /bin\n` after rc starts.
- Verify on `virt`: rc executes the commands and prints their output.
- No tablet flash for this step.

### 2. Keypad driver -> command menu (smallest first flash)

- Resolve the physical keypad base and IRQ; enable its clock; read the 2x3
  matrix, debounce and autorepeat; map volume up/down/home.
- Inject a menu: volume up/down moves the selection on a status line, home
  runs the selected command.
- QEMU: reuse the step-1 fake-input path; a `keypadinject(row, col)` call
  drives the same state machine, so the menu logic is tested without hardware.
- Tablet: flash the minimal image; the screen must show the menu and run a
  command.  This is the first input flash.
- Fallback if the keypad register block is unclear: use the GPIO home key
  (GPIO 113) alone as Enter, and add volume keys after the keypad is understood.

### 3. Power key (optional)

- SC2723 PMIC power key -> Enter or `^C`; this needs PMIC access (I2C/ADI)
  and is not required for the first menu.
- QEMU: no PMIC; use fake events to test the mapping only.

### 4. Touch -> `#m` / pointer events

- Add the `sprd,i2c` master at `0x70600000`, then MMS-449 at 0x48, using the
  vendor `mms_ts.c` as the protocol reference; handle reset/IRQ GPIOs.
- Route events to `mousetrack()` and add `&mousedevtab` to `config.c`; expose
  `#m` for a UI client.
- QEMU: `-device virtio-tablet-device` (or a fake I2C device) to test the
  event path; the current kernel has no virtio-input driver, so the first
  version can use a fake I2C/event source selected by a test config.
- Tablet: touch coordinates on the panel; check calibration.

### 5. On-screen keyboard

- Draw keys directly in the framebuffer (a small text/box layer), hit-test
  touch, and inject ASCII into the console queue.  No `#i`/draw device needs
  to exist for the first version.
- QEMU: fake framebuffer + virtio-tablet/fake events; verify typing `echo
  hello` and running it.
- Tablet: type a command and read rc output on the screen.

### 6. USB OTG keyboard (only if needed)

- DWC OTG host, PHY/VBUS/ID, PMIC, HID boot protocol; QEMU `-device
  usb-kbd` with a USB host controller would be the test, but the arm port has
  no host stack.  Treat as a separate project.

## Risks

- **Screen-only debugging.**  A fault hides the log; keep the diagnostic
  build (`ARM32DIAG=1`, optionally `ARM32DIAGSPIN=1`) and add a small
  on-screen status/log line before relying on input.
- **Physical-vs-VA confusion.**  Every `0xf5......` address in the vendor DTS
  is an `SCI_IOMAP` VA.  Find `SPRD_KEYPAD_PHYS`, the GPIO block physical
  base and the I2C physical base in `__hardware-sc8830.h` before touching a
  register.  The AON mapping is not a constant offset.
- **Clocks/regulators.**  The keypad, I2C and touch blocks may be gated; the
  bring-up must enable the APB/AON clocks.  The PMIC is needed for VBUS only
  in the USB case.
- **Interrupt numbering.**  DTS `interrupts` are SPI numbers; add 32 for the
  GIC ID (keypad 68, touch 44).
- **Input queue ownership.**  The UART poll already owns a kbdq; use one
  queue or merge, and avoid echoing raw matrix codes into rc.
- **Framebuffer text console.**  The console scrolls by copying the
  bootloader framebuffer; an on-screen keyboard must not fight the scroll.
  A separate status area or a small redraw loop is safer.
- **Touch calibration/accuracy.**  MMS-449 reports a raw grid; the documented
  landscape transform is `0 1 0 -1 0 1`.
- **USB host uncertainty.**  No evidence yet that the DWC OTG port can do
  host mode with this PMIC/board; keep it last.

## Smallest first flash

The smallest useful image is step 2: keypad driver + command menu, no touch,
no USB, no drawing layer.  It uses the existing `KERNEL` boot image path and
the current `util/arm/mkbootimg.py` pipeline.  Acceptance:

- the tablet boots to `%` with the menu on the screen;
- volume up/down moves the menu, home runs `echo hello` and `ls /bin`;
- rc output is visible on the screen.

After that, touch and the on-screen keyboard are the path to arbitrary typing.
