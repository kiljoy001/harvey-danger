# B43 inventory: libnet80211 (RTOS SDK)

RTOS SDK `components/esp8266/lib/libnet80211.a` (the peer of the
libpp archive used in B23-B42).  30 members.  `members.csv` is the
machine output (text bytes = named `.text*` function sizes; empty =
no defined symbols and no text).  Nine members carry commands, the
rest are code with the usual `g_cnxMgr` / `__packed__` /
`wifi_sta_rx_probe_req` header commons.

## Members

| object | text | undef | exports | layer / note |
| --- | ---: | ---: | ---: | --- |
| ieee80211_api.o | 12185 | 102 | 96 | SDK `esp_wifi_*` entry points; top of the layer |
| ieee80211_output.o | 8159 | 31 | 21 | TX path |
| ieee80211_sta.o | 5959 | 70 | 11 | station state machine |
| wl_cnx.o | 4841 | 80 | 32 | connection manager (g_cnxMgr) |
| ieee80211_hostap.o | 4535 | 65 | 6 | SoftAP |
| ieee80211_input.o | 3936 | 18 | 17 | RX path |
| ieee80211_scan.o | 2751 | 48 | 20 | scan |
| ieee80211_supplicant.o | 2711 | 26 | 63 | WPA supplicant glue |
| ieee80211_ht.o | 1235 | 24 | 14 | 11n |
| ieee80211_nvs.o | 1296 | 25 | 21 | nvs config |
| ieee80211_power.o | 1294 | 8 | 13 | power save |
| ieee80211_action_vendor.o | 1025 | 10 | 10 | vendor action frames |
| ieee80211.o | 898 | 20 | 7 | core |
| ieee80211_crypto.o | 820 | 9 | 7 | crypto dispatch |
| ieee80211_crypto_ccmp.o | 814 | 6 | 3 | CCMP |
| wl_chm.o | 706 | 15 | 10 | channel manager |
| ieee80211_regdomain.o | 614 | 7 | 11 | regulatory |
| ieee80211_ie_vendor.o | 432 | 1 | 6 | ESP vendor IEs |
| ieee80211_action.o | 431 | 1 | 6 | action frame registry |
| ieee80211_proto.o | 301 | 10 | 6 | protocol setup |
| ieee80211_rfid.o | 241 | 2 | 10 | RIFS/location receive |
| ieee80211_phy.o | 157 | 1 | 3 | phy type + rate tables |
| ieee80211_ets.o | 63 | 1 | 1 | mgmt frame allocator |
| ieee80211_crypto_tkip.o | 0 | 2 | 0 | empty of definitions |
| ieee80211_crypto_wep.o | 0 | 0 | 0 | empty |
| ieee80211_hwmp.o | 0 | 0 | 0 | empty |
| ieee80211_mesh.o | 0 | 0 | 0 | empty |
| ieee80211_mesh_quick.o | 0 | 0 | 0 | empty |
| ieee80211_node.o | 0 | 0 | 0 | empty |
| if_eagle.o | 0 | 0 | 0 | empty |

Seven members have no definitions; 23 carry code.

## Data used by the first replacements (link addresses from the stock image)

| symbol | value / size | evidence |
| --- | --- | --- |
| `g_ic` | 0x3ffe9b9c, **0x1b0 bytes** (not B3's 1704) | `nm -S` of esp9.elf |
| `g_wifi_nvs` | 0x3ffe81bc, 4-byte pointer | same; first byte is the mode (1 STA, 2/3 AP) |
| g_ic+0x14 | u8 rate count; +0x15.. per-rate first bytes | `ieee80211_setup_ratetable` |
| g_ic+0x64..0x67 | u8 mode/phy bytes | `ieee80211_phy_init` |
| g_ic+0x84 | u32, bit 0x8000 = HT | `ieee80211_phy_type_get` |
| g_ic+0x154 | callback pointer | `ieee80211_rfid_*` |
| g_ic+0x163/+0x164 | u8 phy bytes | `ieee80211_setup_ratetable` (base is g_ic+0x100, offsets 0x63/0x64) |
| 0x3ff2006c bit 22 | RIFS/location receive enable | `ieee80211_rfid_locp_recv_open/close` |

## Replaced in this step

`ieee80211_ets.o`, `ieee80211_phy.o`, `ieee80211_rfid.o`,
`ieee80211_ie_vendor.o` — see `re/B43-NET80211.md` and the
`ieee80211_*` subdirectories here (Ghidra decompiles, assembly,
`words.csv`-resolved literals, and `objdump -dr`).

## Remaining order

The four leaves above have no upward dependencies except `g_ic`,
`esf_buf_alloc` and libc.  The next natural targets, in dependency
order, are `ieee80211_proto.o` and `ieee80211_action.o` (action
registry over ccmp), then `ieee80211_regdomain.o` and `wl_chm.o`
(channel/regulatory state), then `ieee80211_nvs.o` (config), and only
then the big state machines (`ieee80211.o`, `_input`, `_output`,
`_sta`, `wl_cnx`, `_hostap`, `_api`).
