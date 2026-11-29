# Browser pipeline on Harvey/ARM64

The browser is decomposed into 9P file servers that compose through
[9ring](../arm64/README.md) (`#~`), not through sockets or shared memory:

```
controller -> textfs -> layoutfs -> cssfs -> htmlfs
          \-> paintfs -> layoutfs
jsfs (d8) ----------------------------> (script stage)
genwatch -----------------------------> htmlfs (blocks in gen)
```

Each stage is a `lib9p` server whose transport is a named ring endpoint.
A stage mounts its immediate upstream by name, so the namespace (and the
`#~` service names) is the wiring.

## Files

| File | Role |
|---|---|
| `sys/src/cmd/browser/ringfs.c` | announce/listen/connect/mount over `#~` |
| `sys/src/cmd/browser/htmlfs.c` | HTML -> flat node table (`tree`, `links`, `gen`) |
| `sys/src/cmd/browser/cssfs.c` | `<style>` rules + default tag styles (`rules`, `styles`) |
| `sys/src/cmd/browser/layoutfs.c` | node table -> wrapped text + box list (`text`, `boxes`, `width`, `ctl`) |
| `sys/src/cmd/browser/paintfs.c` | box list -> image (`ppm`, `snapshot`, `size`, `ctl`) |
| `sys/src/cmd/browser/jsfs.c` | script stage (`eval`, `result`, `console`, `gen`, `ctl`) |
| `sys/src/cmd/browser/textfs.c` | terminal stage: re-exports layoutfs as text |
| `sys/src/cmd/browser/browsertest.c` | end-to-end pipeline self-test |

## Transports

`ringfs` accepts either a `#~` service name or a network address:

- local stage: `browser.htmlfs` -> `#~!browser.htmlfs/listen`
- remote stage: `il!host!port` -> `announce`/`listen`/`accept` in the
  serving stage, `dial` + `mount` with the control fd in the consumer
  (so 9P authentication works).  `tcp!` is accepted for the HTTP edge.

A network name makes the serving stage announce the port itself; the
controller's announce is a no-op for those names.  Local stages are
unchanged and stay on `#~`.

## Web stage

`webfs.c` is the plain-HTTP input stage: write a URL to `url`, then read
the body on `src` and the response code on `status`.  TLS, redirects and
cookies are left to the full webfs server; htmlfs takes the body from
`src` exactly as the controller writes it today.

## JS engine

`jsfs.c` uses `/js/d8` unless a vp98 job server is mounted at `/n/vp98`
(or `/js/vp98` names one, e.g. `il!cpu!5640`).  With vp98 it clones a
job, writes `src`, writes `run` to `ctl`, then reads `out`, `val` and
`err` -- the same interface the browser will use when the engine runs on
a CPU server.

## Page channel

The page talks to the browser over one duplex pipe, not a file server.
The wire format is IL-shaped: an 18-byte big-endian header with a
checksum, total length, type, spec, two reserved ports, sequence and
ack, followed by the payload.  The type byte **is** the message letter
(`c` create, `t` text, `a` attribute, `n` append, `P` present, `q`
query, `Q` reply, `E` event, `K` ack, `S` sync, ...), so there is no
second opcode.

```
sum  len  type spec  src  dst  id       ack
2    2    1    1     2    2    4        4     header
```

The pipe is reliable, so IL's retransmission is not used.  Sequence
and ack detect a truncated frame; credit (bytes consumed) is the flow
control that keeps a producer from overrunning a slow layout pass.
`K` is sent when there is no reverse traffic to piggyback the ack on.

`sys/src/cmd/browser/dom.h` and `dom.c` are the C side; `dom.js` is the
prototype prelude for vp98.  A page opens the bound channel once:

```js
h = fs.open("/dom", "r+");
```

`dompeer.c` is the browser-side conformance test.  Build it with
`mk -f dompeer.mk` (or `6c dom.c; 6c dompeer.c; 6l -o dompeer dom.6
dompeer.6`), then run `domtest.rc` on 9front.  It posts a pipe,
`vp98 -B dompeer:dom` binds it into the page world, and the job sends a
sync and a DOM batch; the peer verifies length, checksum, sequence,
payloads, ack and credit, then sends a sync, a reply and an event back.

A page that waits for events must not block the engine.  `h.pump()`
starts one reader thread for the handle; it queues bytes and never
calls V8.  `d.poll()` drains the queue with a zero timeout, so timers
keep running while the channel is idle.  `domblock.js` and
`domblock.rc` test the difference: a blocking read shows `ticks=0` and
about 420 ms elapsed, while a pumped poll shows the 20 ms timer at
tick 21 when the delayed event arrives, then closes the pump from a
blocked read (`close ok`).

The app worker tracks the handles each job opens, because a reset
drops the JS context without running `close()`.  `reset` closes those
handles before erasing the context; otherwise the old pump keeps
reading the pipe and steals the next session's messages.
`domreset.js` and `domreset.rc` run the same page twice with a reset in
between: run 2 times out on a build without the cleanup and succeeds
with it.  The peer sees two sessions.

