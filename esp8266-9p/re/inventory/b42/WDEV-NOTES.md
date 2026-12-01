# B42 inventory: wdev.o (libpp)

Extracted from the RTOS SDK `libpp.a` (SHA-256 of the archive used here:
`48abb3ad99ca54a2d3e6648fb7921960cb4cd416329f6c55de5447b80fdeff77`,
member `wdev.o` `f86c6c8643f3a4135ef188009ab2317cce50311e010309cf48fc6d4298c57bf2`).
62,820 bytes; 53 real functions (52 exported plus the file-local init
helper `FUN_00010950`) plus three junk commons
(`g_cnxMgr`, `__packed__`, `wifi_sta_rx_probe_req`, cf. B39).
Disassembly: `wdev-objdump.txt` / `wdev-objdump-r.txt`; each
`name_address.c` is the Ghidra 12.2 decompile with literal cells
resolved from the object (`literals.csv`); `linked-*.c` are the same
functions decompiled from the linked stock build
(`firmware/esp9/build/esp9.elf`, symbols at 0x4010..../0x4026....) to
resolve sign-extended `movi.n` constants and confirm the data
addresses.

## Surface

- 52 exported functions (see `wdev-exports.txt`), the control
  COMMON `wDevCtrl` (0x2c), and the data symbols `NMIIrqIsOn`,
  `WdevTimOffSet`, `WDEV_INTEREST_EVENT` (0x2c8803), `sniffer_enable`.
- 28 undefined symbols: the ROM chain builder `lldesc_build_chain`,
  heap/log/timer helpers, `g_ic`, `g_wifi_menuconfig`,
  `ieee80211_ethbroadcast`, `chm_get_current_channel`,
  `phy_get_bb_freqoffset`, `esf_rx_buf_alloc`, `pp_post`, and six
  lmac entry points (`lmacRxDone`, `lmac_set_status`,
  `lmacProcessTxSuccess/RtsError/CtsTimeout/AckTimeout/TxError`).

## What wdev is

The MAC hardware layer: its register bank 0x3ff20000-0x3ff21fff,
the RX/TX descriptor rings built once at init by the ROM
`lldesc_build_chain`, the FIQ dispatcher that turns the status word
at 0x3ff20c20 into lmac calls and RX frames, the key table at
0x3ff21400, the RX block-ack registers, and the sniffer.

## Private state (sections from `wdev-size.txt`, linked addresses from `esp9.map`)

| symbol | size | linked | use |
| --- | --- | --- | --- |
| `wDevCtrl` | 0x2c | 0x3ffea628 | control block (below) |
| `hwtxrxbuf` | 4 | 0x3ffea614 | descriptor/buffer arena base |
| `rxbufbit` | 4 | 0x3ffea608 | descriptor-free bitmap |
| `frontdata` | 4 | 0x3ffea60c | RX buffer area start |
| `extradata` | 4 | 0x3ffea610 | RX mirror start (wrap) |
| `MacTimerCb` | 8 | 0x3ffea5fc | FIQ bit27/26 callbacks |
| `BcnSendTick` | 4 | 0x3ffea604 | TBTT accumulator |
| `wDev_sniffer_min_len_filter` | 4 | 0x3ffea5f8 | sniffer min |
| `NMIIrqIsOn` | 1 | 0x3ffea618 | FIQ nesting counter |
| `WdevTimOffSet` | 8 | 0x3ffea620 | TSF offset (low word used here) |
| `wDev_sniffer_max_len_filter` | 4 | 0x3ffe81f8 | 0x5dc |
| `wDev_sniffer_payload_data_len` | 4 | 0x3ffe81fc | 0x70 |
| `BcnInterval` | 4 | 0x3ffe8200 | 0x19000 |
| `g_sniffer_filter` | 4 | 0x3ffe8204 | 5 |
| `sniffer_enable` | 4 | 0x3ffe8208 | 0 |
| `WDEV_INTEREST_EVENT` | 4 | 0x3ffe820c | 0x2c8803 |

### wDevCtrl

