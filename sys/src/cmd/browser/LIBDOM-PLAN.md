# Page channel behind libdom: plan

Status: plan only. No code yet; each step below lands test-first after
review. Decisions (Scott): domfs is a file server (`tree`/`dump`/`ctl`);
event dispatch is the domfs listener table only (no libdom event
dispatch); payloads are defined only as the test page needs them.

## What exists today

- Wire: [dom.h](dom.h) / [dom.c](dom.c) — 18-byte IL-shaped header
  (`sum len type spec src dst id ack`), `domcksum`/`domcheck`/`domseal`;
  [dom.js](dom.js) is the page-side codec (`Dom`, one
  `fs.open("/dom","r+")`, `_split` reassembles by `illen`).
- Browser-side decoder, proven only as a test peer: [dompeer.c](dompeer.c)
  (`fill`/`nextmsg` framing, `checkhdr` sequence+checksum, `readone`
  payload checks, `mkmsg`/`sendreplies`). It verifies payloads and prints
  them; it applies nothing to a tree.
- Pump, page side only: `util/v8/vp98/vp98.cc` `IoHandle`/`ioPump` — one
  reader thread queues bytes (never touches V8), `readbytes(n, timeout)`
  drains, `ioPumpStop` posts `pumpdie` + `noted(NCONT)`,
  `closeJobHandles` stops pumps on reset. [domblock.rc](domblock.rc) and
  [domreset.rc](domreset.rc) prove blocking-vs-pumped reads and reset.
- Tests: [domtest.rc](domtest.rc), [domblock.rc](domblock.rc),
  [domreset.rc](domreset.rc) on 9front; both sides print `result PASS`.

## libdom source (Q1 answered)

There is no NetSurf libdom and no domfs in this tree. Searched
`sys/src/cmd/browser`, `sys/src/lib*`, `sys/include`, `util/v8`,
`util/third_party` (only `authsrv9`), all branches
(`git log --all --grep=netsurf/libdom/domfs`) and `util/browser/README.md`:
the only hits are the `-M dom:/dom` transport notes in `vp98.cc` /
`util/v8/vp98/README.md` ("NetSurf posts a domfs"), i.e. the intended
mount, not sources. `sys/src/libhtml` is Plan 9 libhtml, not libdom.

libdom comes from outside this tree: the Plan 9 NetSurf port
`netsurf-plan9/nsport` (branch `plan9`), documented read-only in
`/home/scott/Repo/hyper9/docs/NETSURF.md` (do not edit that repo).
Per that doc: clone `nsport`, then `./fetch clone http` fetches the
18 modules including `libdom`, `libparserutils`, `libwapcaplet` and
`libhubbub`; build on dev9p under `/tmp/nsport` with `mk` (binary
`netsurf/6.netsurf`). Scott's patches live in `/home/scott/Repo/hyper9/docs`
(`*.patch`, `quickjs/`); none touches libdom's DOM core today, so
upstream libdom is used as-is. The port stays outside Harvey (122 MB
of sources); domfs builds against the dev9p build tree, never a copy
vendored into this repo.

Step 0 verification (done, read-only): dev9p answers ping
(`192.168.2.202`) but ssh (22), 9P (564) and cpu (17013/17010) all
refuse, so `/tmp/nsport` on dev9p could not be listed from here.
Fallback taken as instructed: cloned on pop-os into the git-ignored
`vendor/nsport` (`nsport` master `c782b02`; `libdom` branch `plan9`
`f9ada03`, matching `fetch`: nsport itself has no `plan9` branch,
each module does). Call names below were read from
`vendor/nsport/libdom/include/dom/` and its `examples/`/`bindings/`
call sites, not from memory. Building/running still happens on
dev9p under `/tmp/nsport` (Scott runs it); the local clone is only
for reading. The built library name and libdom's link deps still
need confirming from the dev9p build at implementation time. Note
the doc's build prerequisites if a full rebuild is needed: the
fixed `6c` (NaN/register fixes) installed first, and the static
`netsurf/include/testament.h` replacing the `tools/gentestament`
rule; a libdom-only build may need neither — confirm on dev9p.

Verified libdom calls (all return `dom_exception`, `DOM_NO_ERR` on
success; strings are `dom_string*`, freed with `dom_string_unref`):

