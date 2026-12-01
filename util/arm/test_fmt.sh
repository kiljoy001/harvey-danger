#!/bin/sh
# Host UBSan/ASan test for the Plan 9 fmt quote path.  clang-23 is used
# because GCC does not instrument pointer arithmetic on null.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CC=${CC:-clang-23}
OUT=${TMPDIR:-/tmp}/opencode/test_fmt
cd "$ROOT" || exit 2
$CC -w -fsanitize=address,undefined -fno-sanitize-recover=all -g \
	-I arm/include -I sys/include -I sys/src/libc -I sys/src/libc/fmt \
	-o "$OUT" util/arm/test_fmt.c \
	sys/src/libc/fmt/dofmt.c sys/src/libc/fmt/fmt.c \
	sys/src/libc/fmt/fmtquote.c sys/src/libc/fmt/errfmt.c \
	sys/src/libc/fmt/snprint.c sys/src/libc/fmt/vsnprint.c \
	sys/src/libc/fmt/fmtlock.c \
	sys/src/libc/port/rune.c sys/src/libc/port/utflen.c || exit 1
"$OUT"
