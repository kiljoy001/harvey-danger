# B42: wdev.o — reverse engineered and replaced

## Result

`libpp.a(wdev.o)` (62,820 B, 52 exported functions) is replaced by clean-room
[wdev.c](../firmware/libpp/wdev.c)/[wdev.h](../firmware/libpp/wdev.h),
transliterated from the disassembly and Ghidra decompiles in
[inventory/b42](inventory/b42/) and cross-checked against the linked
stock image (`firmware/esp9/build/esp9.elf`, object functions at
0x4010..../0x4026....).  The object compiles with the RTOS Xtensa
toolchain and is in `EXTRA_LDFLAGS`; the host test passes.

There is no device round: the board is not attached, so this report
claims host-tested behaviour and a prepared link, not a working
station.  The device list is at the end.

## What wdev is

The MAC hardware layer of libpp: the register bank
0x3ff20000-0x3ff21fff, the RX/TX descriptor rings built once by the
ROM `lldesc_build_chain`, the FIQ dispatcher that turns
0x3ff20c20 into lmac calls and RX frames, the 25-entry key table at
0x3ff21400, the RX block-ack registers, and the sniffer.  It is the
only libpp object that both programs DMA and dispatches the MAC
interrupt.

Surface after the swap (Xtensa `nm` of our object vs the blob):

    wdev exports: identical, except the three header-artifact commons
    g_cnxMgr / __packed__ / wifi_sta_rx_probe_req, which pp.o and
    net80211 already provide (B39).
    wdev globals: wDevCtrl, NMIIrqIsOn, WdevTimOffSet,
    WDEV_INTEREST_EVENT, sniffer_enable.
    undefined: +wifi_sta_rx_probe_req (now resolved by net80211),
    -__divsi3 (only the blob's helper called it).

## Evidence: descriptor, RX header, control block

The descriptor is the spec's 12 bytes, confirmed in ProcessFiq,
`wDev_recycle_hw_rx_buf`, `wDev_Check_And_Move_hwbuf` and the init
helper: `+0` control (size 11:0, len 23:12, counter 28:24, more-frag
29, eof 30, owner 31), `+4` buffer, `+8` next.

The buffer starts with the RX header pp consumes (`rx_len()`):
`+0` len<<16 (12 bits) with flags at 12:13, `+4` flags (bit 27
aggregate), `+8` class byte + channel at bits 16..19, `+0xc` rate
byte, frame at `+0xc`.  ProcessFiq fills an esf for lmacRxDone as:

    esf+0x00 = first descriptor        esf+0x08 = descriptor count
    esf+0x0c = rx header + 0xc         esf+0x10 = rx header
    esf+0x1c = phy freq offset          esf+0x28 = 8-byte rx header
    hdr+3 = channel                     hdr+4 = TSF + WdevTimOffSet

The control block `wDevCtrl` (0x2c) is in `inventory/b42/WDEV-NOTES.md`.
The important correction to `doc/SPEC-WDEV-DMA.md` is that the linked
init helper stores chain #1's head at `wDevCtrl+0x04` and chain #3's
at `wDevCtrl+0x20`, and the embedded flag word is at `+0x08`, not
`+0x18`.  The writes at `+0x0c/+0x10/+0x14/+0x18/+0x1c` are region
pointers/zeros from the same helper (`FUN_40264980` in the linked
image).

## Evidence: registers

Every address below is a literal resolved from the object and
confirmed in the linked decompile; the register table in
`doc/SPEC-WDEV-DMA.md` §2 is extended accordingly.

| address | direction | use | evidence |
| --- | --- | --- | --- |
| 0x3ff20000 | R/W | MAC global config; low byte cleared, bit29 cleared at init | init helper/orchestrator |
| 0x3ff20004 | R/W | MAC enable bit31; hw reset drops/restores it | `wDev_Initialize`, `wdev_hw_mac_reset` |
| 0x3ff20008 | W | RX chain head | init helper |
| 0x3ff2000c | W | TX chain head, or `wDevCtrl+8` when `g_wifi_menuconfig[0]==0` | init helper, sniffer go/exit |
| 0x3ff20010 | W | 0 at init | init helper |
| 0x3ff20014 | R | HW RX queue head | ProcessFiq |
| 0x3ff2001c | R | RX link compared to the ring head | `wDev_Check_And_Move_hwbuf` |
| 0x3ff20038 | R | RX status byte | ProcessFiq, hw reset |
| 0x3ff2006c | R/W | sniffer/RX mode bits 0/1/2 and FSPI remux mask 0x707 | `wDev_Initialize`, sniffer |
| 0x3ff2007c/80/84/88 | W | RX buffer end, RX start, TX buffer end, TX start | init helper |
| 0x3ff2014c/50/54/58 | R/W | per-AC RXBA control/addr/sequence, stride -0x18 | `wDev_AddRXBA/RemoveRXBA` |
| 0x3ff20178 | R/W | bit1 at init, =2 in mac reset | `wDev_Initialize`, `wdev_hw_mac_reset` |
| 0x3ff20400/04/08/0c | R/W | TX/RF config words at init; 0x70b00/0x70c07 in ForceAck6M | `wDev_Initialize`, `wDevForceAck6M` |
| 0x3ff20800/04 | R/W | RX mode pair, crypto conf, sniffer go/exit | `wDev_Crypto_*`, sniffer |
| 0x3ff20808 | W | 0 at init | `wDev_Initialize` |
| 0x3ff2080c | R/W | key-present bitmap (25 bits) | key entry |
| 0x3ff20c00 | R | free-running MAC count | `lmacMSDUAged`, ProcessFiq |
| 0x3ff20c14 | R/W | option bits at init | `wDev_Option_Init` |
| 0x3ff20c18 | R/W | FIQ status/ack (saved/restored) | ProcessFiq |
| 0x3ff20c1c | R | RX-done status bit2 | ProcessFiq |
| 0x3ff20c20 | R | FIQ status word | ProcessFiq |
| 0x3ff20c24 | W | status ack | ProcessFiq |
| 0x3ff20c28/2c/30/34/38/3c/40/44 | R/W | BSSID/own-MAC pairs and filters | `wDev_SetBssid/SetRxPolicy` |
| 0x3ff20c48/4c/50/54/58/5c/60/64 | R/W | own MAC pairs and filters | `wDev_SetMacAddress` |
| 0x3ff20c68/6c/70/74/78 | R/W | MAC timing/RX control/reset | `wDev_Option_Init`, ProcessFiq, mac reset |
| 0x3ff20c84 | R | TX completion: AC 8:11, code 16:23, result 28:31 | ProcessFiq |
| 0x3ff20c88/90/94 | R/W | option/sniffer and clock bits | `wDev_Option_Init`, sniffer |
| 0x3ff20dc0..dc4 - ac*0x18 | W | per-AC backoff/duration and transmit enable | `wDev_EnableTransmit`, lmac |
| 0x3ff20e04 | R | TX rate/retry status | ProcessFiq |
| 0x3ff21400 + slot*0x28 | R/W | key table (25 slots) | key entry |
| 0x3ff21000-0x3ff210d0 | R/W | MAC timers 0/1, beacon TSF, TBTT | MacTim*, beacon |

`wDev_EnableTransmit` is exactly the disassembly: the backoff goes to
`0x3ff20dc0 - ac*0x18` bits 12..21 (masked 0x3ff), then bits 31:30
of `0x3ff20dc4 - ac*0x18` are set; the `aifs` argument is ignored.

## Bugs and quirks found while transcribing

1. **`ppRecycleRxPkt` dropped wdev's argument.**  The blob calls
   `wDev_recycle_hw_rx_buf(node)` (a2 still holds the node) before
   `esf_buf_recycle(node,7)`.  Our pp.c called it with no argument.
   Fixed (`firmware/libpp/pp.c`); latent while wdev was the blob.
2. **Heap overflow in `wdev_hw_mac_reset`/`wdev_print_mac`.**  Both
   call `_heap_caps_malloc(0x169, 2, ...)` but store 0x169 *words*
   (0x5a4 bytes: 0x77+9+0xc+0x96+0x47).  We allocate `0x169*4` and
   note the divergence; the blob corrupts its heap when either runs.
   The functions are diagnostics, not on the station path.
3. **The 0x3ff2000c init quirk.**  When `g_wifi_menuconfig[0]==0`,
   the blob writes the *address* `wDevCtrl+8` (linked literal
   0x40264970 = 0x3ffea630), not a chain pointer.  Reproduced.
4. **Sign-extended `movi.n` constants.**  Ghidra's listing renders
   `movi.n a3,-4` as `0xfc`; the frame-length mask is
   `0xfffffffc`.  The object dump's `-4` and the linked decode agree;
   the host test caught the difference (0x300-byte frame).
5. **`RxNodeNum` is not an exact popcount.**  The blob's mask chain
   (`0xdb6db6db/0x49249249/0xc71c71c7`) then folds >63 by
   `(v>>6)+(v&63)`; 0x7d and 0x7f both return 7.  Reproduced.
6. **`wDev_Get_Next_TBTT` adds a fixed `BcnInterval`** to
   `BcnSendTick` until it is ahead of the TSF; it does not recompute
   from the interval each pass.  Reproduced.
7. **`esp_wifi_get_promiscuous_len_filter` returns the same global
   (the minimum) in both outputs.**  Reproduced.
8. **RX timeout bits 24..27** index AC 8..11 past lmac's 8-slot table
   (B41); our wdev drives the same AC registers for them.
9. **Sniffer RX path.**  The `wDevCtrl[0] != 0` ProcessFiq branch
   walks the TX chain and posts 0x14-byte `pp_post(9)` messages with
   per-subframe lengths.  It is implemented to the register/copy
   shape but only its entry conditions are host-tested; the firmware
   never enables the sniffer (no `esp_wifi_set_promiscuous` caller).

## Host tests

`test/test_wdev.c` stubs the register bank (0x3ff20000-0x3ff21fff),
the heap, the ROM chain builder, esf_rx_buf_alloc, pp_post and lmac,
and checks:

- `wDev_Option_Init` register equations (c88/c90/c94/e08/c68/c6c/c14),
- `wDev_EnableTransmit` per-AC window and 10-bit backoff,
- `wDev_SetMacAddress`/`SetBssid`/`SetRxPolicy` for both interfaces,
- key insert/get round-trip (MAC, keyid, bit24, alg 2 and the alg 5
  remap), key bitmap, `wDev_remove_KeyEntry`,
- crypto conf/disable, RXBA, promiscuous filters and length clamps
  (including the min/min read-back), payload enable,
- TBTT/MacTim/ForceAck6M,
- initialization: two `lldesc_build_chain` calls with the blob's
  arguments, the 0x7c..0x88 window writes, the RX free bitmap, the
  TX head,
- descriptor Set/Clear, `wDev_hwbuf_cnt`, `RxNodeNum`,
  `wDev_Check_And_Move_hwbuf`,
- ProcessFiq TX completion dispatch (AC, result, rate byte),
- ProcessFiq RX ring: single- and two-descriptor frames (esf fields,
  count, held refcount), unknown-class drop, descriptor re-arm,
- sniffer go/exit register sequence and `wdev_set_sniffer_addr`.

`WDEV: ALL PASS`.

## Device-test list (board not attached)

1. First link: boot `procs 8/8`, station join, DHCP, TCP and IL 9P.
   `wDev_Initialize` runs before the first FIQ, so a bad ring shows up
   as a boot stop.
2. RX at every rate and both aggregation modes: the class table
   (`c==0/0x32/0xf5`, rate nibble 0/4/8, `0x8e88` A-MSDU check) can
   only be finished with a monitor capture.
3. The breakpoint/`g_ic[0x141]`/`g_ic[0x160]` policy branches: confirm
   which frames the station is supposed to accept in each opmode.
4. RX ring wrap and the `frontdata`/`extradata` mirror copy with a
   frame that crosses `extradata` (the blob's circular buffer).
5. `wDev_hw_mac_reset`/`wdev_print_mac` (heap size and register
   restore); `wdev_dbg_reg` output on the console.
6. Sniffer: `esp_wifi_set_promiscuous*` + the ProcessFiq
   `wDevCtrl[0]!=0` path (subframe length table, pp_post(9) payload).
7. Key table: all 25 slots, group keys (alg 5 remap, slot type 3), and
   the per-interface bitmaps under a WPA2 4-way handshake.
8. Block-ack (`wDev_AddRXBA/RemoveRXBA`) with an 11n AP.
9. TX timeout bits 24..27: whether the hardware sets them.
10. Baseline heap headroom (the build gate) with wdev.o linked.

## Files

- `firmware/libpp/wdev.c`, `wdev.h`; `firmware/libpp/test/test_wdev.c`,
  `test/wdev_host.h`.
- `firmware/esp9/Makefile`, `build-esp9.sh`,
  `components/freertos/{wdev,lmac}.c/.h` symlinks.
- `firmware/libpp/pp.c` (`wDev_recycle_hw_rx_buf(node)`,
  host-test `lmac_dbg` definition).
- `re/inventory/b42/` (object disassembly with relocations, resolved
  Ghidra decompiles, literals, symbols, linked-image decompiles).
