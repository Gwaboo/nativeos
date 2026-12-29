#!/bin/bash
# Build two independent, relocation-free x86-64 applications. The OS pins
# complete objects, including their ELF metadata. Neither is linked into it.
set -euo pipefail
export LC_ALL=C
out=${1:-build}
mkdir -p "$out"
for v in 1 2; do
    obj="$out/elapsed$v.o"
    gcc -std=c11 -Wall -Wextra -Werror -O2 -m64 -mno-red-zone -ffreestanding -fpic \
        -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables \
        -fno-ident -fcf-protection=none -DELAPSED_VERSION="$v" -c design/elapsed.c -o "$obj"
    [[ $(stat -c %s "$obj") -le 4096 && -z $(nm -u "$obj") ]]
    readelf -rW "$obj" | grep -q 'There are no relocations'
done
python3 -B - "$out" <<'PY'
import pathlib, sys
from packages.catalog import pinned_elapsed
root = pathlib.Path(sys.argv[1])
with (root / "elapsed_pins.h").open("w") as out:
    for version in (1, 2):
        data = (root / f"elapsed{version}.o").read_bytes()
        # A different toolchain can produce a different valid local object.
        if version == 2 and data == pinned_elapsed():
            print("#define elapsed_v2 elapsed_release_v2", file=out)
            continue
        print(f"static const unsigned char elapsed_v{version}[]={{", file=out)
        for i in range(0, len(data), 20):
            print(",".join(str(b) for b in data[i:i+20])+",", file=out)
        print("};", file=out)
PY
