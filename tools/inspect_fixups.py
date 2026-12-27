"""Inspect LE fixup record boundaries without modifying original code."""
import argparse
import json
import struct
from pathlib import Path
from inspect_le import inspect

def fixup_pages(data):
    info = inspect(data)
    h = info['header_offset']
    def u32(p):
        return struct.unpack_from('<I', data, h+p)[0]
    count = info['pages']
    table = h + u32(0x68)
    records = h + u32(0x6c)
    if table + 4*(count+1) > len(data) or records > len(data):
        raise ValueError('Truncated fixup tables')
    offsets = struct.unpack_from('<%dI' % (count+1), data, table)
    if offsets[0] != 0 or records+offsets[-1] > len(data):
        raise ValueError('Invalid fixup record bounds')
    result = []
    for i, (start, end) in enumerate(zip(offsets, offsets[1:])):
        if end < start:
            raise ValueError('Non-monotonic fixup page offsets')
        result.append(dict(page=i+1, offset=records+start, size=end-start))
    return result

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('exe', type=Path)
    a = p.parse_args()
    pages = fixup_pages(a.exe.read_bytes())
    print(json.dumps(dict(pages=pages, total_bytes=sum(p['size'] for p in pages)), indent=2))
