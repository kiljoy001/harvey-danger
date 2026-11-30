#!/bin/sh
# mkgen.sh: regenerates the headers Inferno's limbo derives from its module
# definitions, by purgatorio's own rules (libinterp/mkfile), into this
# directory.  build_emu.py needs them and purgatorio does not commit them,
# so they are kept here: a build then needs no limbo.  Run it, with limbo
# on PATH, whenever build_emu.py moves to a purgatorio commit whose module
# definitions differ; PURGATORIO records the commit they came from.
set -eu
gen=$(cd "$(dirname "$0")" && pwd)
purg=${PURGATORIO:-$(cd "$gen/../../../../.." && pwd)/purgatorio}
# The host limbo decides the frame sizes in these tables, and the tables must
# match the VM's word size: a 32-bit limbo's sizes are too small for a 64-bit
# disvm and newmp walks past every frame.  Pass LIMBO=<path>, or have a 64-bit
# limbo first on PATH.
limbo=${LIMBO:-$(command -v limbo || true)}
if [ -z "$limbo" ]; then
	echo "mkgen.sh: no limbo; set LIMBO=<path to a 64-bit limbo>" >&2
	exit 1
fi
cd "$purg/libinterp"
"$limbo" -a -I../module ../module/runt.m > "$gen/runt.h"
"$limbo" -t Sys -I../module ../module/runt.m > "$gen/sysmod.h"
"$limbo" -t Keyring -I../module keyringif.m > "$gen/keyring.h"
"$limbo" -t Math -I../module ../module/runt.m > "$gen/mathmod.h"
"$limbo" -t Loader -I../module ../module/runt.m > "$gen/loadermod.h"
# infernode's limbo writes its newer Runtab -- name, sig, fn, size, np, map
# and a 32-byte signature digest.  purgatorio's Runtab ends at map, and
# builtinmod/runtime never look at the digest, so dropping it is the whole
# conversion.  The sizes and maps above it are what we want: they are the
# host's, and they must match the VM's word size.
for f in sysmod.h keyring.h mathmod.h loadermod.h; do
	python3 - "$gen/$f" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p).read()
s = re.sub(r'(\t"[^"]+",0x[0-9a-f]+,\w+,\d+,\d+,\{[^}]*\}),\{[^}]*\},', r'\1,', s)
if not s.startswith("typedef struct{char *name; long sig;"):
    s = ("typedef struct{char *name; long sig; void (*fn)(void*); "
         "int size; int np; uchar map[16];} Runtab;\n" + s)
open(p, "w").write(s)
PY
done
git -C "$purg" rev-parse HEAD > "$gen/PURGATORIO"
# The Panel module is ours, not purgatorio's: its builtin table and its
# C interface header are generated the same way, so they are regenerated
# here and kept next to the others.
"$limbo" -t Panel -I"$purg/module" "$gen/../panel.m" > "$gen/panelmod.h"
"$limbo" -a -I"$purg/module" "$gen/../panel.m" > "$gen/panelif.h.tmp"
# -a prepends the whole sys.m/draw.m interface, which runt.h already
# declares; keep only the Panel section so both can be included.
sed -n '/^void Panel_/,$p' "$gen/panelif.h.tmp" > "$gen/panelif.h"
rm -f "$gen/panelif.h.tmp"
# Which limbo made these: its frame sizes are the host's, and they are the
# one thing that must match the VM.  announce is the canary (40 bytes from a
# 32-bit limbo, 64 from a 64-bit one).
{
	echo "$limbo"
	grep '"announce"' "$gen/sysmod.h"
} > "$gen/LIMBO"
