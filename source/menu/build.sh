#!/bin/bash
set -eu
cd "$(dirname "$0")"
exec bash ../efi/build.sh menu -O3
