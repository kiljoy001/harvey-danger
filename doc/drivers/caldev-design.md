# caldev: the calendar device

`caldev` publishes a family calendar as 9P files, and syncs it with a
CalDAV server.  It replaces `util/fleet/calendar-sync.py`, which is a
read-only bridge: it reads Evolution's local cache and rewrites the tile
files, so something else has to be the CalDAV client and the data never
gets back to the server.

This is a design for review; there is no code yet.

## Protocol order

1. **RFC 5545 (iCalendar)** first.  Everything else is transport.  A
   correct recurrence engine and a correct parser/serializer are the
   whole problem; CalDAV only moves the objects.  The first milestone is
   `caldev` serving the existing tile files from a directory of `.ics`
   objects, with no network at all.
2. **RFC 4791 (CalDAV) client**, replacing the Evolution cache as the
   data source: `PROPFIND` for the principal and `calendar-home-set`,
   `PROPFIND`/`REPORT calendar-query` and `calendar-multiget` for objects
   and ETags, `PUT` and `DELETE` with `If-Match`, and **RFC 6578
   `sync-collection`** tokens for incremental pulls.
3. **Later, only if a feature needs it**: RFC 6638 scheduling
   (`iTIP`/`iMIP`, `schedule-inbox`/`schedule-outbox`) when we want
   invitations; `jCal`/`xCal` (RFC 7265/6321) only if a peer refuses
   `text/calendar`.

Rationale: a CalDAV client without a recurrence engine shows the wrong
calendar, and a recurrence engine with no transport is still useful
offline.  The reverse -- a sync client bolted to a half parser -- is how
`calendar-sync.py` ended up depending on Evolution for the hard part.

## Shape: a user-level 9P server, not a kernel device

`caldev` is a user process serving 9P, like `ext2srv`, `pmicfs` and
`u9fs`; it is not a `#` device.

- Nothing in it is hardware.  The kernel device mechanisms (`#P` claims,
  DMA, interrupts) are for devices; a calendar has none.
- The work is file-shaped: objects are stored, indexed by date and
  served.  A 9P server is the Plan 9 way to publish that, and it is what
  the tablet already mounts (`fleet/`).
- It speaks TLS and HTTP to the outside world.  That belongs in a user
  process with `libsec`, `factotum` and `webfs`-style I/O, not in the
  kernel.
- A broken sync must not take the machine with it: a user process can be
  killed and restarted, and a crash leaves the published tree intact.

The one kernel-side convenience it needs -- a wall clock and an RTC
alarm -- is already there (`pmicfs` date file, `#P` RTC node).

## Language: C on Harvey libc

`caldev` is C.  Limbo/Dis is the wrong tool for this daemon, for reasons
that are specific to where `disvm` is today:

- **The Dis VM is one thread.**  `util/arm64/emu/disvm.c` and the
  `kproc` stop-gap say it plainly: with no thread-backed `kproc`, a
  blocking syscall blocks the only VM.  A CalDAV client blocks on DNS,
  on `connect`, on TLS handshake, on `read` of a slow server, and on
  `sleep` between retries.  In the current VM any of those would freeze
  the whole module -- including the 9P server that answers the tablet's
  reads.  That is not a scheduling nuisance; it is a hang.
- **No TLS in the VM.**  `libsec`/`libmp` are C libraries linked into the
  host, and credentials come from `factotum` over 9P; the Dis side has
  neither.  Doing CalDAV over TLS from Limbo would mean writing a TLS
  client in Limbo first.
- **The parser has to run over untrusted input.**  C with a real
  allocator, explicit error paths and `setjmp`-style unwinding is the
  conventional choice; the alternative is a second, slower
  implementation in a VM that cannot fault-isolate a runaway module.

The Dis side is not excluded from the *product*: a Limbo application can
read `caldev`'s files over 9P and draw them through the `Panel` module
(`util/arm64/emu/panel.m`), which is the natural place for the calendar
view later.  The daemon that touches the network and owns the data is C.

