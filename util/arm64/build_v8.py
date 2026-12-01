#!/usr/bin/env python3
"""Build V8's d8 shell for Harvey/ARM64.

V8 is the second application language in this system (Dis is the first):
a JavaScript engine in the boot image, so a program can be written
without C.  It is a normal ELF, not part of the kernel: build_userland.py
embeds build/arm64-v8/d8 in the boot archive as /boot/d8, and test_dis.py
also stages it on /dis, so it can be shown to run from a 9P mount.

What this does:

  1. writes <v8>/harvey/BUILD.gn, the toolchain definition: our
     util/arm64/aarch64-clang, which is clang with Harvey's APEX headers,
     libap.a and libc.a, linked static at aarch64-unknown-linux-elf;
  2. writes <v8>/out/harvey/args.gn - one shared snapshot, no
     WebAssembly, no i18n, no pointer compression, no sandbox;
  3. runs gn and ninja for the d8 target;
  4. strips the result into build/arm64-v8/d8.

    python3 util/arm64/build_v8.py
    python3 util/arm64/build_v8.py --v8 /path/to/v8
    python3 util/arm64/build_v8.py --d8 /path/to/an/existing/d8

Prerequisites for a full build: a V8 checkout with its dependencies
(gclient sync; the checkout's own buildtools/linux64/gn is used), and
this tree's build/arm64-libc and build/arm64-libcxx, which the ordinary
userland build produces.  A first build takes about an hour; later ones
rebuild only what changed.  --d8 stages a binary that was built
elsewhere, which is what a machine without the toolchain can do.
"""

from pathlib import Path
import argparse
import os
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/arm64-v8"
D8 = OUT / "d8"
# The `sys` object: files and directories, which on this system are also
# the namespace, /net and every 9P mount.  Kept as a patch so a pristine
# V8 checkout gets it.
SYS_PATCH = ROOT / "util/arm64/v8-sys.patch"

# The toolchain.  {harvey} is this tree; aarch64-clang picks up
# build/arm64-libc, build/arm64-libcxx and build/arm64-apex from it.
TOOLCHAIN = """\
# Harvey/ARM64 target toolchain for the V8 build.
# Written by util/arm64/build_v8.py; edit that, not this.
import("//build/toolchain/gcc_toolchain.gni")

single_gcc_toolchain("harvey_arm64") {{
  cc = "{harvey}/util/arm64/aarch64-clang"
  cxx = "{harvey}/util/arm64/aarch64-clang++"
  ar = "llvm-ar"
  ld = "{harvey}/util/arm64/aarch64-clang++"
  nm = "llvm-nm"
  readelf = "llvm-readelf"
  extra_cppflags = "-Wno-unknown-warning-option -Wno-shorten-64-to-32 -Wno-implicit-fallthrough -Wno-invalid-noreturn -Wno-unused-const-variable -Wno-ctad-maybe-unsupported -Wno-unused-function -D__harvey__"

  toolchain_args = {{
    current_cpu = "arm64"
    current_os = "linux"
    is_clang = true
    use_custom_libcxx = false
    use_custom_libcxx_for_host = false
    use_sysroot = false
    v8_current_cpu = "arm64"
  }}
}}
"""

# One shared (non-component) build.  Lite mode keeps the heap small
# enough for the phone; the sandbox and pointer compression are off
# because Harvey's mmap gives us pages, not address-space reservations.
ARGS = """\
is_debug = false
target_cpu = "arm64"
target_os = "linux"
is_clang = true
custom_toolchain = "//harvey:harvey_arm64"
use_custom_libcxx = false
use_custom_libcxx_for_host = true
use_sysroot = false
v8_enable_lite_mode = true
v8_enable_webassembly = false
v8_enable_i18n_support = false
is_component_build = false
v8_enable_sandbox = false
v8_enable_pointer_compression = false
v8_enable_pointer_compression_shared_cage = false
v8_enable_external_code_space = false
clang_use_chrome_plugins = false
use_cppgc_clang_plugin = false
arm_control_flow_integrity = "none"
v8_control_flow_integrity = false
is_ubsan = false
is_asan = false
is_tsan = false
is_msan = false
v8_use_metagen = false
v8_enable_temporal_support = false
v8_use_external_startup_data = false
"""


