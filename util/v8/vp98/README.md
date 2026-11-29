# vp98 — V8 behind a 9P file server

`vp98` is an APEX program for 9front/amd64 that embeds V8 and exposes it as a
9P2000 file server.  It publishes `/srv/<name>` with the usual pipe + `/srv`
idiom, so any process can mount it with the stock `mount` command and drive
JavaScript with ordinary shell tools.

It is a small runtime around an existing engine: a pool of worker threads,
one V8 isolate per worker, a fresh context per run, a timer/event loop, a
confined workspace API, and a bundler for multi-file programs.  The engine can be the lite/jitless build or the full JIT build
(Sparkplug + Maglev + Turbofan).

## Files it serves

```
/clone                 read: "<id>\n" (allocates a job)
/<id>/ctl              write: "run" | "start" | "reset" | "remove" | "timeout <ms>" |
                              "ns" | "workspace" | "app"
/<id>/src              read/write the script
/<id>/out              read the print() output of the last run
/<id>/err              read the exception or timeout text
/<id>/val              read the completion value, ToString()
/<id>/status           read "idle" | "queued" | "running" | "ok <ms>ms" | "error <ms>ms"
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

`run` is synchronous for the writer: the write returns when the script and
its timers are done (or the job timeout expires).  The server does not block
while it runs, so other requests -- including other jobs -- are served at the
same time.  Each run gets a fresh context, so globals do not leak between
jobs.

`echo app > ctl` puts the job on the dedicated app isolate: the context is
created on the first run and kept for later runs, so globals and functions
survive between evals.  `reset` drops it.  This is the engine the Duktape
bridge will sit on; ordinary jobs keep the fresh-context rule.

`start` is the asynchronous form: it queues the job and returns at once, and
`status` goes `queued` -> `running` -> `ok`/`error`.  A reader can watch `out`
grow while a job runs.  `reset` and `remove` are refused while a job is
queued or running, and a source write after `run`/`start` only affects the
next run (the worker takes a snapshot when it starts).

Jobs execute on a pool of worker threads, one isolate per worker; `-j n`
sets the pool size (default: the number of CPUs, capped at 4).  A watchdog
thread calls `Isolate::TerminateExecution()` at each job's deadline; the
event loop also cancels timers at that point, and the termination flag is
cleared before the next job on that worker.

Limits: 64 jobs, 1 MiB of source, 1 MiB of output per job.

## Host API

Globals available to a script:

- `print(...)` — join arguments with spaces, newline, into `out`.
- `setTimeout(fn, ms, ...args)`, `setInterval`, `setImmediate`,
  `clearTimeout`, `clearInterval`, `queueMicrotask`.
- `sched.now()` — monotonic milliseconds; `sched.stats()` — live task counts
  (`realtime`, `interactive`, `batch`); `sched.task(id)` — score, priority,
  slice and history for a timer; `sched.nice(id, n)` — set its nice value.
- `fs` — confined to the job's private workspace (0700, created under `-r`):
  - `fs.read(path)` / `fs.readbytes(path)`
  - `fs.write(path, data)` / `fs.append(path, data)` (string, ArrayBuffer,
    typed array)
  - `fs.open(path, mode)` — a duplex handle (`"r"`, `"w"`, `"a"`, `"r+"`,
    `"w+"`) with `read(n)`, `readbytes(n)`, `write(data)` and `close()`.
    A live channel such as a `-B` pipe must use one open handle, not a
    path open per call: the open itself is the connection.
  - `fs.list(path)`, `fs.stat(path)`, `fs.exists(path)`
  - `fs.mkdir(path)`, `fs.remove(path)`, `fs.root()`

Paths are relative; absolute paths and `..` that would leave the workspace
are rejected.  The API is synchronous within a job; other jobs run on their
own workers.

### Service mounts

`-M srvname:path` mounts a posted `/srv` service into the world, and
`-B srvname:path` binds a posted pipe or file (the mini-devdraw channel),
before the workers start.  The workers chroot to `-r`, so the service
appears at `/<path>` inside every job's namespace.  A browser posts its
DOM, draw or network servers and starts vp98 with the mounts a page needs:

```sh
vp98 -s page123 -r /tmp/page123 -M dom:/dom -M draw:/dev/draw
```

The page's `ns` job then reads and writes `/dom` with the ordinary `fs`
API, and an application can mount another vp98's job tree the same way.
The mount is made by the server before `rfork(RFNAMEG)`, so each worker's
copy contains it.

A `-B` channel is opened once for the life of the page:

```js
h = fs.open("/dom", "r+");
h.write(ops);            // bytes to the browser
frame = h.readbytes(4096); // events and replies from it
```

### Worker namespaces

Every worker takes a private namespace when it starts.  The worker thread
calls `rfork(RFNAMEG)` (a thread is its own Proc, so this changes only that
worker's mount table), binds the `-r` directory over `/`, then binds its own
`w<idx>` directory at `/work` and records the index in `w<idx>/id`.  The
isolate is created after the bind, so the threads it starts inherit the
table; mounts in one worker are invisible to the server and to the others.

The `-r` directory is therefore the worker's world.  A batch server's world
is the pool; an app server started with `-r /apps/foo` gives jobs only that
tree to see, and the app's empty mount points can be bound to its servers.
`/work` is where a worker's own mounts live.

Jobs keep the workspace sandbox by default: `fs` paths resolve inside
`/<id>` (the job directory below the world) and `..` cannot leave it.
`echo ns > ctl` switches that job's `fs` to the namespace: absolute paths
resolve from `/`, relative paths are taken from `/`, and `fs.root()` is
`/`.  `echo workspace > ctl` restores the sandbox.  In `ns` mode the kernel
mount table is the boundary instead of the server's path check.

That is the shape the app runner and the browser want: one app, or one page,
per worker, with only its servers mounted in its world.

### Timer scheduler

This follows ULE ("ULE: A Modern Scheduler For FreeBSD", Roberson, 2003) and
FreeBSD's `sched_ule.c`, reduced to one run queue per job (each worker
thread owns its queue):

- **Interactivity score**, 0–100, from voluntary sleep (`slptime`) and run
  time (`runtime`):
  - `runtime > slptime`: `50 + (50 - slptime/(runtime/50))`
  - `slptime > runtime`: `runtime/(slptime/50)`
  - equal: 50 (0 if both are zero)
  History decays once `slptime+runtime` exceeds 5 s (halved past 6/5 of that,
  scaled 4/5 otherwise).
- **Score below 30** is interactive.  Interactive tasks are queued in
  *current*, the rest in *next*; current is picked to empty, then the queues
  switch, so every runnable task is reached once per switch.
- **Slices**: interactive tasks get 10 ms; batch tasks get up to 140 ms scaled
  by score.  A callback that overruns its slice is charged the runtime and
  starts in *next*.
- **Nice** (−20..20 via `sched.nice(id, n)`) is added to the score.
- 0–1 ms timers and `setImmediate` are the realtime class and are picked
  first.  Microtasks are drained between tasks.

`sched.task(id)` exposes `score`, `prio`, `slice`, `runtime`, `slptime`,
`nice` and `class`; `sched.stats()` counts realtime/interactive/batch.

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
`NewSingleThreadedDefaultPlatform()`, so the platform has no background
threads and each worker's JIT compiles on that worker's thread; it is
unaffected.  Measured in vp98: a 20M-iteration integer loop takes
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
a bundled project, read-only modes, removal, per-worker namespaces and the
workspace sandbox inside them.
On dev9p:

```sh
rc /usr/scott/bin/vp98test.rc /usr/scott/bin/vp98
```

It prints `ok`/`FAIL` lines and `PASS`/`FAIL`, and exits non-zero on failure.

## Run on Harvey

vp98 also builds against the Harvey runtime and runs as a 9vm guest:

```sh
# kernel (writes build/harvey.elf and build/harvey.32bit)
cd ~/Repo/9vm
HARVEY=~/Repo/harvey HARVEY_BUILD_DIR=~/Repo/harvey/build/kernel \
    python3 build_kernel.py

