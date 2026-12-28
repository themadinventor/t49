#!/bin/sh
# Tests ELM327 mode and reader mode on the PC. Needs only a C compiler. With -v it
# also prints the reader's screens.
set -e
cd "$(dirname "$0")/.."
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
build() { # <name> <more sources...>
    name=$1
    shift
    ${CC:-cc} -std=c11 -g -Wall -Wextra -Wshadow -fsanitize=address,undefined \
        -include tests/board_pc.h -Isrc -o "$dir/$name" \
        "tests/$name.c" tests/ecu.c src/elm.c src/kline.c src/trace.c "$@"
}
build elm_test
build reader_test src/reader.c
"$dir/elm_test"
"$dir/reader_test" "$@"