If a threaded `kproc` ever lands (a thread-backed scheduler and a
per-thread `up`), this decision is worth revisiting for the *renderer*,
not for the sync daemon.

## The tree

### What the tablet reads today

`util/fleet/calendar-sync.py:7-9` writes, and the tile at
`util/fleet/apps:10-15` points at:

```
calendar/index       schema=calendar; per-day blocks of date=, title=, status=
calendar/<date>      day details: "HH:MM  summary  (location)", "All day", "No events."
calendar.status      "1 year · N events"
```

`index` is a libtab document (`schema=calendar`, blank line between
blocks), written at `calendar-sync.py:110-134`; `calendar/<date>` is
plain text, one event per line; `calendar.status` is the one-line tile
subtitle (`calendar-sync.py:135-137`).  Wada's Calendar tile reads
`snap=fleet/calendar.status` and opens `context=calendar:`.

**These three names keep their exact format.**  They are generated, not
authored, and nothing outside `caldev` needs to know the new tree.

### The new tree

```
caldev/
	ctl			rc-like commands and status
	status			one line, like calendar.status
	sync/			sync state
		log		last run: time, result, counts
		state		sync token, per-collection ctag/etag
	calendar/		the objects, one file per VEVENT
		<uid>		raw .ics as received, one VEVENT
		tasks/		one file per VTODO
	expanded/		generated occurrence views
		day/<date>	instances on that date, local time
		range/<from>-<to>	instances in a range
	index			the tile page (format above, unchanged)
	index.tmp		written then renamed
	<date>			day view (format above, unchanged)
	.status.tmp
```

- `calendar/<uid>` holds the **raw object** as the server sent it:
  properties we do not understand are preserved byte for byte, because
  an edit must round-trip them (`X-`, `ATTACH`, `VALARM`, vendor
  properties).
- `expanded/day/<date>` and `expanded/range/...` are derived: local-time
  instances after recurrence expansion, one instance per block with
  `instance=` (the RECURRENCE-ID, or the start when the object does not
  recur) and `start=`/`end=`.  Everything under `expanded/` is
  discardable and rebuilt from `calendar/`; a client may cache it.
- `index` and `<date>` are generated from `expanded/`, so the tablet's
  view and the app's view cannot disagree.
- `sync/state` holds the RFC 6578 `sync-token` per collection, plus each
  object's ETag.  It is the only file a sync needs to resume.

`calendar/<uid>` rather than `calendar/<date>` in the object tree is
deliberate: an event's identity is its UID, not its date, and a moved
event must not look like a delete plus a create.

## Sync

The client keeps one CalDAV collection per configured calendar and runs
this loop:

1. `PROPFIND` on the calendar home for `getctag` (cheap dirty check).
2. If a `sync-token` exists, `REPORT sync-collection`; otherwise
   `REPORT calendar-query` (`VTODO` and `VEVENT`, `expand`=off: keep the
   master plus exceptions) and then `calendar-multiget` for the bodies.
3. For each href: new or changed ETag -> replace `calendar/<uid>`;
   a `404` in the sync report -> remove it.
4. Record the new token and ETags atomically (`sync/state.tmp` then
   `rename`), then rebuild `expanded/`, `index`, `<date>` and `status`.
5. Edits from the device (a later `ctl` verb) become `PUT` with
   `If-Match: <etag>`; `DELETE` likewise.  A `412` means "pull first,
   then re-apply", which is reported, never silently merged.

Objects are used as the server gives them: recurrence expansion is ours,
not the server's, because the tablet must work offline and different
servers disagree about `expand`.

## Credentials

No password ever lives in `caldev`'s tree.  The account is a
`factotum` key: `proto=pass service=caldav server=<host> user=<user>`,
read by name with `auth_getkey` (the same path `mount`/`webfs` use), and
TLS through `tlsClient` with the server's key checked by
`okCertificate`.  The ctl file names the *key*, not the secret:

```
ctl:  sync calendar=family url=https://dav.example/family/ key=caldav/family
```

For a local Radicale in tests, a `proto=pass` key with `role=client` is
issued into a temporary `factotum` and the URL is `http://` (or
`https://` with a test CA).

