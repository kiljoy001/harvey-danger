# Step 4.4 — console ring buffer and fake UDC: vendor trace

Code: `usbring_*` and `usbfake_*` in `sys/src/9/arm/usbgadget_pure.c`;
header `usbgadget.h`; host test `util/arm/test_usbgadget.c`.  Written
test-first and committed as `7fd8ffcd0`; this table is the vendor/plan
trace.

The ring buffer is our console glue (plan §9), not a vendor register
block.  The vendor's equivalent is the gadget serial circular buffer and
its request drain:

| Item | Vendor / plan | Our behaviour | Citation |
|---|---|---|---|
| Circular storage | `struct gs_buf` with `buf_buf`, `buf_size`, `buf_put`, `buf_get` | `UsbRing` with `buf`, `size`, `head`, `tail`, `used` | `vendor-usb/.../u_serial.c:86-115` |
| Allocate / clear | `gs_buf_alloc`, `gs_buf_free`, `gs_buf_clear` | `usbring_init` | `u_serial.c:148-188` |
| Put | `gs_buf_put` restricts to space, wraps, returns copied; **no dropped-byte counter** | `usbring_put` wraps, stores what fits, and adds `drop` for the remainder (plan §9) | `u_serial.c:210-245` |
| Get | `gs_buf_get` restricts to data, wraps | `usbring_get` | `u_serial.c:246-270` |
| Drain to USB | `gs_start_tx` takes data from the buffer and queues requests; PCD `start_next_request` | console proc drains only when configured (plan §9) | `u_serial.c:337-341`; `dwc_otg/dwc_otg_pcd.c:1105-1135` |
| Full policy | vendor silently truncates to space | we count the dropped bytes; no blocking, safe with locks held (plan §9) | `u_serial.c:218-228`; `usb-console.md` §9 |

The fake UDC is a test harness that runs a full enumeration without
hardware; the sequence is the vendor handler order:

| Step | Fake call | Vendor handler | Citation |
|---|---|---|---|
| Reset | `usbfake_reset` | PCD reset clears address/configuration | `dwc_otg_pcd.c` reset path; `composite.c:614-627` |
| GET_DESCRIPTOR device | `usbfake_control` | `composite_setup` `USB_DT_DEVICE`, `min(wLength)` | `composite.c:1287-1310` |
| GET_DESCRIPTOR config | `usbfake_control` | `config_desc`, `min` | `composite.c:1320-1334` |
| GET_DESCRIPTOR string 0 | `usbfake_control` | `get_string`, language 0x0409 | `composite.c:1335-1344`; `serial.c:48-58` |
| SET_ADDRESS | `usbfake_control` | `do_set_address`, `DCFG.DevAddr` | `dwc_otg_pcd_intr.c:1714-1732` |
| SET_CONFIGURATION | `usbfake_control` | `set_config`, enables EPs | `composite.c:1347-1356,629-723` |
| First bulk IN | `usbfake_bulk_in` -> `usbfake_host_read` | `start_next_request`, EP enable | `dwc_otg_pcd.c:1105-1135,1424-1480` |
| First bulk OUT | `usbfake_host_write` -> `usbfake_bulk_out` | OUT request queue | `dwc_otg_pcd.c:1121-1135` |

The test checks ring wrap/full/drop/uninitialised behaviour and the fake
sequence (reset, three descriptors, address 5, configuration 2, bulk
IN `abc`, bulk OUT `xyz`, and that bulk is refused before configuration).
It failed first with the ring/fake absent, then passed.

Deliberate deviation: the vendor buffer has no drop counter, so the
console could not report how much it lost.  The plan (§9) requires
`ndrop`; `UsbRing.drop` implements it and the test pins it.