| Need | Verified call (header) |
|---|---|
| New document (`S`) | `dom_implementation_create_document(DOM_IMPLEMENTATION_HTML, NULL, NULL, NULL, NULL, NULL, &doc)` (`core/implementation.h`; same form as `bindings/hubbub/parser.c`) |
| Element (`c`) | `dom_document_create_element(doc, tag, &el)` (`core/document.h`) |
| Text node (first `t`) | `dom_document_create_text_node(doc, data, &text)` (`core/document.h`) |
| Replace text (later `t`) | `dom_characterdata_set_data(text, data)` (`core/characterdata.h`) |
| Attribute (`a`) | `dom_element_set_attribute(el, name, value)` (`core/element.h`) |
| Append (`n`) | `dom_node_append_child(parent, child, &ret)` (`core/node.h`) |
| Make strings | `dom_string_create(ptr, len, &s)`; interned: `dom_string_create_interned` (`core/string.h`) |
| Dump walk | `dom_node_get_node_type`, `dom_node_get_node_name`, `dom_node_get_first_child`, `dom_node_get_next_sibling`, `dom_element_get_attribute`, `dom_node_get_text_content` (`core/node.h`, `core/element.h`; cf. `examples/dom-structure-dump.c`) |
| Lifetime | `dom_node_ref` / `dom_node_unref` (`core/node.h`); drop document with `dom_node_unref(doc)` |

Not used (decided): libdom event targets
(`dom_event_target_add_event_listener` etc. in `events/event_target.h`
exist but dispatch stays in the domfs listener table).

## Target shape

One browser-side process (`domfs`, new, beside `dompeer.c`) owns one
`dom_document`. It holds the browser end of the same duplex pipe vp98
binds with `-B`, runs the proven decoder, applies each batch to libdom,
and writes events/acks back on the same fd. The page side
(`dom.js` + vp98 pump) does not change. `dompeer.c` stays as the
framing conformance peer.

```
page JS (dom.js) --pipe/IL frames--> domfs decoder -> libdom document
page JS (poll)   <--pipe/IL frames-- domfs (E events, K ack)
test harness ------ctl click-------> domfs listener table -> E
test harness <-----tree/dump-------- domfs (lib9p file server)
```

domfs is also a lib9p file server (like `htmlfs`, posted service,
exact `/srv` name chosen at implementation to avoid clashes). Files:

- `tree` (read): current libdom tree, one node per line in document
  order: indent by depth, then tag, `#id`/`.class` attrs as set, then
  text. Reflects the tree as applied so far, including mid-batch.
- `dump` (read): the same serialisation frozen at the last `P`
  (empty before the first `P`). The test asserts on `dump`, so a
  mutation without `P` must not change it.
- `ctl` (write): `click <node> <x> <y> <btn>` injects a click for
  the listener table (see Events); `reset` drops the document, id
  table and listener table and resets both sequence counters, so
  the next batch must start with a fresh `S`. No other verbs until
  a test needs one.

Node identity: wire `u32` ids are page-chosen (tests use 1=`html`,
2=`body`). domfs keeps `id -> dom_node*` in a table created empty at
`S`; `c` inserts; `ctl reset` (or a new `S`) clears the table and
drops the document. Unknown id, duplicate `c`, or bad length is a
protocol error: log it, fail the batch, and apply nothing further
from that batch — never apply half a batch silently, and do not
send an error frame (no `X` payload is defined). Batches apply in
wire order and commit at `P`, which refreshes `dump`; before `P`
the tree may be inconsistent.

## Message map

Payloads are exact where a test exercises them
([dompeer.c](dompeer.c) `readone`/`sendreplies`,
[domtest.js](domtest.js), [domblock.js](domblock.js)). Only the rows
the test page needs are defined; every other letter stays deferred —
the receiver logs it and fails the batch, and no payload is invented
for it without a test that needs it first.

