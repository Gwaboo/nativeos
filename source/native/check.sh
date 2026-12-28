#!/bin/bash
set -eu
cd "$(dirname "$0")"
mkdir -p build
bash version.sh build
P=${EFI_PREFIX:-/usr}
I="$P/include/efi"
gcc -I. -O2 tests/samples.c -o build/sample
build/sample > build/regression.pcap
for t in test replay ringtest return_path_test lease_test gap_test turbo_test worker_test simd_test cache_test copy_test latency_test panel_test desktop_test document_test layout_test manager_test strips_test deadlines_test active_clock_test pages_test menu_timer_test; do
  # Driver tests include native.c. Discard unreachable UI callback tables
  # before ASan registers globals so isolated tests need no storage or EFI stubs.
  flags=()
  case "$t" in ringtest|cache_test|latency_test) flags=(-flto);; esac
  gcc "${flags[@]}" -I. -Ibuild -I"$I" -I"$I/x86_64" -DGNU_EFI_USE_MS_ABI -O2 -fshort-wchar \
  -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -fsanitize=undefined,address -no-pie "tests/$t.c" -o "build/$t"
  "build/$t" build/regression.pcap
done
