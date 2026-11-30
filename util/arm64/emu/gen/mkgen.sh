#!/bin/sh
# mkgen.sh: regenerates the headers limbo derives from the module
# definitions into this directory.  build_emu.py needs them, and neither
# Inferno tree commits them, so they are kept here: a build then needs no
# limbo.  Run it whenever the VM moves to a new infernode commit whose
# module definitions differ; INFERNODE records the commit they came from.
#
# The tables are the host's: limbo writes each frame's size and pointer map,
# so the limbo must be the one built from the same tree as the VM.  The VM
# is infernode's, whose WORD is pointer-sized, so this is infernode's limbo
# and infernode's module definitions -- both taken together.
#
#	LIMBO=<infernode>/Linux/amd64/bin/limbo \
#	MODULES=<infernode>/module \
#	INFERNODE=<infernode> sh mkgen.sh
set -eu
gen=$(cd "$(dirname "$0")" && pwd)
limbo=${LIMBO:-$(command -v limbo || true)}
modules=${MODULES:-}
inferno=${INFERNODE:-}
if [ -z "$limbo" ]; then
	echo "mkgen.sh: no limbo; set LIMBO=<path to infernode's limbo>" >&2
	exit 1
fi
if [ -z "$modules" ] || [ ! -f "$modules/runt.m" ]; then
	echo "mkgen.sh: set MODULES=<infernode>/module" >&2
	exit 1
fi
"$limbo" -a -I"$modules" "$modules/runt.m" > "$gen/runt.h"
"$limbo" -t Sys -I"$modules" "$modules/runt.m" > "$gen/sysmod.h"
"$limbo" -t Math -I"$modules" "$modules/runt.m" > "$gen/mathmod.h"
"$limbo" -t Loader -I"$modules" "$modules/runt.m" > "$gen/loadermod.h"
# What limbo emitted is what the VM uses: its Runtab has the signature
# digest, and interp.h declares the typedef, so nothing here rewrites them.
#
# The Panel module is ours: its builtin table and its C interface header are
# generated the same way, so they are regenerated here too.
"$limbo" -t Panel -I"$modules" "$gen/../panel.m" > "$gen/panelmod.h"
"$limbo" -a -I"$modules" "$gen/../panel.m" > "$gen/panelif.h.tmp"
# -a prepends the whole sys.m/draw.m interface, which runt.h already
# declares; keep only the Panel section so both can be included.
sed -n '/^void Panel_/,$p' "$gen/panelif.h.tmp" > "$gen/panelif.h"
rm -f "$gen/panelif.h.tmp"
# Which limbo made these: its frame sizes are the host's, and they are the
# one thing that must match the VM.  announce is the canary.
{
	echo "$limbo"
	grep '"announce"' "$gen/sysmod.h"
} > "$gen/LIMBO"
# The tree the tables come from.
if [ -n "$inferno" ] && [ -e "$inferno/.git" ]; then
	git -C "$inferno" rev-parse HEAD > "$gen/INFERNODE"
fi