| Type | Payload (after 18-byte header) | libdom apply (browser side) | Back channel |
|---|---|---|---|
| `S` sync | `u8 ver, u8 0, u16 buf, u16 win, u32 credit`; `spec=DomFlow` | Check `ver==DomVersion`; create empty `dom_document`; reset id/listener tables and both sequence counters | Reply `S` (same payload, own seq), then accept batches |
| `K` ack | `u32 credit` (bytes consumed) | Record peer credit; unblock writer when window opens | — (piggyback `ack` field on any reply instead when possible) |
| `c` create | `u32 id, u16 taglen, tag` | `dom_document_create_element(doc, tag)`; store `id->node` (text is `t`, not a `c` tag) | — |
| `t` text | `u32 id, u8 reserved(0), u16 len, text` | Set the element's text: create its single text child (`dom_document_create_text_node` + `dom_node_append_child`) or replace that child's data (`dom_characterdata_set_data`). Non-zero reserved byte fails the batch. A second `t` on the same id is the mutation path. | — |
| `a` attr | `u32 id, u16 nlen, name, u16 vlen, value` | `dom_element_set_attribute(node, name, value)` | — |
| `n` append | `u32 parent, u32 child` | `dom_node_append_child(parent, child)`; both ids must exist | — |
| `e` listen | `u32 node, u16 kind, u32 listener`; only `kind=1` (click) defined | Record `node+kind -> listener` in the domfs listener table only. No libdom event-target registration. Other kinds fail the batch. | — |
| `E` event | `u32 node, u16 kind, u32 listener, u16 x, u16 y, u8 btn`; only `kind=1` (click) defined | — (domfs is the sender; see Events) | Page `poll()` dispatches to `listener` |
| `Q` reply | `u32 req, u8 status, u16 len, body` (proven framing) | — (no sender in this plan: the test page never queries, so no `q` payload is defined; kept only so `dompeer` interop is unchanged) | — |
| `P` present | `u16 damage` (0; any other value fails the batch until defined) | Commit: refresh `dump` from the current tree | `K` if no other reply pending |
| `C X A r u q M R L B D F T` | deferred, no payload defined | Log + fail batch if received | — |

Header rules carry over unchanged: reject bad `domcheck`, gap in
`Domid` sequence, or `Domlen` mismatch before any libdom call; `ack`
is the last consumed peer seq; split/coalesced pipe reads must
reassemble exactly as `dom.js _split` and `dompeer nextmsg` do.

## Event path back: a click

1. Page registers interest: `e` (node, `kind=1` click, listener id)
   after building the tree, then `P`. domfs records it in its own
   listener table; nothing is sent yet. libdom event targets are not
   used for dispatch (decided) — no capture/bubble semantics beyond
   the single registered listener.
2. Browser input (test harness first, paint/input stage later) writes
   `click <node> <x> <y> <btn>` to domfs `ctl`. libdom has no layout,
   so hit testing is not a libdom call: the harness supplies the node
   id directly until layout boxes can map `(x,y)` to a node. No
   listener for `(node, click)` means no event: log and drop.
3. domfs looks up the listener and sends `E` with payload
   `(node, kind=1, listener, x, y, btn)`, its own seq, and
   `ack` = last page seq.
4. vp98's pump thread queues the bytes; the page's timer calls
   `d.poll()`, `_split` verifies checksum/seq, and page JS invokes the
   callback for `listener`. A blocking `d.read()` must not be used
   here — [domblock.js](domblock.js) shows it stops timers.
5. The callback mutates the tree (second `t` on the element, `a`,
   further `c`+`n` if needed) and ends with `P`; domfs applies the
   mutation to the same libdom nodes and refreshes `dump`, which is
   what the test asserts.

Only `kind=1` (click) is defined, in [dom.h](dom.h) at step 4
(propose `DomEvClick=1`). The existing tests' kind 1/2 values stay
arbitrary peer-test values; nothing else is numbered.

## Test page

Small page (new `libdomtest.js`, modelled on [domtest.js](domtest.js)):

1. `hello()`, then batch: `c 1 html`, `c 2 body`, `n 1->2`,
   `c 3 button`, `n 2->3`, `a 3 id=btn`, `t 3 "hello"`,
   `e 3 kind=1 listener=7`, `P`.
2. Harness writes `click 3 10 20 1` to domfs `ctl`.
3. Page `poll()` receives `E`, checks node/kind/listener, then mutates:
   `t 3 "clicked"`, `a 3 class=hit`, `P`. Prints
   `ok event ...`, `ok mutated`, `result PASS`.
