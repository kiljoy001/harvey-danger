# B45 inventory: wl_chm.o (net80211 channel manager)

706 B of code, 10 exports, 15 undefined.  Decompiles, assembly,
symbols and `objdump -dr` are in `wl_chm/`.  The object is the only
net80211 member that owns a 0x60-byte context (`gChmCxt`, zeroed .bss)
and two `os_timer`s; the layout and per-function behaviour are in
`re/B45-CHM.md`.

Key offsets: +0 ic, +4 duration, +8 timeout, +0xc cbarg, +0x10 start
callback, +0x14 completion callback, +0x18 channel/0xff, +0x1c lock
callback, +0x20 lock arg, +0x24/+0x40 timers, +0x5c channel, +0x5d
lock, +0x5e priority.  Home channel is g_ic+0x68.  Channel frequency:
1..13 = ch*5+0x967, 14.. = (ch-15)*20+0x9d0.
