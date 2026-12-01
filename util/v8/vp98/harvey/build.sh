#!/bin/sh
# Build hclient, the guest-side vp98 test used by the Harvey/9vm run.
#
#   sh util/v8/vp98/harvey/build.sh
#
# The result is build/vp98/hclient.elf.  See README.md ("Run on Harvey").
set -e

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
out=$root/build/vp98
clang=${VP98_CLANG:-/usr/local/bin/clang}
cxx=${VP98_CXX:-/usr/local/bin/clang++}

mkdir -p "$out"

cflags="--target=x86_64-unknown-linux-elf -ffreestanding -fno-builtin
	-fno-stack-protector -fcommon -nostdlibinc -O2 -g -funwind-tables
	-D_SUSV2_SOURCE -D_POSIX_SOURCE -D_LIMITS_EXTENSION -D_GNU_SOURCE
	-DHARVEY -D_PLAN9_SOURCE -D_BSD_EXTENSION -DIEEE_8087 -mno-red-zone
	-I$root/apex/include -I$root/apex/amd64/include
	-I$root/apex/src/ap/internal"

$clang $cflags -c "$here/hclient.c" -o "$out/hclient.o"
$cxx -target x86_64-unknown-linux-elf -fuse-ld=lld -static -nostdlib \
	-Wl,-z,max-page-size=0x200000 \
	"$root/apex/amd64/lib/crt0.o" "$root/apex/amd64/lib/crti.o" \
	"$out/hclient.o" \
	"$root/apex/amd64/lib/libap.a" "$root/build/libc.a" \
	"$root/apex/amd64/lib/crtn.o" \
	-o "$out/hclient.elf"

echo "built $out/hclient.elf"