# server and the guest-side test client
cd ~/Repo/harvey
# APEX runtime (once, and after any src/ap change)
make -C apex/src/ap OS=linux ARCH=amd64 APEX=$PWD/apex HARVEY=$PWD
python3 util/v8/vp98/build.py --v8 ~/Repo/v8 \
    --out ~/Repo/v8/out/harvey-x64-jit --platform harvey
sh util/v8/vp98/harvey/build.sh

# boot the client, which starts the server and drives it over 9P
9vm -m 2048 -boot build/vp98/hclient.elf build/harvey.32bit
```

`hclient` forks, execs the server with `-j 2`, mounts `/srv/vp98` and runs
the same checks `test.rc` uses for the core: print output, completion
value, JSON, an exception, and two jobs on the pool at once.
`util/v8/vp98/harvey/hclient.c` is the client; the boot override must lie
inside the directory 9vm serves, and the served tree needs `srv/` and
`mnt/` mount points (the o9 init rebinds `#s` over `/srv` after mounting
the host tree).

The APEX runtime is built from the tree's `src/ap` sources.  It exports
the POSIX socket entries as `pbind`, `paccept` and `plisten` (the standard
names come back through macros in `<sys/socket.h>`), so the Plan 9
`bind`/`accept`/`listen` in `libc.a` are the ones a program links.  vp98's
only remaining harness supplement is `harvey/mathsupp.c`, for the float
entry points libc++'s `libm_stub` lacks; the fresh libap provides
`malloc_usable_size`, `sysconf`, `linuxcompat`, the main-stack globals and
the rest of the math.

