#!/usr/bin/env python3
"""Check the order of the VOP display handoff.

`vop2present` must stage the new framebuffer address and the window enable in
one update, commit with a single VP0 config done, and wait for the VP0 done
bit to clear (the frame-sync acknowledgment) before dropping the previous
ping-pong IOVA.  The earlier sequence disabled the window, wrote the address,
committed, and only then re-enabled it: every register there is shadowed
until config done, so that committed a disabled window and the screen went
blank.

This is a source-order gate; it cannot run the VOP.  `--self-test` feeds the
old order through the same checks and requires them to fail.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VOP2 = ROOT / "sys/src/9/aarch64/vop2.c"
OLD = """
\tvopwr(Smart0Region0Ctrl, 0);
\tvopwr(Smart0YrgbMst, (u32)PresentIova);
\tvopwr(VopCfgDone, 0x8001);
\tvopwr(Smart0Region0Ctrl, 1);
"""


def problems(body):
    fails = []
    if "vopwr(Smart0Region0Ctrl, 0)" in body:
        fails.append("the window is disabled around the commit")
    cfg = body.find("vopwr(VopCfgDone,")
    if cfg < 0:
        return fails + ["no config-done write"]
    if body.count("vopwr(VopCfgDone,") != 1:
        fails.append("more than one config-done write")
    for name, need in (("Smart0YrgbMst", True), ("Smart0Region0Ctrl, 1", True)):
        at = body.find("vopwr(" + name)
        if need and at < 0:
            fails.append(f"{name} is not staged")
        elif at > cfg:
            fails.append(f"{name} is written after the config done")
    if body.find("voprd(VopCfgDone)") < cfg:
        fails.append("the VP0 done bit is not polled after the commit")
    if body.find("rkiommumap(") > cfg:
        fails.append("the new IOVA is not mapped before the commit")
    poll = body.find("voprd(VopCfgDone)")
    if body.find("rkiommuunmap(", poll) < 0:
        fails.append("the old IOVA is not dropped after the frame sync")
    for name in ("PresentIova0", "PresentIova1"):
        if name not in body:
            fails.append(f"{name} is missing: not ping-ponging")
    return fails


def extract(text):
    start = text.index("vop2present(u64 pa, u64 size)\n{")
    end = text.index("\n}\n", start) + 3
    return text[start:end]


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] == "--self-test":
        old = problems(OLD)
        if not old:
            print("SELFTEST FAIL: the old disable/commit/enable order passed")
            return 1
        print("SELFTEST PASS: the old order is rejected: " + "; ".join(old))
        return 0
    body = extract(VOP2.read_text())
    fails = problems(body)
    if fails:
        print("vop2present order FAIL:")
        for f in fails:
            print("  " + f)
        return 1
    print("vop2present order PASS: address+enable staged before one config "
          "done, VP0 done bit polled, old IOVA dropped after the sync")
    return 0


if __name__ == "__main__":
    sys.exit(main())
