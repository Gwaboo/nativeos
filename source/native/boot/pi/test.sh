#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
fw=${PI_FIRMWARE:-$HOME/.cache/nativeos/pi4-fw-5ae53961}
cc -Wall -Werror boot/pi/tree_test.c -lfdt -o build/pi/tree_test
build/pi/tree_test "$fw"/bcm2711-rpi-4-b.dtb
timeout -k 5 240 python3 -u boot/pi/check.py
