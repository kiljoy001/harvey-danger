# lib80211 (clean-room, first objects)

The first clean-room pieces of the closed `libnet80211.a` (RTOS SDK),
written only against the disassembly and Ghidra decompiles in
`../../re/inventory/b43/`; see `../../re/B43-NET80211.md` for the
surface inventory and the remaining order.

## Contents

- `net80211.h` - shared declarations: the blob's `g_ic` softc and
  `g_wifi_nvs` pointer (both still defined by the blob), plus the
  prototypes of the four replaced objects.
- `ieee80211_ets.c` - `ieee80211_getmgtframe`: management-frame
  allocator over `esf_buf_alloc` (type 5 under 0x41 bytes, type 4
  above; 16-bit length truncation).
- `ieee80211_phy.c` - `ieee80211_setup_ratetable`,
  `ieee80211_phy_init`, `ieee80211_phy_type_get`: the 11b/11g rate
  first-bytes and the g_ic phy/mode offsets.
- `ieee80211_rfid.c` - the ten RIFS/location-receive entry points:
  g_ic+0x154 callback and WDEV 0x3ff2006c bit 22, gated on the nvs
  mode byte.
- `ieee80211_ie_vendor.c` - the six ESP vendor-IE builders
  (`dd <len> 18 fe 34 <type> <subtype> ...`).
- `ieee80211_action.c` - the management-action dispatch registry
  (categories 3/7/8/0x7f, send/recv tables, protected-frame parse
  shift through `ccmp+4`).
- `ieee80211_regdomain.c` - the 12-byte country record, channel
  ranges, active-scan cap, country IE builder and updater.
- `ieee80211_proto.c` - proto attach flags/callback, short slot,
  `iserp_rateset`, WME parameter push and `mlme_connect_bss`.
- `ieee80211_chm.c` - the channel manager (`wl_chm.o`): gChmCxt,
  channel-to-frequency, the RF-closed/open sequence, the two op
  timers and the lock/callback protocol.

## Scope limits

- `g_ic` (0x1b0 bytes in the RTOS build) and `g_wifi_nvs` remain
  blob-owned.  The four objects only read/write the offsets cited in
  B43.
- The rate tables are compacted to the bytes these functions read;
  the rest of the blob's 16-byte records is not copied.
- The `esp_wifi_*` rfid wrappers use `vPortETSIntrLock/Unlock`
  instead of the blob's `rsil`/`wsr`.

## Host test

    cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
      -o /tmp/test_n11 ieee80211_ets.c ieee80211_phy.c \
      ieee80211_rfid.c ieee80211_ie_vendor.c test/test_net80211_small.c
    /tmp/test_n11
    cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
      -o /tmp/test_n11mid ieee80211_action.c ieee80211_regdomain.c \
      ieee80211_proto.c test/test_net80211_mid.c
    /tmp/test_n11mid
    cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
      -o /tmp/test_n11chm ieee80211_chm.c test/test_net80211_chm.c
    /tmp/test_n11chm

Expected: `NET80211-SMALL: ALL PASS`, `NET80211-MID: ALL PASS` and
`NET80211-CHM: ALL PASS`.
