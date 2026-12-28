#!/bin/sh
# Tests ELM327 mode on the PC. Needs only a C compiler.
set -e
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
${CC:-cc} -std=c11 -g -Wall -Wextra -Wshadow -fsanitize=address,undefined \
    -include tests/board_pc.h -Isrc -o "$bin" \
    tests/elm_test.c src/elm.c src/kline.c src/trace.c
"$bin"
