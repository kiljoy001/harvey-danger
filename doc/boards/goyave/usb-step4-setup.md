# Step 4.2 — USB setup-request state machine: vendor trace

Code: `sys/src/9/arm/usbgadget_pure.c` (`usbgadget_setup`), header
`usbgadget.h`, host test `util/arm/test_usbgadget.c`.  Written test-first
and committed as `275a81dd1`; this table is the vendor trace the code and
test implement.

The gadget's setup handling is split: the composite/PCD answers standard
device requests, the function (`f_acm`) answers CDC class requests.

| Request | bmRequestType | Vendor handler | Our action / state | Vendor citation |
|---|---|---|---|---|
| GET_DESCRIPTOR device | `0x80` | `composite_setup`, `USB_DT_DEVICE`: `bMaxPacketSize0 = ep0->maxpacket`, `value = min(wLength, sizeof desc)` | build 18-byte device descriptor, truncate to `wLength` | `vendor-usb/.../composite.c:1287-1310` |
| GET_DESCRIPTOR config / other-speed | `0x80` | `USB_DT_CONFIG` / `USB_DT_OTHER_SPEED_CONFIG` -> `config_desc`, `min(wLength, value)` | build 75-byte config, HS/FS variant, truncate | `composite.c:1320-1334` |
| GET_DESCRIPTOR string | `0x80` | `USB_DT_STRING` -> `get_string(wIndex, wValue & 0xff)`, `min` | index 0 language `0x0409`; 1..3 string; other stalls | `composite.c:1335-1344`; `serial.c:48-58` |
| GET_DESCRIPTOR qualifier | `0x80` | `USB_DT_DEVICE_QUALIFIER` -> `device_qual`, `min` | 10-byte qualifier | `composite.c:1311-1319` |
| SET_CONFIGURATION | `0x00` | `set_config(cdev, ctrl, wValue)`; 0 unconfigures, the config value selects | accept 0 or `UsbConfigValue` (2); other stalls | `composite.c:1347-1356,629-723` |
| SET_ADDRESS | `0x00` | `do_set_address`: `DCFG.DevAddr = wValue`, status phase | store `address = wValue & 0x7f` | `dwc_otg/dwc_otg_pcd_intr.c:1714-1732` |
| GET_STATUS / CLEAR_FEATURE / SET_FEATURE | `0x80`/`0x00` | dispatch -> `do_get_status`, `do_clear_feature`, `do_set_feature` | GET_STATUS two zero bytes; SET/CLEAR accepted | `dwc_otg_pcd_intr.c:1878-1895,1480,1558,1669` |
| SET_INTERFACE | `0x01` | `do_gadget_setup` | accept alt 0; other stalls | `dwc_otg_pcd_intr.c:1893-1897` |
| SET_LINE_CODING | `0x21` | `acm_setup` case; requires 7 bytes and `wIndex` = control interface | copy 7 bytes to state; wrong length/index stalls | `f_acm.c:340-372` |
| GET_LINE_CODING | `0xa1` | `acm_setup` returns the stored 7 bytes | copy state to reply | `f_acm.c:374-383` |
| SET_CONTROL_LINE_STATE | `0x21` | `acm_setup` stores `wValue` (DTR/RTS) | store `dtr = wValue & 1` | `f_acm.c:384-393` |
| Unknown class request | any class | `acm_setup` returns `-EOPNOTSUPP` (stall) | stall | `f_acm.c:340-407` |
| Short `wLength` | any IN | every descriptor path does `min(wLength, size)` | reply truncated to `wLength` | `composite.c:1287-1344` |

The test checks each row (device/config/string/qualifier/other-speed,
address, configuration 0/2, line coding length/index, DTR, unknown class,
short `wLength`).  `test_usbgadget` failed first with `usbgadget_setup`
absent, then passed.