| off | use | evidence |
| --- | --- | --- |
| +0x00 | u8, sniffer/init flag | ProcessFiq, go/exit sniffer |
| +0x04 | RX ring head (lldesc chain #1) | init helper, Check_And_Move |
| +0x08 | embedded RX control word (bits 2/31/30/29 at init) | init helper |
| +0x0c/+0x10 | zeroed at init | init helper |
| +0x14/+0x18/+0x1c | RX/TX region pointers (linked to chain outputs) | init helper |
| +0x20 | TX chain head (lldesc chain #3) | init helper, ProcessFiq |
| +0x24/+0x28 | per-interface key bitmaps | Insert/Remove key |

The B4 spec's +0x08/+0x18 chain descriptions are superseded by the
actual linked writes: chain #1's head goes to +0x04, chain #3's to
+0x20, and the flag word is +0x08 (not +0x18).  See B42-WDEV.md.

## Descriptor and RX header (confirmed against the ROM-built chains)

12-byte descriptor: +0 control (`size` 11:0, `len` 23:12, counter
28:24, more-frag 29, eof 30, owner 31), +4 buffer pointer, +8 next.
The buffer begins with an 8-byte RX header used by ProcessFiq/pp:

| off | use |
| --- | --- |
| +0x00 | len<<16 (12 bits) and flags at 12:13 |
| +0x04 | RX flags (bit27 aggregate, 0x80/0x7f rate class) |
| +0x08 | byte: class (0/0x32/0xf5 accepted); bits 16..19 channel |
| +0x0c | byte: rate (low nibble class, high nibble coding) |
| +0x10 | frame header starts at +0x0c |

## Key entry (25 slots, stride 0x28 at 0x3ff21400)

word0 = MAC[0..3]; word1 = MAC[4..5] | ifidx&1 <<24 | keyid<<30 |
extra<<16 | alg<<18 | slottype<<21; key bytes at +8; present bit in
0x3ff2080c.  `wDev_Get_KeyEntry` decodes it back (alg 5 when the
stored alg is 1 and the "extra" field is 1).

## FIQ status words

| address | role |
| --- | --- |
| 0x3ff20c18 | FIQ status/ack (saved and restored) |
| 0x3ff20c20 | FIQ status word (bit31 NMI/timer, 27/26 callbacks, 19:16/15:12 TX, 3/2 NOW, 8/2 RX-done, 8 RX ring, 29 pp_post(12), 20/28 asserts) |
| 0x3ff20c24 | status ack |
| 0x3ff20c84 | TX completion word: AC at 8:11, result at 28:31, code at 16:23 |
| 0x3ff20e04 | TX rate/retry status (rate at 16:23) |
| 0x3ff210fc/0x3ff21100 | TXOP/RX timestamps |
| 0x3ff20014 | HW RX queue head |
| 0x3ff20038 | RX status byte |
| 0x3ff20c1c | RX-done status (bit2) |
| 0x3ff20c70 | RX engine control (bit1 pause, bits 4..7 reset window) |
| 0x3ff20c74 | reset/clock bits 31:30 |

## Open items

- `lldesc_build_chain`'s exact contract is still ROM-as-hardware; the
  two call sites are reproduced register-for-register (8 arguments,
  chain head in the 7th, descriptor output in the 8th).
- The 0x3ff2000c write in the init helper stores the *address*
  `wDevCtrl+8` when `g_wifi_menuconfig[0] == 0`, otherwise the TX
  chain head.  That is the blob's observed write (linked literal
  0x40264970 = 0x3ffea630), not a transcription error.
- `wdev_hw_mac_reset`/`wdev_print_mac` allocate 0x169 bytes but store
  0x169 words (0x5a4 bytes): a latent blob heap overflow.
- The sniffer RX path (ProcessFiq when `wDevCtrl[0] != 0`) builds
  0x14-byte pp messages from the TX chain; only its entry conditions
  and register side are host-tested.
- RX timeout bits 24..27 index AC 8..11, past the blob's 8-slot AC
  table (see B41-LMAC.md).
