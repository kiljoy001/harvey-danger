# vp98 — V8 behind a 9P file server

`vp98` is an APEX program for 9front/amd64 that embeds V8 and exposes it as a
9P2000 file server.  It publishes `/srv/<name>` with the usual pipe + `/srv`
idiom, so any process can mount it with the stock `mount` command and drive
JavaScript with ordinary shell tools.

It is a small runtime around an existing engine: one isolated context per run,
a timer/event loop, a confined workspace API, and a bundler for multi-file
programs.  The engine can be the lite/jitless build or the full JIT build
(Sparkplug + Maglev + Turbofan).

## Files it serves

```
/clone                 read: "<id>\n" (allocates a job)
/<id>/ctl              write: "run" | "reset" | "remove" | "timeout <ms>"
/<id>/src              read/write the script
/<id>/out              read the print() output of the last run
/<id>/err              read the exception or timeout text
/<id>/val              read the completion value, ToString()
/<id>/status           read "idle" | "running" | "ok <ms>ms" | "error <ms>ms"
```

`src` and `ctl` are 0600; `out`, `err`, `val` and `status` are 0400; job
directories are 0700 and owned by the attach user.  Directories are read-only;
jobs are removed with `echo remove > ctl` or `rm` of the job directory.

## How a script runs

```
id=`{cat /n/vp98/clone}
echo 'print(6*7)' > /n/vp98/$id/src
echo run > /n/vp98/$id/ctl
cat /n/vp98/$id/out          # 42
cat /n/vp98/$id/status       # ok 1ms
```

`run` is synchronous: the write returns when the script and its timers are
done (or the job timeout expires).  Each run gets a fresh context, so globals
do not leak between jobs.  A watchdog thread calls
`Isolate::TerminateExecution()` at the deadline; the event loop also cancels
timers at that point, and the termination flag is cleared before the next job.

Limits: 64 jobs, 1 MiB of source, 1 MiB of output per job.

## Host API

Globals available to a script:

- `print(...)` — join arguments with spaces, newline, into `out`.
- `setTimeout(fn, ms, ...args)`, `setInterval`, `setImmediate`,
  `clearTimeout`, `clearInterval`, `queueMicrotask`.
- `sched.now()` — monotonic milliseconds; `sched.stats()` — live task counts
  by class (`realtime`, `interactive`, `normal`, `batch`).
- `fs` — confined to the job's private workspace (0700, created under `-r`):
  - `fs.read(path)` / `fs.readbytes(path)`
  - `fs.write(path, data)` / `fs.append(path, data)` (string, ArrayBuffer,
    typed array)
  - `fs.list(path)`, `fs.stat(path)`, `fs.exists(path)`
  - `fs.mkdir(path)`, `fs.remove(path)`, `fs.root()`

Paths are relative; absolute paths and `..` that would leave the workspace
are rejected.  The API is synchronous, which matches the single-threaded
model.

### Timer scheduler

Timers are runnable at their deadline.  The scheduler is ULE-inspired: a task
that mostly sleeps (short timers, intervals that yield) is scored interactive
and outranks one that burns its quantum, which decays to batch; 0–1 ms timers
and `setImmediate` are realtime.  There is one run queue because the server
is single-threaded.  Microtasks are drained between tasks.

## Bundler

vp98 takes one script, so multi-file projects are flattened first:

```sh
python3 util/v8/vp98/bundle.py project/main.js -o build/bundle.js
```

The bundler resolves relative imports, `node_modules` (via `main`/`module`),
CommonJS `require`/`module.exports`, and common single-line ESM forms
(default/named/namespace/side-effect imports; default and named exports,
`export {..}`, `export {..} from`, `export * from`).  Multiline clauses,
dynamic `import()`, top-level await and package `exports` maps are not
supported.  The output is a self-contained IIFE that also runs under node
(with a `print` shim) and d8.

## Build

The V8 side needs `v8_monolithic = true` in the GN args; the lite build is:

```sh
cd ~/Repo/v8
gn gen out/harvey-x64
ninja -C out/harvey-x64 v8_monolith
cd ~/Repo/harvey
python3 util/v8/vp98/build.py                   # -> build/vp98/vp98.elf
```

The full-JIT build is the same with `v8_enable_lite_mode = false`; from this
tree:

```sh
python3 util/v8/build-v8.py --arch x64 --full --target d8
# creates out/harvey-x64-full and builds d8 (add v8_monolith as needed)
python3 util/v8/vp98/build.py --out ~/Repo/v8/out/harvey-x64-full \
    -o build/vp98/vp98-full.elf
```

`build.py` reuses the exact compile flags GN gives `d8.o` (target, includes,
`V8_LITE_MODE`, `V8_JITLESS`, `-D__harvey__`) and links the monolith with the
APEX driver, libc++ and `libap`.

### JIT note

V8's concurrent compilation trips a parking assertion
(`Check failed: old_state.IsParked()`) on this runtime when the default
multi-threaded platform is used; `--no-concurrent-recompilation` or
`--single-threaded` avoids it.  vp98 uses
`NewSingleThreadedDefaultPlatform()`, so its JIT compiles on the main thread
and is unaffected.  Measured in vp98: a 20M-iteration integer loop takes
465 ms on the JIT build versus 4245 ms on the lite build; d8 with
`--no-concurrent-recompilation` does the same loop in 26 ms.

## Run and test on 9front (dev9p)

Copy the ELF to the machine as `vp98`, then:

```sh
vp98 -s vp98 -r /tmp/vp98 &
mount -n /srv/vp98 /n/vp98
```

`util/v8/vp98/test.rc` checks the protocol end to end: clone, src readback,
print, completion values, fresh contexts, exceptions, JSON, BigInt, timeouts
(script and timer), the fs API and its sandbox, timer ordering,
`setInterval`/`clearInterval`, `setImmediate`/`queueMicrotask`/`sched.stats`,
a bundled project, read-only modes, and removal.  On dev9p:

```sh
rc /usr/scott/bin/vp98test.rc /usr/scott/bin/vp98
```

It prints `ok`/`FAIL` lines and `PASS`/`FAIL`, and exits non-zero on failure.

## Security

What is enforced today:

- The server records the attach user and only serves that user's job
  directories.  `-u` pins the name; the default is `/dev/user`.
- `/srv/<name>` is created 0600, so only the server's user can open the
  channel in that namespace.
- Job workspaces are private (0700) and the `fs` API cannot escape them.
- 9P modes are enforced (`src`/`ctl` writable, the rest read-only).

What is not: 9P `uname` is advisory, and local `/srv` + namespace ownership is
the trust boundary.  Exporting over the network needs authentication: a
`Tauth` fid implementing p9any/p9sk2, which means porting the server side of
libauth/libsec to APEX; the server key belongs in secstore (or a factotum
key), and clients authenticate through factotum.  That is the next security
phase.  Likewise, the workspace confinement is enforced by the server, not by
a kernel namespace; per-job kernel namespaces would need a worker process per
run with `rfork(RFNAMEG)`.

## Notes

- `Intl` and `WebAssembly` are absent (`v8_enable_i18n_support=false`,
  `v8_enable_webassembly=false`); `String.prototype.normalize` is a no-op.
- The 9P implementation covers version, attach, walk, open, create (the
  synthetic files), read, write, clunk, remove and stat; wstat is refused.
- Mounting the server grants JavaScript execution as the server's user.
