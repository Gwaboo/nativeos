#!/bin/bash
set -eu
cd "$(dirname "$0")"
mkdir -p build
P=${EFI_PREFIX:-/usr}
I="$P/include/efi"
gcc -O2 samples.c -o build/sample
build/sample > build/regression.pcap
for t in test replay ringtest gap_test turbo_test worker_test panel_test deadlines_test active_clock_test pages_test menu_timer_test; do
  gcc -I"$I" -I"$I/x86_64" -DGNU_EFI_USE_MS_ABI -O2 -fshort-wchar \
  -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -fsanitize=undefined,address -no-pie "$t.c" -o "build/$t"
  "build/$t" build/regression.pcap
done
