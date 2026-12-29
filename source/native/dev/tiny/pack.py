"""Build the RV64 + x86-64 TinyCC package and its recovery block."""
import hashlib
import json
from pathlib import Path
import sys


def pack(data):
    # Find matches across both guests. Keep only a bounded search through
    # previous positions with the same first four bytes.
    packed = bytearray()
    recent = {}
    prev = [-1] * len(data)
    through = 0

    def literals(start, end):
        for i in range(start, end, 64):
            chunk = data[i:min(i + 64, end)]
            packed.append(len(chunk) - 1)
            packed.extend(chunk)

    for pos in range(len(data) - 3):
        key = data[pos:pos + 4]
        ref = prev[pos] = recent.get(key, -1)
        recent[key] = pos
        if pos < through:
            continue
        gain = 0
        limit = min(67, len(data) - pos)
        for _ in range(12):
            if ref < 0:
                break
            distance = pos - ref
            width = (distance.bit_length() + 7) // 8
            length = 4
            while length < limit and data[ref + length] == data[pos + length]:
                length += 1
            if length - width - 1 > gain:
                gain = length - width - 1
                count, offset = length, distance.to_bytes(width, 'little')
                if count == limit:
                    break
            ref = prev[ref]
        if gain:
            literals(through, pos)
            packed.append((len(offset) << 6) | (count - 4))
            packed.extend(offset)
            through = pos + count
    literals(through, len(data))
    return packed


def array(out, name, data):
    print(f'static const unsigned char {name}[{len(data)}]={{', file=out)
    for i in range(0, len(data), 24):
        print(','.join(map(str, data[i:i + 24])) + ',', file=out)
    print('};', file=out)


def build(dest, rv, x64):
    if not (0 < len(rv) < 0xc0000 - 4096 and 0 < len(x64) < 0xc0000 - 4096):
        raise ValueError('Invalid TinyCC guest size')
    raw = rv + x64
    seed = pack(raw)
    (dest / 'tinycc.pkg').write_bytes(raw)
    with (dest / 'tiny.h').open('w', encoding='ascii', newline='\n') as out:
        print('#ifndef NATIVE_TINY_IMAGES_H\n#define NATIVE_TINY_IMAGES_H', file=out)
        print(f'enum {{ TINY_RV_BYTES={len(rv)}, TINY_X64_BYTES={len(x64)}, '
              'TINY_PACKAGE_BYTES=TINY_RV_BYTES+TINY_X64_BYTES };', file=out)
        array(out, 'tiny_digest', hashlib.sha256(raw).digest())
        array(out, 'tiny_rv_digest', hashlib.sha256(rv).digest())
        array(out, 'tiny_x64_digest', hashlib.sha256(x64).digest())
        array(out, 'tiny_seed', seed)
        print('#ifdef NATIVE_X64_HOST', file=out)
        examples = Path(__file__).resolve().parent.parent / 'examples'
        for name in ('window', 'edu', 'pch', 'sata', 'pci'):
            symbol = 'tiny_window_demo' if name == 'window' else 'tiny_driver_' + name
            demo = (examples / (name + '.c')).read_text(encoding='ascii')
            print(f'static const char {symbol}[]={json.dumps(demo)};', file=out)
        print('#endif\n#endif', file=out)
    print(f'TinyCC package {len(raw)} bytes, recovery block {len(seed)} bytes')


if __name__ == '__main__':
    dest, rv, x64 = map(Path, sys.argv[1:])
    build(dest, rv.read_bytes(), x64.read_bytes())
