#!/usr/bin/env python3
"""Build 32-bit ARMv7-A Harvey userland (/boot/init, rc, libbio, core cmds)."""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import os
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(os.environ.get("ARM32_USER_OUT", ROOT / "build/arm32-user"))
LIBC = Path(os.environ.get("ARM32_LIBC", ROOT / "build/arm32-libc/libc.a"))
CC = os.environ.get("ARM32_CC") or shutil.which("clang-23") or "clang"
LD = os.environ.get("ARM32_LD") or shutil.which("ld.lld") or "ld.lld"
AR = os.environ.get("ARM32_AR") or shutil.which("llvm-ar-23") or "llvm-ar"

USER_BASE = 0x00020000
PAGE_SIZE = 0x1000

RC_SOURCES = [
    "code.c", "exec.c", "getflags.c", "glob.c", "havefork.c", "here.c",
    "io.c", "lex.c", "pcmd.c", "pfnc.c", "plan9.c", "simple.c", "subr.c",
    "trap.c", "tree.c", "var.c",
]

RC_STRING_SOURCES = [
    "s_alloc.c", "s_nappend.c", "s_reset.c", "s_unique.c", "s_terminate.c",
    "s_putc.c", "s_grow.c", "s_copy.c",
]

SIMPLE_CMDS = [
    "echo", "cat", "ls", "ps", "mkdir", "mount9", "unmount", "bind", "rm",
    "sleep", "date", "wc", "xd",
]

COMMON_FLAGS_EXTRA = []
if os.environ.get("ARM32TESTFORKSTRESS") == "1":
    COMMON_FLAGS_EXTRA.append("-DARM32TESTFORKSTRESS=1")
if os.environ.get("ARM32TESTTEXT") == "1":
    COMMON_FLAGS_EXTRA.append("-DARM32TESTTEXT=1")

COMMON_FLAGS = [
    "--target=armv7a-none-eabi",
    "-march=armv7-a",
    "-mfloat-abi=softfp",
    "-mfpu=vfpv3-d16",
    "-mno-unaligned-access",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-stack-protector",
    "-fno-unwind-tables",
    "-fno-asynchronous-unwind-tables",
    "-fno-vectorize",
    "-fno-slp-vectorize",
    "-fsigned-char",
    "-fcommon",
    "-O2",
    "-D__HARVEY__",
    "-Wno-parentheses",
    "-Wno-missing-braces",
    "-Wno-unknown-pragmas",
    "-Wno-unused-function",
    "-Wno-unused-variable",
    *COMMON_FLAGS_EXTRA,
    "-I", str(ROOT / "arm/include"),
    "-I", str(ROOT / "sys/include"),
]

LDSCRIPT = f"""ENTRY(_main)
PHDRS {{
  text PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
}}
SECTIONS {{
  . = 0x{USER_BASE:x};
  .text : {{ *(.text .text.*) *(.rodata .text.rodata .rodata.*) }} :text
  . = ALIGN(0x{PAGE_SIZE:x});
  .data : {{ *(.data .data.*) *(.sdata .sdata.*) *(.got .got.*) }} :data
  .bss : {{ *(.bss .bss.*) *(.sbss .sbss.*) COMMON }} :data
  . = ALIGN(0x{PAGE_SIZE:x});
  PROVIDE(end = .);
  /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) }}
}}
"""

