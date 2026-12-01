#!/usr/bin/env python3
"""Run the d8 `sys` binding test on Harvey in QEMU.

/dis/d8 /dis/js/sys-test.js exercises the file half of Inferno's Sys
module from JavaScript: dirread, stat, open/read, create/write, read
back, remove and mkdir, all through the namespace the process runs in.

    python3 util/arm64/test_js.py

It goes through test_dis.py, which stages the V8 binary and the script
on a 9P mount served from build/arm64-dis/dis, so the engine and the app
come over the wire like any other file.
"""

from pathlib import Path
import subprocess
import sys


def main() -> None:
    ROOT = Path(__file__).resolve().parents[2]
    runner = ROOT / "util/arm64/test_dis.py"
    if not (ROOT / "build/arm64-v8/d8").is_file():
        sys.exit("no build/arm64-v8/d8; run util/arm64/build_v8.py first")
    sys.exit(subprocess.run(
        [sys.executable, str(runner),
         "--run", "/dis/d8 /dis/js/sys-test.js",
         "--expect", "done"]).returncode)


if __name__ == "__main__":
    main()