4. The rc driver reads domfs `dump` after each `P` and diffs it:
   before click `button#btn hello`, after `button#btn.hit clicked`.
   (`tree` may be read mid-batch for debugging; assertions use only
   `dump`.)

Negative controls, one per step below: unknown id in `n`, duplicate
`c`, click with no listener (no `E` sent, page times out), and a
second session after `ctl reset` must not see the first session's
pump or listeners (the [domreset.js](domreset.js) failure mode, now
on the browser side).

## Browser-side pump (same logic as vp98)

Plan 9 C, mirroring `IoHandle` without V8: a dedicated proc (libthread
`proccreate`, 64 KiB stack as in the other stages) blocks in `read` on
the channel fd and appends to a locked queue (cap `kPumpMax` = 1 MiB,
then the proc waits — the pipe queue is the first backpressure stage).
The apply loop drains whole frames only, never blocks on input while
holding the document lock, and is the only thread touching libdom.
Teardown posts a note to the reader proc (same `noted(NCONT)` trick
as `ioPumpStop`) so close/reset interrupts a blocked read instead of
waiting for EOF. Writes (`S/E/K`) go through one locked writer so
frames never interleave.

## Steps (test first, commit each)

0. Verify libdom calls against real source (DONE for call names;
   see verified table above — read from the local git-ignored
   `vendor/nsport/libdom`, branch `plan9`, because dev9p services
   refused connections). Remaining half, Scott on dev9p: ensure
   `/tmp/nsport` is present with `fetch clone http` done, build
   libdom (and its deps) with `mk` there, and record the exact
   include/lib paths in this plan. Test: a hello-world in `/tmp`
   on dev9p includes the libdom headers, creates a
   document/element/text node with the verified calls, and prints
   the tag/text back. Fails before (no `/tmp/nsport` build),
   passes after. Only `/tmp` is written on dev9p.
1. Extract the decoder from [dompeer.c](dompeer.c) into reusable C
   used by both `dompeer` and `domfs`, no behaviour change. Test:
   existing `domtest/domblock/domreset` still `result PASS` on both
   sides (supervisor-run, see below).
2. domfs file server (`tree`/`dump`/`ctl`) + apply for `S c n a t P`.
   Test: `libdomtest` phase 1 only; `dump` assertion fails before
   (no domfs), passes after. `dompeer` tests unchanged.
3. `e` + `ctl click` + `E` + mutation batch (full test page above).
   Test fails before (no event, `dump` unchanged), passes after.
4. Browser-side pump + `ctl reset`/close cleanup. Test:
   `domblock`-style delayed event through domfs, and a two-session
   reset run; run 2 times out before, passes after.

Each step: show the failing output first, then the passing output,
and commit with a plain subject (repo style, e.g. `browser: apply
page batches to libdom`), no attribution lines. Never push.

Run by Scott on dev9p (I do not run these; standing OK noted —
stage only under `/tmp` there, and leave the stale vtfs sessions
3-6 alone): build with `mk -f dompeer.mk` plus the new domfs target
against `/tmp/nsport`, stage `dom.js` and the test page in `/tmp`,
then `rc domtest.rc /path/to/vp98`, `rc domblock.rc /path/to/vp98`,
`rc domreset.rc /path/to/vp98`, and the new
`rc libdomtest.rc /path/to/vp98` in the same style (posts the pipe,
`vp98 -B`, checks both logs for `result PASS`).

## Questions (all answered)

1. libdom source: `netsurf-plan9/nsport` (branch `plan9`) built on
   dev9p under `/tmp/nsport`; see "libdom source" above and
   `/home/scott/Repo/hyper9/docs/NETSURF.md`. Nothing is vendored
   into this repo.
2. domfs shape: file server with `tree`/`dump`/`ctl` (decided);
   assertions read `dump`, clicks are written to `ctl`.
3. Event dispatch: domfs listener table only (decided); libdom
   event targets are not used.
4. Payloads: defined only as the test page needs them (decided) —
   `S K c t a n e E P` plus proven `Q` framing with no sender; all
   other letters deferred with no payload.