INIT_C = r'''#include <u.h>
#include <libc.h>

static void
say(char *s)
{
	write(1, s, strlen(s));
}

#ifdef ARM32TESTTEXT
/* A changing checksum over the init text proves the user text page is
 * stale/corrupted (the parent pc 0x20358 cannot be a mov that reads addr 2). */
static u32
textsum(void)
{
	u8 *p = (u8*)0x20000;
	u32 s = 0;
	int i;

	for(i = 0; i < 0x700; i++)
		s = s * 31 + p[i];
	return s;
}
#endif

static void
selftest(void)
{
	i64 t0, t1, off;
	int fd, n, pfd[2], pid;
	char buf[64];
	volatile double two = 2.0;
	double r;

	t0 = nsec();
	sleep(20);
	t1 = nsec();
	print("init: nsec %s (%lld -> %lld)\n",
		(t1 > t0) ? "ok" : "FAIL", t0, t1);

	fd = create("/root/probe", ORDWR, 0666);
	if(fd < 0){
		print("init: ramfs create FAIL (%r)\n");
		return;
	}
	if(pwrite(fd, "harvey32", 8, 4096) != 8)
		print("init: pwrite FAIL (%r)\n");
	off = seek(fd, 4096, 0);
	memset(buf, 0, sizeof buf);
	if(off != 4096 || read(fd, buf, 8) != 8 || strcmp(buf, "harvey32") != 0)
		print("init: seek/read FAIL (off=%lld buf='%s')\n", off, buf);
	else
		print("init: seek/pread/pwrite 64-bit ok ('%s' @ %lld)\n", buf, off);
	close(fd);
	remove("/root/probe");

	/*
	 * Literal/pipe split for the goyave console report: a raw write, a
	 * formatter print, and a raw pipe write.  If the raw lines are full
	 * and the formatter line is not, the formatter is losing literals; if
	 * the raw pipe loses its prefix too, the kernel read/write copy is.
	 */
	say("SELFTEST-W write-literal\n");
	print("SELFTEST-P print-literal\n");
	if(pipe(pfd) < 0)
		say("SELFTEST-rawpipe pipe FAIL\n");
	else{
		pid = rfork(RFPROC | RFFDG);
		if(pid == 0){
			close(pfd[0]);
			write(pfd[1], "ABCDEFGH", 8);
			close(pfd[1]);
			exits(nil);
		}
		close(pfd[1]);
		memset(buf, 0, sizeof buf);
		n = read(pfd[0], buf, sizeof(buf) - 1);
		close(pfd[0]);
		waitpid();
		say("SELFTEST-R rawpipe: ");
		write(1, buf, n);
		say("\n");
		say(n == 8 && memcmp(buf, "ABCDEFGH", 8) == 0 ?
			"SELFTEST-R ok\n" : "SELFTEST-R FAIL\n");
	}

	r = sqrt(two);
	if(pipe(pfd) < 0){
		print("init: pipe FAIL (%r)\n");
		return;
	}
	pid = rfork(RFPROC | RFFDG);
	if(pid == 0){
		double cr = sqrt(two) * 1000.0;
		close(pfd[0]);
		fprint(pfd[1], "fork-vfp=%d", (int)(cr + 0.5));
		close(pfd[1]);
		exits(nil);
	}
	close(pfd[1]);
	memset(buf, 0, sizeof buf);
	read(pfd[0], buf, sizeof(buf) - 1);
	close(pfd[0]);
	waitpid();
	print("init: rfork+pipe+vfp %s (%s, parent=%d)\n",
		strcmp(buf, "fork-vfp=1414") == 0 ? "ok" : "FAIL",
		buf, (int)(r * 1000.0 + 0.5));

#ifdef ARM32TESTFORKSTRESS
	{
		int i;

		for(i = 0; i < 200; i++){
			if(pipe(pfd) < 0)
				break;
			pid = rfork(RFPROC | RFFDG);
			if(pid == 0){
				close(pfd[0]);
				fprint(pfd[1], "fork-vfp=%d", 1414);
				close(pfd[1]);
				exits(nil);
			}
			close(pfd[1]);
			memset(buf, 0, sizeof buf);
			n = read(pfd[0], buf, sizeof(buf) - 1);
			close(pfd[0]);
			waitpid();
			if(n != 13 || strcmp(buf, "fork-vfp=1414") != 0){
				print("stress FAIL %d n %d buf '%s'\n", i, n, buf);
				break;
			}
		}
		print("stress done %d\n", i);
	}
#endif

	pid = rfork(RFPROC | RFFDG);
	if(pid == 0){
		char *av[] = {
			"/bin/rc", "-m", "/boot/rcmain", "-c",
			"echo HARVEY-ARM32 RC PIPELINE `{/bin/echo PASS} 'pid='$pid",
			nil
		};
		exec(av[0], av);
		fprint(2, "init: rc self-test exec failed: %r\n");
		exits("rc");
	}
	if(pid > 0)
		waitpid();
}

void
main(int argc, char **argv)
{
	int fd, pid;
	char *rcav[] = { "/bin/rc", "-i", "-m", "/boot/rcmain", nil };

	USED(argc);
	USED(argv);

	close(0);
	close(1);
	close(2);
	open("#c/cons", OREAD);
	open("#c/cons", OWRITE);
	open("#c/cons", OWRITE);

	bind("#c", "/dev", MREPL);
	bind("#d", "/fd", MREPL);
	bind("#e", "/env", MREPL | MCREATE);
	bind("#p", "/proc", MREPL);
	bind("#s", "/srv", MREPL | MCREATE);
	bind("#@", "/root", MREPL | MCREATE);
	bind("/boot", "/bin", MREPL);

	fd = create("/env/cputype", OWRITE, 0666);
	if(fd >= 0){
		write(fd, "arm", 3);
		close(fd);
	}
	fd = create("/env/user", OWRITE, 0666);
	if(fd >= 0){
		write(fd, "root", 4);
		close(fd);
	}

	say("HARVEY-ARM32 INIT UP\n");
#ifdef ARM32TESTTEXT
	{
		u32 s0 = textsum();

		print("init: TEXT sig %#x\n", s0);
		selftest();
		print("init: TEXT sig2 %#x %s\n", textsum(),
			textsum() == s0 ? "same" : "CHANGED");
	}
#else
	selftest();
#endif
	say("HARVEY-ARM32 USERLAND PASS\n");
	say("HARVEY-ARM32 RC START\n");

	for(;;){
		pid = rfork(RFPROC | RFFDG | RFNOTEG);
		if(pid == 0){
			exec(rcav[0], rcav);
			fprint(2, "init: exec /bin/rc failed: %r\n");
			exits("rc");
		}
		if(pid < 0){
			sleep(1000);
			continue;
		}
		if(waitpid() < 0)
			sleep(1000);
	}
}
'''


