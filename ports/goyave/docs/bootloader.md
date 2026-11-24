# goyave bootloader dump

Pulled from the running Android (adb + root) on 2026-11-23; the files
live in `upstream/fw/boot/` (gitignored) with the SHA-256 recorded here.

| File | Source | Size | SHA-256 (first 16) |
|---|---|---|---|
| `sboot.bin` | GPT `SBOOT` (LBA 8192, 2048 KB) | 2 MiB | `9dae2c5ac92d92b9` |
| `sboot2.bin` | GPT `SBOOT2` (LBA 12288) | 2 MiB | `9dae2c5ac92d92b9` (identical) |
| `boot0.bin` | eMMC boot partition 0 | 4 MiB | `fc22c23430621438` |
| `boot1.bin` | eMMC boot partition 1 | 4 MiB | `bb9f8df61474d25e` |
| `param.bin` | GPT `PARAM` (LBA 83968) | 2 MiB | — |
| `pit.bin`/`pit.txt` | Heimdall `print-pit` | — | — |
| `emmc-first-512k.bin` | `/dev/block/mmcblk0` LBA 0..1023 | 512 KiB | `6b6e4304a3c83384` |

Two corrections to the obvious assumptions:

- **The SPL is not in the partition table.** The eMMC's first 512 KiB is
  the GPT itself (`EFI PART`), and the GPT starts at `SBOOT` (LBA 8192).
  The first-stage loader lives in the eMMC **boot partition**
  (`boot0.bin`): it starts with an ARM vector table, a Spreadtrum header
  (`0x50003524`, `0xaa55a5a5`, `0x0000a34a`, `0xabcd1234` filler) and the
  code entry at `0x200`, which sets SVC mode, the stack, and clears
  SCTLR bits (MMU/caches) before continuing.
- `sboot.bin` and `sboot2.bin` are byte-identical, as are the two
  `SBOOT` GPT partitions.

## First disassembly notes

- Both `boot0` (SPL) and `sboot` (SBOOT) are plain **ARM** code, not
  Thumb: vector tables, `mrs/msr CPSR`, `mrc/mcr p15` for SCTLR/VBAR.
- `sboot.bin` contains the PMIC/ADI regulator code (`sci_adi_write`,
  `__adi_init`, `vddemmccore`, `vddsim`, `regu_dcdc`, `regu_ldo`,
  `volpara_begin/end` in `boot0`) — the bootloader sets the rails the
  vendor kernel later expects.
- No `0xf5204000` (AP timer), `0xf51f4000` (AON timer), `0xf5242000`
  (AON clock controller), `0xf53a0000` (AP clock controller) or
  `0xf53f0000` (ADI) literal appears in either image at word alignment,
  and no `mcr p15, c14` (CNTFRQ) either.  Peripheral addressing must be
  built from a register-held base (`SCI_IOMAP` base `0xf5000000`) or a
  later-stage mapping, so the next step is to disassemble with the
  real load addresses and follow the base register rather than grep for
  constants.

## Why this matters

The Harvey goyave port has no time source: the ARM generic counter does
not advance (CNTFRQ 0), the AP timer block does not count, and the AON
timer's registers program but its `VALUE` does not change.  The
bootloader (or a clock/PMIC register it leaves configured) decides
whether those counters are clocked, so its clock setup is the oracle
for the fix.
