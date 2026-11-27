# vp98 — V8 behind a 9P file server

`vp98` is a small APEX program for 9front/amd64 that embeds the V8 built by
`util/v8/build-v8.py` and exposes it as a 9P2000 file server.  It publishes
`/srv/<name>` with the usual pipe + `/srv` idiom, so any process can mount it
with the stock `mount` command and drive JavaScript with ordinary shell tools.

It is deliberately a facade over an existing engine, not a new runtime: no
JIT (the engine is built in lite/jitless mode), no modules, no workers inside
the sandbox.  Each run gets a fresh V8 context, and a watchdog thread stops
runaway scripts.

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

`clone`, `status`, `out`, `val` and `err` are read-only in practice; writing
`src` appends sequentially, and writing `out`/`err`/`val` at offset 0 clears
them.  Directories are read-only.  Jobs are removed with `echo remove > ctl`
or `rm` of the job directory.

## How a script flows

```
id=`{cat /n/vp98/clone}
echo 'print(6*7)' > /n/vp98/$id/src
echo run > /n/vp98/$id/ctl
cat /n/vp98/$id/out          # 42
cat /n/vp98/$id/status       # ok 1ms
```

`run` is **synchronous**: the write returns when the script finishes (or the
job's timeout expires, default 5000 ms, set with `echo 'timeout 300' > ctl`).
The server is single-threaded, so one run blocks other requests; the watchdog
calls `Isolate::TerminateExecution()` from a helper thread, which is what
makes a `while(1){}` recoverable.  A fresh context is created for every run,
so globals do not leak between jobs, and `reset` clears the job's text.

Limits: 16 jobs, 1 MiB of source, 1 MiB of output per job.

## Build

The V8 side needs the single-library target; it reuses the objects the d8
build already produced:

```sh
cd ~/Repo/v8
gn gen out/harvey-x64              # args.gn has v8_monolithic = true
ninja -C out/harvey-x64 v8_monolith

cd ~/Repo/harvey
python3 util/v8/vp98/build.py      # -> build/vp98/vp98.elf
```

`build.py` reads the compile flags GN uses for `obj/d8/d8.o` (the same
`V8_LITE_MODE`, `V8_JITLESS`, `-D__harvey__`, include paths and target) and
links the monolith with the APEX driver, libc++ and `libap`.

## Run and test on 9front (dev9p)

Copy `build/vp98/vp98.elf` to the machine as `vp98`, then:

```sh
vp98 -s vp98 &
mount -n /srv/vp98 /n/vp98
```

`util/v8/vp98/test.rc` does that and checks the protocol end to end: clone,
src readback, `print`, completion values, fresh contexts, exceptions,
JSON, BigInt, a timeout followed by a successful run, and removal.  On dev9p:

```sh
rc /usr/scott/bin/vp98test.rc /usr/scott/bin/vp98
```

It prints `ok`/`FAIL` lines and `PASS`/`FAIL`, and exits non-zero on failure.

## Notes

- This is not a security boundary: whatever can mount the server can run
  JavaScript with the server's privileges.  Publish it in a namespace where
  that is intended.
- `Intl`, `WebAssembly`, modules and `Worker` are absent because of the V8
  build configuration (`v8_enable_i18n_support=false`,
  `v8_enable_webassembly=false`, lite/jitless mode).
- The 9P implementation covers version, attach, walk, open, read, write,
  clunk, remove and stat; create/wstat are refused.  That is enough for
  `cat`, `echo`, `ls`, `mount` and `unmount`.
