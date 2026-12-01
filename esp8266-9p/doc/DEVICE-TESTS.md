# Device test plan: blob-free Wi-Fi driver layer

Status: **not run**.  The board is not attached during the host-only
campaign, so nothing here has been flashed.  This is the checklist for
the first round with the ESP8266 on `/dev/ttyUSB1` (CP2102, 115200).
The stock backup and restore procedure are in `backup/BACKUP.md`;
restore the board after the round as usual.

## 0. Preconditions

- Board on the serial cable, `esptool` can read the chip id, stock
  image backed up and re-read byte-identical.
- `../rtos/ESP8266_RTOS_SDK` and `tools/xtensa-lx106-elf-rtos` present
  (see `tools/PROVENANCE.md`).
- `firmware/esp9/build-esp9.sh` prints:

      link check: 8 libpp and 8 net80211 members replaced
      memory budget: ... (heap headroom >= 24576)

  Any `link check: FAIL` is a stop: the replacement is not in the
  image (`firmware/esp9/LINK-MANIFEST.md` explains the renamed
  sections and the COMMON/strong traps).

## 1. Boot and substrate

- UART log: boot banner, `procs 8/8: uiT tiT TmrSvc sys_evt ppT cons
  srv9p il9p`, no fault dump.
- `HARVEY-ARM64` gates printed by init; memory gate green.
- 9P over TCP 564: `tools/interop9p.sh 'tcp!192.168.4.1!564'`, read
  `/version` and `/status`.
- IL on a real Harvey/9front host: `srv il!<ip>!564 esp9il9`, mount,
  read `/status`, then a scan write and AP list.

Pass: no reboot, no `WATCHDOG`/`FAULT` line, both transports answer.

## 2. Wi-Fi join (libpp lmac/wdev + net80211)

- Auto-join from `/wifi/creds`: `join-ok rssi=...`; DHCP address.
- WPA2 4-way handshake: no ARP silence after `GOT_IP` (the B39
  key-length failure mode).
- Scan: `echo scan > /wifi/ctl`, AP list non-empty, channel/RSSI sane.
- Sustained traffic: `bench9p` 60 iterations, Tread `/status` and a
  scan write; no RX stall (B21/B28 regression check).
- TX at 1/2/5.5/11 Mb/s and OFDM rates; association/rate selection
  stable (lmac rate table and `ieee80211_phy` setup).

Pass: join, DHCP, TCP/IL 9P, bench completes, no reset.

## 3. lmac (B41)

- TX/RX under a lossy AP: retries increase (`qsrc`/`qlrc`), frames are
  eventually delivered or discarded, no hang.
- TX-timeout path: pull the AP mid-TX or use a shielded setup; AC7
  discard and the timeout status clear must not wedge pp.
- 1 Mb/s long/short PLCP: `esp_wifi_set_11b_tx_plcp` interaction with
  the vendor PHY (capture if possible).
- `dbg_lmac_show` output if the console is used.

## 4. wdev (B42)

- RX ring wrap and the frontdata/extradata mirror: a frame crossing
  the buffer end must not corrupt the next frame.
- RX classes/rates: capture beacon, data, A-MSDU (`0x8e88`) and
  unknown-class frames; the accepted/dropped counts must match the
  policy branches.
- Key table: WPA2 group and pairwise keys, all 25 slots, alg-5 remap.
- RXBA with an 11n AP (if the AP allows it).
- Sniffer: `esp_wifi_set_promiscuous*`, then the
  `ProcessFiq wDevCtrl[0]!=0` path; check pp(9) messages and no leak.
- `wdev_hw_mac_reset`/`wdev_print_mac` (heap size and register
  restore) only if a diagnostic build is used; they are not on the
  station path.
- Heap headroom after boot (build gate) and under load.

## 5. net80211 replacements (B43-B45)

- **Action registry (B44)**: 11n AP block-ack/HT action frames, vendor
  action frames, protected action frame (CCMP header must be skipped),
  SA-query.
- **Regdomain (B44)**: a country IE from the AP overriding the default
  domain; channels 12/13 gated in scan; `BcnEb_update` beacon refresh.
- **Proto/WME (B44)**: four AC parameters after association; auth
  timer choice (1000 ms vs 8000 ms when `g_ic[0x18a]==6`); short-slot
  negotiation.
- **Channel manager (B45)**: scan changes the channel and returns
  home; `chm_acquire_lock` priority under a scan + connect overlap;
  RF-closed path (PM) open/close around `phy_change_channel`; the two
  channel-to-frequency bands (ch 13 vs 14).
- **Leaves (B43)**: vendor IEs on the air (ESP-NOW/SSID/manufacturer),
  mgmt frame allocation under load (type 5 vs type 4), RIFS/location
  receive in AP mode.
- `iserp_rateset` against the AP's basic-rate set.

## 6. Failure handling

- Any fault dump: keep the UART log, note the last `/status` and
  whether the 9P client was mid-request.
- A link-check failure is a host-side stop, not a device test.
- Restore stock with the backup command and verify `AT`/`AT+GMR`
  before leaving the bench.

## 7. Record

For the report of the round: image name/size, map link-check output,
`/version` text, join RSSI, bench numbers, IL/TCP client names, and
any fault dump.  Per-object expectations are in the B41-B45 reports;
the next net80211 objects are listed in `re/inventory/b43`-`b45`.
