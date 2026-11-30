#!/usr/bin/env python3
"""Race two claims on a device behind an IOMMU and check the domain survives.

The QEMU virt DTB is rewritten to give the PL031 an `iommus` phandle that
names a synthetic rockchip iommu node, so #P creates a domain for the
device without touching any hardware: rkiommuattach only records the
domain while the unit is disabled, and a chunk map is a table walk.

Two processes then claim the device `shared` at the same time.  A claim
that loses the race must not tear the winner's domain out of the unit: if
it does, the unit is left with no domain attached and the caller's chunk
can no longer be mapped, which is what this test asserts.

Build the kernel with ARM64_TEST_DOMRACE=1: that adds a delay in
pnpdomtake so both claimants are always inside the window.

Supply the kernel image with --kernel.
"""
import argparse
import struct
from pathlib import Path
import shutil
import subprocess
import sys

import build_userland
from test_virt import boot_until

PNPRACE = r'''#include <u.h>
#include <libc.h>

static char*
readf(char *path)
{
	static char buf[512];
	int fd, n;

	buf[0] = 0;
	if((fd = open(path, OREAD)) < 0)
		return buf;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return buf;
	buf[n] = 0;
	if(buf[n-1] == '\n')
		buf[n-1] = 0;
	return buf;
}

static int
claim(char *path, char *who)
{
	int fd;

	if((fd = open(path, OWRITE)) < 0)
		return -1;
	if(write(fd, who, strlen(who)) != strlen(who)){
		close(fd);
		return -1;
	}
	return fd;
}

void
main(void)
{
	char path[128], buf[256];
	int p[2], cfd, dfd, pid;

	snprint(path, sizeof path, "#P/pl031@9010000/claim");
	if(pipe(p) < 0){
		print("PNP-RACE FAIL pipe: %r\n");
		exits("fail");
	}
	pid = fork();
	if(pid == 0){
		/* child: wait for the go byte, then claim shared */
		if(read(p[0], buf, 1) != 1)
			exits("sync");
		cfd = claim(path, "child shared");
		if(cfd < 0){
			print("PNP-RACE FAIL child claim: %r\n");
			exits("fail");
		}
		/* hold the claim until the parent has looked */
		if(read(p[0], buf, 1) != 1)
			exits("sync");
		exits(nil);
	}
	/* both are released at once: two bytes, one each */
	if(write(p[1], "gg", 2) != 2){
		print("PNP-RACE FAIL sync write: %r\n");
		exits("fail");
	}
	if(read(p[0], buf, 1) != 1)
		exits("sync");
	cfd = claim(path, "parent shared");
	if(cfd < 0){
		print("PNP-RACE FAIL parent claim: %r\n");
		exits("fail");
	}

	/* the winner must still have a domain for its chunks */
	if((dfd = open("#P/dma/clone", ORDWR)) < 0){
		print("PNP-RACE FAIL clone: %r\n");
		exits("fail");
	}
	if(write(dfd, "alloc 4096 4096 cached\n", 23) != 23){
		print("PNP-RACE FAIL alloc: %r\n");
		exits("fail");
	}
	snprint(path, sizeof path, "#P/pl031@9010000/iommu");
	snprint(buf, sizeof buf, "%s", readf(path));
	if(strstr(buf, "domain") == nil){
		print("PNP-RACE FAIL no domain after the race: %s\n", buf);
		exits("fail");
	}
	if(strstr(buf, "mapped 1") == nil){
		print("PNP-RACE FAIL winner's domain gone: %s\n", buf);
		exits("fail");
	}
	print("PNP-RACE PASS %s\n", buf);
	write(p[1], "x", 1);	/* release the child */
	waitpid();
	exits(nil);
}
'''


def build_dtb(out: Path) -> Path:
    """QEMU virt's DTB with a synthetic iommu and a device behind it."""
    base = out / "virt-base.dtb"
    subprocess.run(["qemu-system-aarch64", "-machine",
                    f"virt,dumpdtb={base}", "-cpu", "cortex-a55",
                    "-m", "768M", "-nographic"],
                   check=True, capture_output=True)
    dts = out / "race.dts"
    subprocess.run(["dtc", "-q", "-I", "dtb", "-O", "dts", "-o", dts, base],
                   check=True)
    text = dts.read_text()
    old = """	pl031@9010000 {
		clock-names = "apb_pclk";
		clocks = <0x8000>;
		interrupts = <0x00 0x02 0x04>;
		reg = <0x00 0x9010000 0x00 0x1000>;
		compatible = "arm,pl031\\0arm,primecell";
	};"""
    if old not in text:
        raise SystemExit("virt DTB layout changed: pl031@9010000 not found")
    new = """	pl031@9010000 {
		clock-names = "apb_pclk";
		clocks = <0x8000>;
		interrupts = <0x00 0x02 0x04>;
		reg = <0x00 0x9010000 0x00 0x1000>;
		compatible = "arm,pl031\\0arm,primecell";
		iommus = <0x99>;
	};

	iommu@a000000 {
		compatible = "rockchip,rk3568-iommu";
		reg = <0x00 0xa000000 0x00 0x40>;
		interrupts = <0x00 0x5a 0x04>;
		#iommu-cells = <0x00>;
		phandle = <0x99>;
	};"""
    dts.write_text(text.replace(old, new, 1))
    dtb = out / "race.dtb"
    subprocess.run(["dtc", "-q", "-I", "dts", "-O", "dtb", "-o", dtb, dts],
                   check=True)
    return dtb


def make_archive(out: Path, libc: Path) -> Path:
    out.mkdir(parents=True, exist_ok=True)
    prog, _ = build_userland.build_program(out, "pnprace", PNPRACE,
                                           0x200000, libc)
    files = [("pnprace", prog)]
    offset = 24 + 48 * len(files)
    total = offset + sum(len(data) for _, data in files)
    table, body = bytearray(), bytearray()
    for name, data in files:
        table += struct.pack("<32sIIII", name.encode(), offset,
                             len(data), 0o555, 0)
        body += data
        offset += len(data)
    archive = out / "pnp-race.img"
    archive.write_bytes(struct.pack("<8sIIII", b"O9BOOT01", 1, len(files),
                                    total, 0) + table + body)
    return archive


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kernel", type=Path, required=True)
    ap.add_argument("--libc", type=Path,
                    default=build_userland.ROOT / "build/arm64-libc/libc.a")
    ap.add_argument("--out", type=Path,
                    default=build_userland.ROOT / "build/arm64-pnp-race")
    args = ap.parse_args()
    for tool in ("qemu-system-aarch64", "dtc"):
        if shutil.which(tool) is None:
            raise SystemExit(f"{tool} is required")
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    dtb = build_dtb(out)
    archive = make_archive(out, args.libc)
    command = ["qemu-system-aarch64", "-machine", "virt", "-cpu",
               "cortex-a55", "-m", "768M", "-nographic", "-monitor",
               "none", "-dtb", str(dtb), "-kernel", str(args.kernel),
               "-device", f"loader,file={archive},addr=0x49000000"]
    send = [(50.0, "/boot/pnprace\n")]
    transcript = boot_until(command, "PNP-RACE PASS", idle=45,
                            total=180, limit=4 * 1024 * 1024, send=send)
    log = out / "boot.log"
    log.write_text(transcript)
    if "PNP-RACE PASS" not in transcript:
        fails = [l for l in transcript.splitlines() if "PNP-RACE" in l]
        raise SystemExit("#P claim race failed:\n" + "\n".join(fails) +
                         f"\nsee {log}")
    print(f"#P claim race PASS: {log}")


if __name__ == "__main__":
    sys.exit(main())
