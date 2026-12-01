# B45: wl_chm.o — channel manager

## Result

`libnet80211.a(wl_chm.o)` (706 B, 10 exports) is replaced by clean-room
[firmware/lib80211/ieee80211_chm.c](../firmware/lib80211/ieee80211_chm.c),
host-tested and wired into the link.  The object is in the same flash
group as the other net80211 replacements.  No device round (board not
attached); 15 of the 23 net80211 code objects remain.

## What wl_chm is

The channel manager above libphy/pm and below scan/connect: it owns
`gChmCxt`, changes the radio channel through `phy_change_channel`
(wrapping RF off/on through pm), and runs the two operation timers that
report channel-change completion.

## gChmCxt (0x60 bytes, .bss)

| off | field | evidence |
| --- | --- | --- |
| +0x00 | ic pointer | `chm_init`, `chm_start_op` |
| +0x04 | duration (ms) | `chm_start_op` stores arg2 |
| +0x08 | timeout (ms) | `chm_start_op` stores arg3 |
| +0x0c | callback argument | `chm_start_op` stores arg6 |
| +0x10 | start callback | called as `cb(cbarg, 0)` |
| +0x14 | completion callback | called as `cb(cbarg, status)` in `chm_end_op` |
| +0x18 | channel while an op is pending, 0xff idle | `chm_start_op`, `chm_cancel_op`, `chm_end_op` |
| +0x1c | lock callback | `chm_acquire_lock`, `chm_cancel_op` |
| +0x20 | lock callback arg | same |
| +0x24 | os_timer 1 (0x1c bytes) | `chm_init` setfn, `chm_start_op`/`cancel_op` |
| +0x40 | os_timer 2 | same |
| +0x5c | current channel (u8) | `chm_get_current_channel` |
| +0x5d | lock held | `chm_acquire_lock`/`release_lock` |
| +0x5e | lock priority | same |

Home channel is `g_ic+0x68` (`chm_check_same_channel`,
`chm_return_home_channel`).  The blob's `gChmCxt` is zero in .bss and
`chm_init` sets the state byte to 0xff.

## Channel arithmetic

    ch 1..13:   freq = ch*5 + 0x967
    ch 14..:    freq = (ch-15)*20 + 0x9d0

both masked to 16 bits, then `phy_change_channel(freq, 1, 0)`.  If
`pm_rf_is_closed()` is false the call is direct; otherwise the
sequence is `__wifi_task_suspend_all`, `wifi_pm_open_rf`,
`phy_change_channel`, `wifi_pm_close_rf`, `__wifi_task_resume_all`.
The current channel is updated under `vPortETSIntrLock/Unlock`.  The
blob passes the frequency base (0x967/0x9d0) as an argument to
`pm_rf_is_closed`; the callee ignores it (B38 has `pm_rf_is_closed(void)`).

## Functions

- `chm_init(ic)`: channel = `g_wifi_nvs[0]==1 ? 1 : g_wifi_nvs[0x3ef]`;
  store ic, state=0xff; under the lock set `ic[0x68]=channel` and
  `BcnEb_update=1`; `chm_set_current_channel(channel)`; set both timers
  to `chm_end_op_timeout` with args 0 and 1.
- `chm_start_op(channel, duration, timeout, startcb, endcb, cbarg)`:
  busy (state != 0xff) returns 3; stores the six fields; changes the
  channel if needed; calls `startcb(cbarg,0)`.  If `duration == 0` and
  `timeout == 0` it clears +4..+0x1b, sets state 0xff and returns 0.
  If `duration != 0 && duration < timeout` it arms timer1 for
  `duration`; it then disarms and arms timer2 for `timeout`.  Returns
  0.
- `chm_end_op(status)`: load the completion callback, clear
  +4..+0x1b, state=0xff, call `endcb(cbarg, status)`.
- `chm_cancel_op()`: if state != 0xff disarm both timers and
  `chm_end_op(4)`; then, if a lock callback is set, call it with status
  4.
- `chm_acquire_lock(prio, cb, arg)`: if held and the held priority is
  lower than `prio` return 3; otherwise (held priority >= requested)
  `chm_cancel_op()`, then take the lock, store the callback/arg,
  return 0.
- `chm_release_lock()`: clear the callback/arg, lock and priority.
- `chm_return_home_channel()`: `chm_set_current_channel(g_ic[0x68])`
  when the current channel differs.
- `chm_get_current_channel()` / `chm_check_same_channel()`: byte and
  comparison.

`chm_end_op_timeout` (the timer callback) ignores its argument and
calls `chm_end_op(0)`; the blob uses the same function for both timers
even though the second `os_timer_setfn` stores argument 1.

## Host tests

`firmware/lib80211/test/test_net80211_chm.c` covers: init from both
nvs channel sources; the 13/14 frequency split and the same-channel
no-op; the RF-closed sequence; home-channel return and
same-channel test; start-op duration/timeout combinations (both
timers, timer2 only, immediate end, duration >= timeout); the busy
return; end-op callback and state clear; cancel (two disarms,
completion status 4, lock callback); and lock priority/preemption.

`NET80211-CHM: ALL PASS`.

## Link/build and device-test update

- The object is in `firmware/esp9/Makefile`, the component symlinks
  and the net80211 flash rename list.
- `build-esp9.sh` now checks `build/esp9.map`: the eight replaced
  libpp members and the eight replaced net80211 members must be absent
  and their loose objects present, printing
  `link check: 8 libpp and 8 net80211 members replaced`; a failure is
  fatal.  See `firmware/esp9/LINK-MANIFEST.md`.
- The consolidated on-board checklist (lmac/wdev complete, net80211
  partial, expected build gate, pass criteria) is
  `doc/DEVICE-TESTS.md`.

## Divergences / open

- `pm_rf_is_closed` is called with no argument; the blob passes the
  frequency base, which the callee ignores.
- The timer storage is opaque bytes at +0x24/+0x40; the host build's
  pointer size differs, so the 0x60 static assert is 32-bit-only.
- The two timers share `chm_end_op_timeout`; the stored argument
  (0/1) is not consumed, as in the blob.

## Device-test list (channel manager)

1. Scan changes the channel and `chm_return_home_channel` restores the
   home channel after the scan.
2. A scan overlapped with a connect: `chm_acquire_lock` priority and
   the cancel/completion callbacks.
3. RF-closed path: PM sleep, channel change, RF restore, task
   suspend/resume.
4. Channel 13/14 band split on an AP that allows 14 (regdomain).
5. Timer expiries during a channel change: completion status 0 and no
   stuck state (state byte returns to 0xff).

## Files

- `firmware/lib80211/ieee80211_chm.c`, `test/test_net80211_chm.c`,
  extended `net80211.h`, `README.md`.
- `firmware/esp9/Makefile`, `build-esp9.sh`,
  `components/freertos/ieee80211_chm.c`, `LINK-MANIFEST.md`.
- `doc/DEVICE-TESTS.md`.
- `re/inventory/b45/` (wl_chm decompiles, assembly, symbols, objdump).