def validate_elf32(path: Path) -> None:
    d = path.read_bytes()
    if len(d) < 52 or d[:6] != b"\x7fELF\x01\x01":
        raise RuntimeError(f"{path}: not a little-endian ELF32 image")
    etype, emach = struct.unpack_from("<HH", d, 16)
    if etype != 2 or emach != 40:
        raise RuntimeError(f"{path}: bad ELF type/machine ({etype}, {emach})")


def link_elf(ldscript: Path, out_elf: Path, objs: list[Path], libs: list[Path]) -> Path:
    subprocess.run([
        LD, "-nostdlib", "-static", "--no-pie",
        "-z", f"max-page-size=0x{PAGE_SIZE:x}",
        "-T", str(ldscript),
        "-o", str(out_elf),
        *map(str, objs),
        *map(str, libs),
    ], check=True)
    validate_elf32(out_elf)
    return out_elf


def build_libbio(out: Path) -> Path:
    biodir = ROOT / "sys/src/libbio"
    objdir = out / "libbio"
    objdir.mkdir(parents=True, exist_ok=True)
    entries = json.loads((biodir / "libbio.json").read_text())[0]["SourceFiles"]

    def compile_one(name: str) -> Path:
        obj = objdir / f"{Path(name).stem}.o"
        subprocess.run([CC, *COMMON_FLAGS, "-I", str(biodir),
                        "-c", str(biodir / name), "-o", str(obj)],
                       check=True, capture_output=True)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objs = list(pool.map(compile_one, entries))
    archive = out / "libbio.a"
    archive.unlink(missing_ok=True)
    subprocess.run([AR, "rcs", str(archive), *map(str, objs)], check=True)
    return archive


def build_rc(out: Path, ldscript: Path, libs: list[Path]) -> Path:
    rcsrc = out / "rcsrc"
    rcsrc.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / "sys/src/cmd/rc/syn.y", rcsrc / "syn.y")
    subprocess.run(["yacc", "-d", "-o", "y.tab.c", "syn.y"],
                   cwd=rcsrc, check=True, capture_output=True)
    shutil.copyfile(rcsrc / "y.tab.h", rcsrc / "x.tab.h")

    rc_flags = [
        *COMMON_FLAGS,
        "-I", str(rcsrc),
        "-I", str(ROOT / "sys/src/cmd/rc"),
        "-I", str(ROOT / "sys/src/libString"),
    ]
    sources = [ROOT / "sys/src/cmd/rc" / n for n in RC_SOURCES] + [rcsrc / "y.tab.c"]
    sources += [ROOT / "sys/src/libString" / n for n in RC_STRING_SOURCES]

    objdir = out / "rc-objs"
    objdir.mkdir(parents=True, exist_ok=True)

    def compile_one(src: Path) -> Path:
        obj = objdir / f"{src.stem}.o"
        subprocess.run([CC, *rc_flags, "-c", str(src), "-o", str(obj)],
                       check=True, capture_output=True)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objs = list(pool.map(compile_one, sources))

    return link_elf(ldscript, out / "bin/rc", objs, libs)


def main() -> None:
    if not LIBC.is_file():
        subprocess.run([sys.executable, str(ROOT / "util/arm/build_libc.py")], check=True)

    out = OUT
    bindir = out / "bin"
    objdir = out / "objs"
    bindir.mkdir(parents=True, exist_ok=True)
    objdir.mkdir(parents=True, exist_ok=True)

    ldscript = out / "user32.ld"
    ldscript.write_text(LDSCRIPT)

    libbio = build_libbio(out)
    libs = [libbio, LIBC]

    init_c = out / "init.c"
    init_c.write_text(INIT_C)
    init_o = objdir / "init.o"
    subprocess.run([CC, *COMMON_FLAGS, "-c", str(init_c), "-o", str(init_o)], check=True)
    link_elf(ldscript, bindir / "init", [init_o], libs)

    build_rc(out, ldscript, libs)
    shutil.copyfile(ROOT / "rc/lib/rcmain", bindir / "rcmain")

    def build_cmd(name: str) -> str:
        src = ROOT / "sys/src/cmd" / f"{name}.c"
        obj = objdir / f"{name}.o"
        subprocess.run([CC, *COMMON_FLAGS, "-c", str(src), "-o", str(obj)],
                       check=True, capture_output=True)
        link_elf(ldscript, bindir / name, [obj], libs)
        return name

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        built_cmds = list(pool.map(build_cmd, SIMPLE_CMDS))

    files = ["init", "rc", "rcmain", *built_cmds]
    total = sum((bindir / f).stat().st_size for f in files)
    print(f"ARM32 userland: {len(files)} boot files ({total} bytes) -> {bindir}")


if __name__ == "__main__":
    main()