The kernel side needed the 9front mmap semantics ported: a 4 KiB minimum
physical block (Harvey's buddy allocator stopped at 2 MiB, so every
anonymous page cost a huge page), the larger segment table, a per-process
page-table restore after `mmuflushtlb()`, and `stopac()` taking the dying
process explicitly (sched clears `externup` first).  Details are in
`9front-port/TESTING.md`.

## Security

`-a` requires an authenticated attach.  vp98 implements the 9P `Tauth` fid
by proxying it to the user's factotum exactly as libauth's `fauth_proxy`
does: factotum runs p9any (p9sk1/dp9ik) and holds the keys, which a normal
login unlocks from **secstore** (or nvram).  No crypto is implemented in
vp98.  On success the authenticated `suid` becomes the attach user; on
failure an unauthenticated attach is accepted only when `-a` is not given.

The server side of a mount, for reference:

```sh
vp98 -a -s vp98 -r /tmp/vp98 &
mount /srv/vp98 /n/vp98          # client authenticates via factotum
```

Enforced:

- authenticated attach when `-a`; otherwise the attach `uname` (advisory);
- attach identity pinned with `-u` (default `/dev/user`), and the
  authenticated user must match it;
- per-owner job directories; `/srv/<name>` created 0600;
- 0700 job workspaces; `fs` paths cannot escape them;
- 9P modes: `src`/`ctl` 0600, `out`/`err`/`val`/`status` 0400.

Default workspace confinement is enforced by the server.  A worker can take
a private, kernel-enforced namespace, and `ns` gives a job that namespace
(`<root>/w<idx>`), but a reused worker keeps it across jobs; per-*job*
namespaces still need a process per run, and isolates share an address
space.  Hostile code wants process-per-app.  Keys live in factotum; vp98
never reads secstore itself.

## Notes

- `Intl` and `WebAssembly` are absent (`v8_enable_i18n_support=false`,
  `v8_enable_webassembly=false`); `String.prototype.normalize` is a no-op.
- The 9P implementation covers version, attach, walk, open, create (the
  synthetic files), read, write, clunk, remove and stat; wstat is refused.
- Mounting the server grants JavaScript execution as the server's user.
