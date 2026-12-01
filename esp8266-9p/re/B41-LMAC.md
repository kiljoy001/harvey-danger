# B41: lmac.o — the bisect closed, the object linked

## Result

`libpp.a(lmac.o)` is replaced by clean-room
[lmac.c](../firmware/libpp/lmac.c)/[lmac.h](../firmware/libpp/lmac.h)
and is now in `EXTRA_LDFLAGS` (`firmware/esp9/Makefile`).  The host
test builds and passes, and the object compiles with the RTOS Xtensa
toolchain.  No device round: the board is not attached, so the
on-hardware items are listed at the end.

## The bisect record

The record is the code and the artifacts, not prose.  At the previous
commit `lmac.c` began with:

    #define LMAC_BISECT 1
    #define LMAC_CNT 1

`LMAC_BISECT` made `our_instances` an `extern` so a hybrid image could
run our code against the **blob's** AC table.  The blob's table is a
local symbol (`.bss.our_instances`, 288 bytes, `b` in `nm -a`), so the
hybrid could only link after globalizing it: the sibling tree's
`firmware/esp9/blob_lmac.o` has `B our_instances` while every other
blob symbol was localized, and `ours_lmac.o` has `U our_instances`.
That pair was built at 17:02 on the last round; the image built at
17:08 pulled `libpp.a(lmac.o)` instead (map line 111), and the
Makefile never listed `lmac.o`.  `LMAC_SPLIT`/`LMAC_SPLIT_EF` kept
`lmacEndFrameExchangeSequence` and `lmacProcessShortRetryFail`
non-static so either could be swapped back to the blob one at a time.

