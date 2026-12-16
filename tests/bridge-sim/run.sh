#!/bin/sh
# Linux only. Supply the Include directory from the official EOS C SDK.
set -eu
: "${EOS_INCLUDE:?Set EOS_INCLUDE to the EOS SDK Include directory}"
testdir=$(dirname "$0")
binary=$(mktemp)
trap 'rm -f "$binary"' EXIT
for source in sim rooms; do
cc -std=c11 -O1 -fsanitize=undefined -fno-sanitize-recover=all -ffunction-sections \
  -Wl,--gc-sections -I"$testdir" -I"$EOS_INCLUDE" "$testdir/$source.c" -o "$binary"
timeout 10 "$binary"
done