## Errors and offline

- Every sync phase has a deadline; a stalled `connect` or TLS handshake
  is aborted, logged with the phase name, and retried at the next timer.
- A failed sync never touches `calendar/`: the published tree stays at
  the last good state, which is what a wall calendar must do.  A
  **successful** sync rewrites `sync/state` and then the views; a crash
  between the two leaves stale views that the next run rebuilds.
- `sync/log` keeps the last run (`ok`, `partial`, `offline`, `auth`,
  `parse: <line>`), and `status` says `offline · last sync <age>` when
  the last attempt failed, so the tile subtitle tells the truth.
- A malformed object is stored under `calendar/rejected/<uid>` with the
  reason, and does not block the rest of the collection: one bad event
  must not empty a family's calendar.
- Offline edits are queued as `calendar/outbox/<uid>` and replayed with
  `If-Match` when the network returns; a conflict is surfaced in
  `sync/log`, not resolved silently.

## Tests

All of it runs under QEMU on the arm64 Harvey image; the board is not
touched.

**RFC 5545 conformance** (`util/arm64/test_caldev_ics.py`):

- recurrence: `DAILY`/`WEEKLY`/`MONTHLY`/`YEARLY`, `INTERVAL`;
  `BYDAY` including ordinals (`3TU`, `-1FR`), `BYMONTHDAY` negative,
  `BYSETPOS` with `BYDAY`, `BYMONTH`, `WKST` affecting `WEEKLY;INTERVAL`;
- `UNTIL` versus `COUNT`, inclusive `UNTIL`, `UNTIL` in UTC against a
  local `DTSTART`;
- DST: an event at 02:30 local across a spring-forward and a fall-back,
  a weekly series that crosses the transition, a `TZID` with a
  `VTIMEZONE` we do not have a rule for;
- floating (`DTSTART` with no `TZID`/`Z`), UTC (`...Z`), and `TZID`
  forms of the same instant;
- `RDATE`/`EXDATE`, `RECURRENCE-ID` exceptions, all-day versus timed,
  `DURATION` versus `DTEND`, overlapping and zero-length events.

**Round-trip**: parse and re-serialize objects with unknown properties,
parameters, folding at 75 octets, escaped commas/semicolons/newlines,
and the `VERSION`/`PRODID`/`CALSCALE` header; the output must be
semantically identical and keep every unknown property.

**CalDAV against Radicale** on pop-os: create a collection, sync into an
empty `caldev`, add/move/delete on the server, sync again and check the
published tiles; edit from the device and `PUT` with `If-Match`; force a
`412`; interrupt a sync mid-run and check the tree is unchanged; a local
`sync-token` expiry (Radicale restart) falling back to a full query.

**Offline**: stop the server, sync (expect `offline`, tree untouched),
edit, restart, sync (expect the queued `PUT` to land).

## Open questions for Scott

1. **One manifest or many?**  `ctl` currently implies a list of
   collections (`sync calendar=family url=... key=...`).  Should that
   list be a file (`config`) edited by hand, or one `ctl` write per
   collection that persists?
2. **Tasks and meals.**  `VTODO` is in the tree above; meal plans and
   lists in the Skylight sense are not calendar objects.  Do they belong
   in `caldev` (as `tasks/` and `lists/` alongside), or in a separate
   service that reuses the same tile format?
3. **Write path for the device.**  The product is a wall calendar with
   no keyboard; edits come from a phone today.  Does `caldev` need a
   `PUT`-capable edit path now, or is read-only sync enough for the
   first build?
4. **Timezone source.**  We take `TZID` rules from the object's
   `VTIMEZONE` when present; when absent, from what -- the system zone
   (`/env/timezone`), a shipped tzdata, or reject?  This decides how
   much of RFC 5545 Appendix B we need.
5. **`calendar-sync.py` retirement.**  Once `caldev` serves the tiles,
   does the systemd timer on the laptop go away entirely, or does it
   keep running against Evolution for accounts we have not migrated?
