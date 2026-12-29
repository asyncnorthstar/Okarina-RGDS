#!/bin/sh
# Run from the repository root, even when building for a different CPU.
set -eu
out=${1:?expected destination directory}
mkdir -p "$out"
tmp=$(mktemp -d "$out/launcher-fonts.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
sh tools/compile.sh "${HOSTCXX:-c++}" -std=c++20 -Wall -Wextra -Werror tools/launcher-fonts.cpp \
  -l:libcairo.so.2 -l:libharfbuzz.so.0 -l:libfreetype.so.6 -o "$tmp/generate"
"$tmp/generate" >"$tmp/launcher-fonts.inc"
mv "$tmp/launcher-fonts.inc" "$out/"
