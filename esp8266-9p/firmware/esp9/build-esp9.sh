#!/bin/bash
# Build the esp9 firmware (RTOS-generation blobs on the
# Plan 9 kernel shim). Build only - never flashes.
set -eu
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd)
export IDF_PATH="$ROOT/rtos/ESP8266_RTOS_SDK"
export PATH="$ROOT/.venv/bin:$ROOT/tools/xtensa-lx106-elf-rtos/bin:$PATH"
make defconfig >/dev/null
make -j4

# The clean-room libpp objects are linked loose
# (EXTRA_LDFLAGS) so they win over libpp.a in the
# --start-group. Loose objects bypass the ldgen
# archive-member placement that puts all of libpp.a in
# IRAM, and Wi-Fi init/MAC ISR call pp with the flash
# cache off (B37: flash-resident pp hung esp_wifi_init
# before pp_attach). Rename their text/literal sections
# into .iram1.* so the base script's IRAM rule catches
# them, then relink.
OBJCOPY="$ROOT/tools/xtensa-lx106-elf-rtos/bin/xtensa-lx106-elf-objcopy"
OBJDUMP="$ROOT/tools/xtensa-lx106-elf-rtos/bin/xtensa-lx106-elf-objdump"
for o in esf_buf pp_esf pp_lldesc rate_control trc trc_tables pp pm if_hwctrl lmac wdev; do
	f="build/freertos/$o.o"
	[ -f "$f" ] || continue
	args=""
	for s in $("$OBJDUMP" -h "$f" | awk '{print $2}' |
			grep -E '^\.(text|literal)\.'); do
		args="$args --rename-section $s=.iram1$s"
	done
	[ -n "$args" ] && "$OBJCOPY" $args "$f"
done

# The net80211 leaves are flash-resident in the stock image, so they
# bypass the IRAM rename. Loose objects still have no ldgen fragment;
# rename their sections into the names the base script's flash rules
# match: .irom0.text/.irom0.literal and .rodata2.*.
for o in ieee80211_ets ieee80211_phy ieee80211_rfid ieee80211_ie_vendor \
	 ieee80211_action ieee80211_regdomain ieee80211_proto ieee80211_chm; do
	f="build/freertos/$o.o"
	[ -f "$f" ] || continue
	args=""
	for s in $("$OBJDUMP" -h "$f" | awk '{print $2}' |
			grep -E '^\.(text|literal)\.'); do
		case "$s" in
		.text.*)    args="$args --rename-section $s=.irom0.text" ;;
		.literal.*) args="$args --rename-section $s=.irom0.literal" ;;
		esac
	done
	for s in $("$OBJDUMP" -h "$f" | awk '{print $2}' |
			grep -E '^\.rodata'); do
		args="$args --rename-section $s=.rodata2${s#.rodata}"
	done
	[ -n "$args" ] && "$OBJCOPY" $args "$f"
done
make -j4

# Link manifest (B41-B45): every replaced archive member must be absent
# from the map, and our loose object must be in it.  A blob member that
# still appears means the linker preferred the archive copy (missing
# symbol, strong/COMMON trap) and the replacement is not in the image.
MAP=build/esp9.map
for o in esf_buf if_hwctrl lmac pm pp rate_control trc wdev; do
	if grep -q "libpp.a($o.o)" "$MAP"; then
		echo "link check: FAIL - libpp.a($o.o) still pulled"
		exit 1
	fi
	if ! grep -q "freertos/$o.o" "$MAP"; then
		echo "link check: FAIL - freertos/$o.o missing from the map"
		exit 1
	fi
done
for o in ieee80211_ets ieee80211_phy ieee80211_rfid ieee80211_ie_vendor \
	 ieee80211_action ieee80211_regdomain ieee80211_proto wl_chm; do
	base=${o}
	[ "$o" = wl_chm ] && base=ieee80211_chm
	if grep -q "libnet80211.a($o.o)" "$MAP"; then
		echo "link check: FAIL - libnet80211.a($o.o) still pulled"
		exit 1
	fi
	if ! grep -q "freertos/$base.o" "$MAP"; then
		echo "link check: FAIL - freertos/$base.o missing from the map"
		exit 1
	fi
done
echo "link check: 8 libpp and 8 net80211 members replaced"

# Memory budget gate (DESIGN section 6.2): the B19 wedge was
# BSS growth starving lwIP/Wi-Fi heap, found on-device after
# a day of flake-chasing. Fail the build instead. The heap
# lives between _bss_end and the top of DRAM (0x40000000,
# less the boot stack, hence the conservative floor).
NM="$ROOT/tools/xtensa-lx106-elf-rtos/bin/xtensa-lx106-elf-nm"
ELF=build/esp9.elf
BSS_END=$("$NM" "$ELF" | awk '/ _bss_end$/{print $1}')
BSS_START=$("$NM" "$ELF" | awk '/ _bss_start$/{print $1}')
MIN_HEAP=${ESP9_MIN_HEAP:-24576}
python3 - "$BSS_START" "$BSS_END" "$MIN_HEAP" <<'EOF'
import sys
bss = int(sys.argv[2], 16) - int(sys.argv[1], 16)
heap = 0x40000000 - int(sys.argv[2], 16)
print("memory budget: bss=%d bytes, heap headroom=%d bytes (min %d)"
      % (bss, heap, int(sys.argv[3])))
if heap < int(sys.argv[3]):
    print("memory budget: FAIL - heap headroom below floor; "
          "shrink statics/stacks before flashing")
    sys.exit(1)
EOF
echo "built: firmware/esp9/build/esp9.bin (NOT flashed)"
