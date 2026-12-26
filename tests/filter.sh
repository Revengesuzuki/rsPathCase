#!/usr/bin/env bash
# Assembles src/filter_windows.s into src/filter_windows.hpp. With --check it only compares, and ctest does that on Linux.
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d); trap 'rm -r "$work"' EXIT
as --64 -o "$work/f.o" src/filter_windows.s
objcopy -O binary -j .text "$work/f.o" "$work/f.bin"
at() { nm "$work/f.o" | awk -v n="$1" '$3 == n { print "0x" $1 }'; }
{
  echo "// Made by tests/filter.sh from filter_windows.s. Do not change it by hand."
  echo "#pragma once"
  echo "#include <cstdint>"
  echo
  echo "struct FilterEntry { const char* call; std::uint16_t start, go, stop; };"
  echo "constexpr FilterEntry kFilterEntries[] = {"
  for n in NtCreateFile NtOpenFile NtQueryAttributesFile NtQueryFullAttributesFile NtQueryInformationByName \
           NtQueryDirectoryFile NtQueryDirectoryFileEx NtSetInformationFile; do
    printf '    {"%s", %d, %d, %d},\n' "$n" "$(at "$n")" "$(at "go_$n")" "$(at "stop_$n")"
  done
  echo "};"
  echo
  echo "constexpr unsigned kFilterFail = $(($(at stop)));"
  echo
  echo "constexpr unsigned char kFilterCode[] = {"
  od -An -v -tx1 -w20 "$work/f.bin" | sed 's/ \(..\)/ 0x\1,/g; s/^/   /'
  echo "};"
} > "$work/f.hpp"
if [ "${1:-}" = --check ]; then diff "$work/f.hpp" src/filter_windows.hpp; else cp "$work/f.hpp" src/filter_windows.hpp; fi
