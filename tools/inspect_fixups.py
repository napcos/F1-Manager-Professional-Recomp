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
    section_end = table + u32(0x30)
    table_end = table + 4*(count+1)
    if table < h+176 or not table_end <= records <= section_end <= len(data):
        raise ValueError('Invalid or overlapping fixup tables')
    offsets = struct.unpack_from('<%dI' % (count+1), data, table)
    if offsets[0] != 0 or records+offsets[-1] > section_end:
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
    print(json.dumps(dict(pages=pages, total_bytes=sum(p['size'] for p in pages),
                          nonempty_pages=sum(p['size'] > 0 for p in pages)), indent=2))
