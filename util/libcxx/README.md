# Minimal libc++ for Harvey/APEX

This is the first rung of the Harvey C++ ladder: a real libc++ header tree and
a small library that is enough for `std::string`, `std::vector`, and
`std::map`. It builds a Harvey ELF and runs under 9vm.

```sh
../9vm/build_libcxx.py --run
```

The smoke test prints:

```text
hello 2 2 42 42
[init] PID 1 exited cleanly (), shutting down.
libc++ smoke test passed
```

It is deliberately not a full libc++ port yet.

## Rebuilding the archives

The amd64 runtime archive is built by the 9vm tree:

```sh
python3 ../9vm/build_libcxx.py --plan9front --library-only
```

That writes `build/libcxx/lib/libc++.a` (Harvey) and
`build/libcxx/lib/libc++.9front.a` (the same library with a pthread shim
compiled with `-DPLAN9FRONT`, where a thread installs its stack before
the rfork).  The amd64 toolchain links the 9front variant; `--library-only`
skips the test programs, whose links need a prebuilt APEX matching the
current headers.

The arm64 archive and its unwinder are built by:

```sh
python3 util/arm64/build_libcxx.py
python3 util/arm64/build_libunwind.py
```

Rebuild the archives whenever `compat.cpp`, `pthread.cpp` or the APEX
headers change.  An archive carried forward from an older tree once
shadowed APEX's `syscall()` with an ENOSYS stub (`compat.o` predated the
removal of that stub), so abseil's futex and raw stderr writes never
reached the kernel and V8's worker threads aborted.

## What the build does

- copies the libc++ headers into `build/libcxx/include/c++/v1` (API version 1,
  namespace `std::__1`),
- generates `__config_site` with threads, exceptions, RTTI, localization,
  wide characters, filesystem, random-device and time-zone support off,
- compiles the subset of libc++ sources needed by the containers:
  `string`, `stdexcept`, `exception`, `typeinfo`, `functional`, `memory`,
  `hash`, `algorithm`, `any`, `optional`, `variant`, `new_handler`,
  `new_helpers`, `verbose_abort`,
- builds `build/libcxx/lib/libc++.a`, including `compat.o`,
- links `util/libcxx/test_stl.cpp` against APEX (`crt0.o`, `libap.a`,
  `libc.a`, `libcxxabi.a`) and runs it with 9vm.

`ucc`'s C++ mode picks the tree up automatically when it exists:

```sh
HARVEY=$HOME/Repo/harvey $HOME/Repo/ucc/c++ util/libcxx/test_stl.cpp \
    -o build/libcxx/test_ucxx.elf
../9vm/9vm -boot build/libcxx/test_ucxx.elf build/harvey.32bit
```

The `-boot` path must be inside the Harvey checkout because 9vm's hostfs
resolves it relative to the host root.

## APEX compatibility shim

APEX's C headers predate C11 and carry a few Plan 9-isms. `compat.h` and
`compat.cpp` fill the gaps until they move into APEX proper:

- `lldiv_t` / `lldiv`
- `max_align_t`
- `int_fast16_t`, `int_fast32_t`, `uint_fast16_t`, `uint_fast32_t`
- `strtof` / `strtold` (currently via `strtod`, so float precision is
  approximate)
- `#define remove __remove` is undone so `std::ranges::remove` is not a macro
  casualty; `remove()` is re-declared and forwarded to `__remove`
- C++17 aligned `operator new`/`delete` (the APEX `libcxxabi` stub only has
  the unaligned forms)

## Deliberately off for now

Exceptions and RTTI **are** available.

Exception support is libunwind (DWARF, built by `../9vm/build_libunwind.py`)
plus libc++abi's `__cxa_*` runtime and `__gxx_personality_v0`, compiled into
`libc++.a`.  Unwinding runs destructors, so RAII works:

```text
  unwound through main-guard
caught: boom
```

Harvey has no dynamic loader, so libunwind finds `.eh_frame` through a
`dl_iterate_phdr()` shim (compat.cpp) that reports the single static image
using the ELF header lld exposes as `__ehdr_start`.

