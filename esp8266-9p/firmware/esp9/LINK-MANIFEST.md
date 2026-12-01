# Link manifest: blob-free Wi-Fi driver layer

This is the state of the link assembled by `build-esp9.sh`.  The
script renames the loose objects' sections, relinks, then greps
`build/esp9.map` for every entry below and fails if a replaced archive
member is still pulled.

## Replaced libpp members (8)

| archive member | clean-room file | report |
| --- | --- | --- |
| `libpp.a(esf_buf.o)` | `firmware/libpp/esf_buf.c` | B24 |
| `libpp.a(rate_control.o)` | `firmware/libpp/rate_control.c` | B31 |
| `libpp.a(trc.o)` | `firmware/libpp/trc.c` + `trc_tables.c` | B36 |
| `libpp.a(pp.o)` | `firmware/libpp/pp.c` | B37 |
| `libpp.a(pm.o)` | `firmware/libpp/pm.c` | B38 |
| `libpp.a(if_hwctrl.o)` | `firmware/libpp/if_hwctrl.c` | B39 |
| `libpp.a(lmac.o)` | `firmware/libpp/lmac.c` | B41 |
| `libpp.a(wdev.o)` | `firmware/libpp/wdev.c` | B42 |

`libpp.a(mac_frame.o)` is empty (B23); nothing to replace.  The two
helper objects `pp_esf.o` and `pp_lldesc.o` are ours as well.

## Replaced libnet80211 members (8 of 23 code objects)

| archive member | clean-room file | report |
| --- | --- | --- |
| `libnet80211.a(ieee80211_ets.o)` | `lib80211/ieee80211_ets.c` | B43 |
| `libnet80211.a(ieee80211_phy.o)` | `lib80211/ieee80211_phy.c` | B43 |
| `libnet80211.a(ieee80211_rfid.o)` | `lib80211/ieee80211_rfid.c` | B43 |
| `libnet80211.a(ieee80211_ie_vendor.o)` | `lib80211/ieee80211_ie_vendor.c` | B43 |
| `libnet80211.a(ieee80211_action.o)` | `lib80211/ieee80211_action.c` | B44 |
| `libnet80211.a(ieee80211_regdomain.o)` | `lib80211/ieee80211_regdomain.c` | B44 |
| `libnet80211.a(ieee80211_proto.o)` | `lib80211/ieee80211_proto.c` | B44 |
| `libnet80211.a(wl_chm.o)` | `lib80211/ieee80211_chm.c` | B45 |

Still blob: 16 net80211 code objects (see `re/inventory/b43`,
`b44`, `b45`) and all of `libphy`.

## Build

    firmware/esp9/build-esp9.sh          # build only, never flashes

The script needs the RTOS SDK at `../rtos/ESP8266_RTOS_SDK` and the
RTOS toolchain at `tools/xtensa-lx106-elf-rtos` (see
`tools/PROVENANCE.md`).  After the second link it prints either

    link check: 8 libpp and 8 net80211 members replaced

or a `link check: FAIL ...` line and exits non-zero.  The memory gate
then prints the BSS/heap headroom (floor 24 KiB unless
`ESP9_MIN_HEAP` overrides).

### Why the section renames

Loose objects bypass ldgen's archive-member placement.  libpp objects
are IRAM-resident in the blob, so their `.text.*`/`.literal.*` become
`.iram1.*`.  The net80211 objects are flash-resident in the blob, so
their `.text.*`/`.literal.*` become `.irom0.text`/`.irom0.literal`,
and `.rodata*` becomes `.rodata2*`; those are the names the base
linker script's flash rules match.

### Strong/COMMON rules seen so far

- A replacement that exports a blob COMMON symbol must define it
  strongly (`pm.c`: `app_optimize_and_debug_mac`) or the linker pulls
  the archive member to upgrade the common.
- `g_cnxMgr`, `__packed__` and `wifi_sta_rx_probe_req` are header
  artifacts provided by other members and stay undefined here.
- `wDevCtrl` is a strong definition in `wdev.c`; `lmacConfMib` and
  `lmac_dbg` are strong in `lmac.c` (the latter is pp.c's telemetry).