```sh
rc domtest.rc /path/to/vp98
```

Both sides print `result PASS`.

## Build and test

```sh
python3 util/browser/test-browser.py --build
```

`build-browser.py` also builds `cs` (the connection server) so
`dial("il!...")` works in the arm64 userland image.

The test builds `build/arm64-browser/browsertest`, wraps it as init with
`util/arm64/mkrun.py`, boots it under QEMU virt, and expects
`BROWSER-TEXT-OK`.

## Protocol

`htmlfs`:

```
src     read/write    HTML source; a write bumps gen and appends to gen
tree    read          B            block break
                      T<text>      text run
links   read          L <href>     one per link
gen     read          append-only stream of 11-byte generation records;
                      a read past the end blocks until the next write
```

`layoutfs` mounts cssfs (default `/mnt/css`) and serves:

```
text    read           line-wrapped text
boxes   read           id x y w h <text>   (8x16 text cells for now)
width   read           current wrap width in columns
ctl     write          "width N"
tree    read           pass-through of htmlfs tree
links   read           pass-through of htmlfs links
src     read/write     pass-through read; write proxy to htmlfs src
gen     read           pass-through of htmlfs generation stream
```

`cssfs` mounts htmlfs (default `/mnt/html`) and serves:

```
rules     read         text of the <style> blocks in the document
styles    read         default per-tag style table
tree/links/gen/src     pass-through of htmlfs
```

`textfs` mounts layoutfs (default `/mnt/layout`) and re-exports `text`,
`boxes`, `rules`, `styles`, `tree`, `links`, `gen`, and a `src` write-proxy.

`jsfs` serves the script stage:

```
eval      write        script to execute (through /js/d8)
result    read         output of the last script
console   read         alias of result
gen       read         generation counter
ctl       write        "clear"
```

`paintfs` mounts layoutfs and serves:

```
ppm       read         P6 PPM of the current frame
snapshot  read         "PAINT <w> <h> 4\n" + raw RGBA
size      read         "<w> <h>"
ctl       write        "size WxH"
boxes/text/tree/links  pass-through of layoutfs
src       read/write   write proxy to layoutfs src
gen       read         pass-through generation stream
```

The default frame is 640x480 (grown to fit the boxes).  Drawing is a local
RGBA rasterizer today; a libdraw/Memimage or font renderer can replace it
without changing the file protocol.

## Serving model

Both stages serve any number of connections.  The accept loop uses
`proccreate` (RFMEM) per connection, so all connection handlers share the
server's globals; `Srv.threaded` puts each blocking read/write in its own
RFMEM process, so a reader parked in `gen` does not stall a writer on the
same or another connection.  `gen` uses `Rendez`/`rsleep`/`rwakeup` on the
shared `srclk`, which is what lets `browsertest`'s second consumer sleep
until the controller publishes.

## Notes

* The parser is a small tokenizer, not an HTML5 tree builder.  It exists
  to exercise the pipeline; a conforming front end (libhubbub or a
  scripted parser) replaces `htmlfs` without changing `layoutfs`.
* libthread's main thread defaults to an 8 KiB stack; `browsertest` sets
  `mainstacksize = 256*1024` because it keeps buffers there.  Stage
  connection handlers get 64 KiB from `proccreate`.
* `gen` is a blocking stream.  `paintfs` is the first raster terminal; the
  next stages are `cssfs` (style before layout) and `jsfs` (a DOM/JS
  writer that bumps the generation stream).
* `jsfs` runs `d8` as a normal child process.  The teardown hang was not an
  exit-path bug in d8: `util/libcxx/compat.cpp`'s `posix_memalign` returned
  an interior pointer for alignments above 16 and stored only the malloc
  base at `p[-1]`.  `free()` (APEX's allocator) therefore read a bogus
  `Bucket` header, so releasing the isolate block hung or faulted.  POSIX
  requires a `posix_memalign` result to be freeable.
  - Fix: `compat.cpp` stores a magic word plus the base 16 bytes before
    the aligned pointer and starts the alignment window at `base+48`, so
    the marker can never land on the 32-byte `Bucket` header; APEX
    `free()` recovers the base when it sees the magic
    (`util/libcxx/compat.cpp`, `apex/src/ap/plan9/malloc.c`).
  - Regression probe: `util/browser/apexfree.cc` via
    `python3 util/browser/test-browser.py apexfree 64 65536`.  It faulted
    before the fix and reaches `apexfree freed` after it.
  - `d8` now runs its normal `OnExit(isolate, true)` teardown; the
    temporary exit patch was removed.
* One full run showed an intermittent `fault fail, no segment ... pc 0x0`
  in a stage process; the same binary passed on re-run, so it looks like
  the kernel's demand-load race rather than an application fault.
* 9ring service names are global and owner-scoped, so a real tab picker
  should use unique names (`tab0.htmlfs`) rather than relying on the
  mount namespace alone.
