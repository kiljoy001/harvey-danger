#!/bin/sh
# QEMU virt rc gate for #P: the unit list must come from the loader DTB.
# Run from anywhere:  sh util/arm/test_pnp.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${PNP_TEST_OUT:-/tmp/opencode/pnp-rc}
LOG=$OUT.log

cd "$ROOT" || exit 2
ARM32TESTPNPPKT=1 python3 util/arm/build_kernel.py --board virt --out "$OUT" >/dev/null || {
	echo "FAIL: build";
	exit 1;
}

{
	sleep 3
	printf "ls '#P'\n"
	sleep 1
	printf "cat '#P/enumerate'\n"
	sleep 3
	# Hold the claim open while the owner/ctl/packet/irq files are used.
	printf "{ echo tester; sleep 30 } > '#P/virtio_mmio@a000000/claim' &\n"
	sleep 2
	printf "echo OWN: \`{cat '#P/virtio_mmio@a000000/owner'}\n"
	sleep 1
	printf "echo reset > '#P/virtio_mmio@a000000/ctl'\n"
	sleep 1
	printf "echo 'packet 06 c1 21 23 34 0a 14' > '#P/virtio_mmio@a000000/ctl'\n"
	sleep 1
	printf "echo PKT: \`{cat '#P/virtio_mmio@a000000/packet'}\n"
	sleep 2
	printf "echo IRQ: \`{cat '#P/virtio_mmio@a000000/irq'}\n"
	sleep 3
} | timeout 40 qemu-system-arm -M virt -cpu cortex-a7 -m 512 -nographic \
	-monitor none -kernel "$OUT/harvey-arm32.bin" >"$LOG" 2>&1
# timeout is expected: the guest sits at the rc prompt
true

fail=0
need() {
	if ! grep -aq "$1" "$LOG"; then
		echo "FAIL: $2"
		fail=1
	fi
}

# The four classes a virt guest must show, from its generated DTB.
need "pl011@9000000 arm,pl011 0x9000000 0x1000 33 uart" "uart unit"
need "virtio_mmio@a000000 virtio,mmio 0xa000000 0x200 48 virtio" "virtio unit"
need "intc@8000000 arm,cortex-a15-gic 0x8000000 0x10000 0 gic" "gic unit"
need "timer arm,armv7-timer .* timer" "timer unit"
need "OWN: tester" "owner name"
need "PKT: 06 c1 21 23 34 0a 14" "packet bytes"
need "IRQ: 48" "unit irq"
n=$(grep -ac "'#P/" "$LOG")
if [ "$n" -lt 5 ]; then
	echo "FAIL: ls '#P' listed $n entries"
	fail=1
fi

if [ "$fail" -ne 0 ]; then
	echo "#P rc test FAILED (log $LOG)"
	exit 1
fi
echo "all #P rc cases PASS ($n ls entries, log $LOG)"