The practical consequence: **the host test did not build at all**.

    $ cc -m32 ... -DLMAC_HOST_TEST -o /tmp/test_lmac lmac.c test/test_lmac.c
    /usr/bin/ld: lmac.c:(.text+0x73): undefined reference to `our_instances'
    ...

So the "bisect" had never produced a verdict: it was a build
configuration, and the object it configured was never in the link.

## What the audit found

Every exported function and the five file-local ones were re-read
against `re/inventory/b40/` (decompiles + `lmac-objdump-r.txt`),
including the call-site registers:

- `lmacTxDone`: `ppEnqueueTxDone(node)`, `rcUpdateTxDone(trc, ctrl)`
  only when `ctrl[0]` bit 3, `pp_post(4,0)`, then `ppProcessTxQ(ac)`
  with `ac = ctrl[2] bits 20..22` and only when the flag is set and
  that AC is idle.
- `lmacSetTxFrame`: all five AC-register equations (`0x3ff20dc4`/`c8`/
  `cc`/`d0`/`d4` descending by `0x18`), the CAT and
  `v14/v10/v8` terms, the `0x3ffff` fence, the 0xfff/0xffff length
  fields, and the two rate branches; literals verified in
  `lmac-literals.txt` (`0x10200000 0x00200000 0x08000000 0x00400000
  0x01000000 0x87000000 0x07000000 0x00480000 0x00100000`).
- `lmacEndFrameExchangeSequence`: cont=1 retransmit/final and cont=0
  state 5/6 paths; the bit constants `0x00080000 0x000c0000 0x001c0000
  0x00240000 0x00200000` and the `0xfc03ffff` fence.
- `lmacProcessTxSuccess/AckTimeout/CtsTimeout/TxError/TxRtsError/
  ShortRetryFail`, `lmacProcessTxTimeout`, `lmacClrAc`,
  `lmacMSDUAged`, `lmacAdjustTimestamp`, `lmac_check_ac`,
  `lmac_set_status`, `lmacInit`, `lmacInitAc`, `lmacSetAcParam`,
  `lmacSetRetryLimit`, `esp_wifi_internal_set_tx_param`,
  `esp_wifi_set_11b_tx_plcp`, `lmacRxDone`, `GetAccess`,
  `lmacIsIdle`, `dbg_*`.
- The flow-through arguments the B39 lesson warned about were checked
  in the assembly: `AckTimeout`'s fall-through to `ShortRetryFail`
  carries `a3 = node` and `a4 = ctrl[0]&0x100 = 0`; the cont=1
  retransmit calls `wDev_EnableTransmit(ac, 0, 0)` with a *zero*
  third register; `ppCalFrameTimes` is called with `a2 = node`.

No semantic difference remains in the translated code.

## What still differed, and what was done

1. **The AC table was the blob's, not ours** (`LMAC_BISECT`).  The
   object could not link standalone or in the host test.  Fixed by
   defining the table in `lmac.c`; the macro stays as an opt-in
   comment.  The table keeps **12 slots** where the blob has 8:
   the TX-timeout status word carries 12 AC bits (16..27) and the
   blob indexes `our_instances[0..11]`, writing past its own table
   into adjacent BSS.  Slots 0..7 are byte-identical; 8..11 exist only
   so that write is defined.  This is the one deliberate divergence.
2. **`LMAC_CNT` instrumentation** added `lmac_dbg[]` writes the blob
   does not have.  Counters are now off by default; the array remains
   (pp.c exports a telemetry hook into it).
3. **The backoff argument was not truncated to 16 bits.**  The blob
   ends `lmacTxFrame` with `extui a4,a2,0,16`; ours now masks
   `& 0xffff` before `wDev_EnableTransmit`.  `wDev_EnableTransmit`
   itself keeps only 10 bits, so this changes no register value, but
   the call argument is now the blob's.
4. **`dbg_lmac_show` was missing the blob's newline prints** between
   each node list and the tid line / `wait txq` list / done list / RX
   list.  Restored; the format strings are the blob's own (rodata
   `Access: `, `%d: st:...`, and the `"\n"` at rodata +0x181).
5. **The object was not linked.**  Added to the Makefile, the
   freertos component symlinks, and the IRAM rename loop in
   `build-esp9.sh` (already listed there).

While wiring the pair, one real pp.o bug surfaced: our
`ppRecycleRxPkt` called `wDev_recycle_hw_rx_buf()` with no argument.
The blob passes the esf in `a2` (disassembly: `mov a12,a2` then the
call before `esf_buf_recycle(node,7)`), and `wDev_recycle_hw_rx_buf`
reads it.  Fixed in `pp.c` (`wDev_recycle_hw_rx_buf(node)`), with the
declaration updated.  This was latent while wdev was the blob and
would have been a garbage-pointer fault with the clean-room wdev.

## Host tests

`test/test_lmac.c` (build line in `firmware/libpp/README.md`) now
covers, with values from the dump:

- init defaults, retry clamps, the `p4`-into-`lmacConfMib[0x0c]` quirk,
- `lmacTxDone`'s exact call sequence and arguments through
  `lmacRecycleMPDU` (including `ppProcessTxQ`'s AC and the flag gate),
- the CAT `0/1/3` cases, `v14/v10/v8`, rate `>=0x10` REG_AC3 writes,
  the TSF-remain clamp to 10, and the 11b long-PLCP -4 step,
- end-exchange cont=1 retransmit, final (bit 17) and `intxop`
  recompute (including the zeroed EnableTransmit args),
- end-exchange cont=0 state 6 with each recycle-bit pattern
  (`0x80000/0xc0000/0x240000/0x1c0000`), aged and retry-limit,
- multi-bit TX timeout (AC0 sign bit, AC7 special, status clear mask),
- `lmacClrAc` draining AC0/AC2,
- `lmac_check_ac` snapshot reset sequence and registers.

`LMAC: ALL PASS`.

## Device-test list (board not attached)

1. Link with `lmac.o` and boot: `procs 8/8`, station join, DHCP, 9P
   over TCP and IL.  This is the first lmac swap.
2. TX path at every rate: the AC register values for CCK/OFDM rates
   and the two REG_AC3 branches can only be proven with a capture.
3. Retry/ACK-timeout behaviour under a lossy AP: `qsrc/qlrc`, the
   long/short counter fields, and the discard path.
4. TX-timeout bits 24..27: confirm whether the hardware ever sets
   them (our 12-slot table is defined where the blob overruns).
5. `esp_wifi_set_11b_tx_plcp` interaction with the vendor PHY
   (long/short preamble) on a 1 Mb/s capture.
6. `dbg_lmac_show` output formatting on the console, if used.