RTTI **is** available: libc++ is built with `-frtti`, and
`libcxxabi/src/private_typeinfo.cpp` (compiled into `libc++.a`) provides the
`__class_type_info` hierarchy and `__dynamic_cast`.  `dynamic_cast<Ptr>` and
`typeid` work; the reference form of `dynamic_cast` would need exceptions.
- **Threads** — real.  A pthread is an `rfork(RFPROC|RFMEM)` process, which
  the kernel schedules independently.  `semacquire`/`semrelease` on a word of
  shared memory are Plan 9's equivalent of a futex.

  Three things make it work:

  * RFMEM shares data, bss and heap but **not** the stack, so the main
    thread is moved onto a heap-allocated stack before `main` runs, and
    thread stacks are malloc'd.  Anything a thread can name is then shared.
  * The child leaves the parent's stack inside the assembly `rfork` wrapper,
    before any C code can touch it.
  * Each thread gets its own TLS block: `.tdata` is copied, `.tbss` is
    zeroed, and the thread pointer is published through `#p/<pid>/tls`.

  `mmap` comes from a single arena reserved at startup.  `rfork` copies the
  segment table, so a mapping created *after* a thread starts would not exist
  in that thread -- lld hits this, because its thread pool is created before
  the output file buffer is mapped.  One pre-shared arena keeps every thread
  looking at the same mappings.  It sits below the kernel's exec area
  (`NIXCALL`), because `sysexec` builds the argument vector on a temporary
  stack there.

  LLVM, Clang and lld all build with `LLVM_ENABLE_THREADS=ON`; the resulting
  toolchain compiles and links in the guest, and lld links correctly with
  `--threads=2/4/8`.  `std::thread`, `std::mutex`, `std::condition_variable`,
  `std::async`/`std::future` and `thread_local` all work.

  `errno` is per thread: APEX declares it `__thread`, so each rfork thread's
  TLS block holds its own copy.  `test_errno.cpp` parks two threads with
  different values, has each perform a failing `open()`, and checks that both
  the values and the failure stay local:

  ```text
  errno-ok main=33 a=11/2 b=22/2
  ```

  stdio is locked.  Each `FILE` has a recursive lock: `__lockfile` returns
  1 when the call acquired it and 0 when the thread already held it, which
  is what the existing musl-style `FLOCK`/`FUNLOCK` and `fgetc`/`fputc`
  paths expect.  The owner token is the address of a thread-local variable,
  so no lookup is needed, and the lock word is a semaphore that blocks in
  the kernel only on contention.  The open-file list has its own lock,
  always taken before a stream lock so `fflush(NULL)` and `fclose` cannot
  deadlock.  Caller-allocated `FILE`s inside `snprintf`/`sscanf` stay
  unlocked, since they are private to the call.

  `test_stdio.cpp` has four threads write 200 records each through one
  `FILE` and then checks every line:

  ```text
  stdio-ok lines=800 bad=0 seen=800
  ```

  `flockfile`/`ftrylockfile`/`funlockfile` are there for programs that hold
  a stream lock by hand; nesting is counted per `FILE`, and a thread that
  does not own the lock gets `-1` from `ftrylockfile`:

  ```text
  flock busy=1
  ```

  The C++20 concurrency primitives work too: `std::latch`, `std::barrier`,
  `std::counting_semaphore`, `std::jthread`/`stop_token` and
  `std::atomic<T>::wait`/`notify_*`.  libc++'s `atomic.cpp` provides the
  wait/notify runtime and `barrier.cpp` the barrier algorithm.  Harvey has
  no futex syscall, so `apply-llvm-patches.py` makes `atomic.cpp` take
  libc++'s portable poll-with-backoff platform layer instead of the Linux
  futex one.

  ```text
  cxx20 latch=1 barrier=1 sema=1 atomic=1 jthread=1
  ```

  Sub-second waits are real: `nanosleep`/`usleep` live in APEX over the
  millisecond sleep syscall, and `pthread_cond_timedwait` uses the kernel's
  timed semaphore (`tsemacquire`) instead of polling.  A timed-out waiter
  unlinks its stack node under the condition variable's lock, so a racing
  signal cannot touch a dead frame.
- **std::filesystem** — supported.  libc++'s own sources are patched to call
  `__stat_ap`/`__fstat` directly (`apply-llvm-patches.py`), because defining
  real `stat`/`fstat` symbols would capture Plan 9's three-argument `stat`
  and recurse.  The `*at()` family is implemented over `fd2path` plus a small
  fd-to-path table, and compiler-rt's 128-bit division builtins are compiled
  in for the filesystem clock.
- **locale data** — Harvey has one C locale; `locale_stub.cpp` implements the
  POSIX `*_l` entry points libc++ calls, plus `newlocale`/`uselocale`.
- **libm** — APEX ships almost no math library, so `libm_stub.cpp` supplies
  the C99 functions LLVM needs, using x87 instructions.
- **`__cxa_thread_atexit`** — missing from APEX's libcxxabi stub; compat.cpp
  registers the destructor per thread and runs it at process exit.

- **`std::exception_ptr`** — exception.cpp is compiled in libc++abi mode
  (`LIBCXX_BUILDING_LIBCXXABI`) so the `__cxa_*` implementation is used
  rather than libc++'s "not yet implemented" fallback.  That pulls in
  libc++abi's `stdlib_exception`, `cxa_handlers` and `cxa_default_handlers`;
  `bad_cast`/`bad_typeid` are defined in compat.cpp to avoid a second
  `std::type_info` destructor.

- **`__cxa_demangle`** — libc++abi's real demangler (`cxa_demangle.cpp` plus
  the `demangle/` headers) is compiled in, so `abi::__cxa_demangle` and crash
  traces produce readable names:

  ```text
  demangle status=0 name=foo(int)
  ```
- **charconv and `<format>`** — `charconv.cpp` is built, including the
  floating-point paths.  `src/include/shared/` is populated from the libc
  project at build time (upstream does the same) and the Ryu tables under
  `src/ryu/` are compiled in.  `std::format` is header-only in this snapshot
  and builds on float `to_chars`, so it works as well:

  ```text
  charconv float=3.14159 parsed=3.14159 err=0 int=12345/12345 format=42 harvey 3.14
  ```

  `std::print`/`std::println` come from `print.cpp` (on POSIX it only needs
  `isatty`): `print 42 harvey`.

## Next rungs

1. Locale data and facets.  libc++'s `locale.cpp` is built, but Harvey has
   one C locale; the POSIX `*_l` entry points are stubs.
2. `std::exception_ptr`/`std::nested_exception` round-trip tests, and
   `-fno-exceptions` builds of the library for size.
