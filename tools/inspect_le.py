"""Inspect original executables locally; no game data is distributed."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

def inspect(data):
    if len(data) < 64 or data[:2] != b'MZ':
        raise ValueError('Expected MZ executable')
    off = struct.unpack_from('<I', data, 60)[0]
    if off + 176 > len(data) or data[off:off+2] != b'LE':
        raise ValueError('Expected LE header')
    if data[off+2:off+4] != b'\0\0':
        raise ValueError('Unsupported byte or word order')
    def u32(pos):
        return struct.unpack_from('<I', data, off+pos)[0]
    count = u32(0x44)
    table = off + u32(0x40)
    if table + count*24 > len(data):
        raise ValueError('Truncated object table')
    objects = []
    for i in range(count):
        size, base, flags, page, pages, reserved = struct.unpack_from('<6I', data, table+i*24)
        objects.append(dict(index=i+1, size=size, base=base, flags=flags, first_page=page, pages=pages))
    return dict(sha256=hashlib.sha256(data).hexdigest(), header_offset=off,
                pages=u32(0x14), page_size=u32(0x28), entry_object=u32(0x18),
                entry_offset=u32(0x1c), stack_object=u32(0x20),
                stack_offset=u32(0x24), objects=objects)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    args = parser.parse_args()
    print(json.dumps(inspect(args.exe.read_bytes()), indent=2))