def run(cmd: list[str], cwd: Path) -> None:
    print("+ " + " ".join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def gn_command(v8: Path) -> str:
    local = v8 / "buildtools/linux64/gn"
    if local.is_file():
        return str(local)
    found = shutil.which("gn")
    if found is None:
        sys.exit("no gn: put it in <v8>/buildtools/linux64/gn or on PATH")
    return found


def apply_sys_patch(v8: Path) -> None:
    src = v8 / "src/d8/d8.cc"
    if "Shell::SysOpen" in src.read_text():
        print("sys binding: already applied", flush=True)
        return
    run(["git", "apply", str(SYS_PATCH)], v8)


def strip_copy(src: Path) -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    stripper = shutil.which("llvm-strip") or shutil.which("strip")
    if stripper is None:
        shutil.copy(src, D8)
    else:
        run([stripper, "-o", str(D8), str(src)], ROOT)
    D8.chmod(0o755)
    print(f"d8: {D8} ({D8.stat().st_size} bytes)", flush=True)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--v8", type=Path,
                    default=Path(os.environ.get("V8", "/home/scott/Repo/v8")),
                    help="V8 checkout (default $V8 or /home/scott/Repo/v8)")
    ap.add_argument("--harvey", type=Path, default=None,
                    help="tree whose util/arm64/aarch64-clang, build/arm64-libc "
                         "and build/arm64-libcxx the toolchain uses (default: "
                         "this tree if it has them, else /home/scott/Repo/harvey)")
    ap.add_argument("--d8", type=Path,
                    help="stage this d8 instead of building one")
    ap.add_argument("--no-strip", action="store_true",
                    help="keep the debug information (much bigger)")
    args = ap.parse_args()

    if args.d8 is not None:
        if not args.d8.is_file():
            sys.exit(f"no d8 at {args.d8}")
        OUT.mkdir(parents=True, exist_ok=True)
        if args.no_strip:
            shutil.copy(args.d8, D8)
            D8.chmod(0o755)
            print(f"d8: {D8} ({D8.stat().st_size} bytes)")
        else:
            strip_copy(args.d8)
        return

    v8 = args.v8.resolve()
    if not (v8 / "BUILD.gn").is_file():
        sys.exit(f"{v8} is not a V8 checkout")
    # The toolchain is our aarch64-clang from a Harvey tree, and it needs
    # that tree's build/arm64-libc and build/arm64-libcxx.  A worktree that
    # has only built the kernel does not have libcxx; use the checkout
    # that does.
    harvey = args.harvey
    if harvey is None:
        harvey = ROOT
        if not (harvey / "build/arm64-libcxx/include/compat.h").is_file():
            harvey = Path("/home/scott/Repo/harvey")
    harvey = harvey.resolve()
    if not (harvey / "util/arm64/aarch64-clang").is_file():
        sys.exit(f"{harvey} has no util/arm64/aarch64-clang")
    if not (harvey / "build/arm64-libcxx/include/compat.h").is_file():
        sys.exit(f"{harvey} has no build/arm64-libcxx; build the userland there")
    print(f"toolchain: {harvey}", flush=True)

    apply_sys_patch(v8)

    (v8 / "harvey").mkdir(exist_ok=True)
    (v8 / "harvey/BUILD.gn").write_text(TOOLCHAIN.format(harvey=harvey))
    (v8 / "out/harvey").mkdir(parents=True, exist_ok=True)
    (v8 / "out/harvey/args.gn").write_text(ARGS)

    run([gn_command(v8), "gen", "out/harvey"], v8)
    run(["ninja", "-C", "out/harvey", "d8"], v8)
    strip_copy(v8 / "out/harvey/d8")


if __name__ == "__main__":
    main()
