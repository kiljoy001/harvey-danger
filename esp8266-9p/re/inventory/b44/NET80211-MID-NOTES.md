# B44 inventory: net80211 mid-layer (action, regdomain, proto)

Extracted from the same RTOS SDK `libnet80211.a` as B43.  Each
`ieee80211_*/` directory has the Ghidra decompile with literal cells
resolved (`resolved/`), the assembly, symbols and `objdump -dr`.
Link addresses below are from the stock `esp9.elf`.

## ieee80211_action.o (431 B, 6 exports)

Dispatch registry for management action frames.  Tables are static
`.data`, one per (category, direction); the blob initialises them to
zero and the send/recv dispatcher falls back to `send_inval` /
`recv_inval` (return -1) only for unknown categories.  Categories:
3 = block ack, 7 = HT, 8 = SA query, 0x7f = vendor.

| table | entries | linked |
| --- | --- | --- |
| `ba_send_action` | 2 | 0x3ffe81a4 |
| `ht_send_action` | 1 | 0x3ffe81a0 |
| `vendor_send_action` | 1 | 0x3ffe819c |
| `sa_query_send_action` | 2 | 0x3ffe8194 |
| `ba_recv_action` | 1 | 0x3ffe8190 |
| `ht_recv_action` | 1 | 0x3ffe818c |
| `vendor_recv_action` | 1 | 0x3ffe8188 |
| `sa_query_recv_action` | 2 | 0x3ffe8180 |

`ccmp` is a 4-byte-per-field crypto ops record at 0x40265694; field
+4 is 8, the CCMP header length.  `ieee80211_recv_action` shifts the
*parse* pointer by it when frame[1] bit 0x40 is set, but passes the
original body to the handler.

## ieee80211_regdomain.o (614 B, 11 exports)

| symbol | value | meaning |
| --- | --- | --- |
| `g_wifi_nvs + 0x3fc` | 12-byte country record | default domain |
| record +0..2 | cc[3] | country string |
| +3 | min chan | also the "valid" byte checked by get_country |
| +4 | channel count | `max = min + count - 1` |
| +5 | max power | copied into the country IE |
| +8 | u32 policy | doubles as the "nvs override" flag in get_country |
| `g_ic + 0x8` | node pointer | BSS node |
| node +0x78 | u32 | 5 = country element present |
| node +0xc0 | pointer | element base; country at +0x13c, validity at +0x13f |
| `BcnEb_update` | byte | set when a country IE changes the record |
| `g_ic + 0x13c` | 12-byte record | connect-time domain |
| `g_ic + 0x4c` | 12-byte record | scan-time domain |

`ieee80211_regdomain_update(dest, ie)` copies `ie[2..4]` to the
country string, scans the `(len-3)/3` channel triplets from `ie+5`,
keeps the last triplet with `chan < 0xf` and `chan+count < 0x10`, and
commits the 12-byte record only when the minimum channel is non-zero.
It returns 1 when the record is equal or was copied, 0 otherwise.

## ieee80211_proto.o (301 B, 6 exports)

| symbol | value |
| --- | --- |
| `g_ic + 0x10` | flags: bit 0x40000 = proto attached, bit 0x400 = short slot |
| `g_ic + 0x8` | BSS node |
| node +0x4 | os_timer |
| node +0x7c | 6-byte BSSID copy |
| node +0xc0 | BSSID pointer stored by `mlme_connect_bss` |
| `g_ic + 0x18a` | byte: 6 selects the 8000 ms auth timeout |
| `.rodata2.1` | seven basic rates 2,4,11,22,12,24,48 (0.5 Mb/s) |

`ieee80211_mlme_connect_bss(bssid, p2, p3)` stores the pointer at
node+0xc0, copies six bytes to node+0x7c, calls
`ieee80211_sta_new_state(ic, 2, 0xb0)`, or with p3==0
`(ic, 3, p2 ? 0x20 : 0)`, disarms node+4, sets
`cnx_auth_timeout` on it and arms 8000 ms when `g_ic[0x18a]==6`,
1000 ms otherwise.

`ieee80211_wme_updateparams(unused, p)` walks four 6-byte records from
`p+2` and calls `ic_set_ac_param(i, p[0], p[1], p[2], p[3])`; the
sixth byte of each record is not read.  `wme_initparams` is empty.

## Remaining after B44

19 code objects at B43, 16 after this batch.  Next: `wl_chm.o`
(channel manager, 706 B), then `ieee80211_nvs.o` (1296 B), then
`ieee80211.o`/`_input`/`_output`/`_ht` and finally the state machines.
