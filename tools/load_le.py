"""Load ordinary LE pages into zero-initialized object images, before fixups."""
import argparse
import struct
from pathlib import Path
from inspect_le import inspect

def load(data):
    info = inspect(data)
    h = info['header_offset']
    u32 = lambda p: struct.unpack_from('<I', data, h+p)[0]
    page_size = info['page_size']
    count = info['pages']
    last = u32(0x2c) or page_size
    table = h + u32(0x48)
    base = u32(0x80)
    if not page_size or last > page_size or table+4*count > len(data):
        raise ValueError('Invalid page table')
    result = []
    for obj in info['objects']:
        if obj['size'] > 128*1024*1024:
            raise ValueError('Object too large')
        image = bytearray(obj['size'])
        for i in range(obj['pages']):
            index = obj['first_page'] + i - 1
            if not 0 <= index < count:
                raise ValueError('Invalid page index')
            entry = data[table+4*index:table+4*index+4]
            number = int.from_bytes(entry[:3], 'big')
            kind = entry[3]
            if kind == 3:
                continue
            if kind != 0 or not 1 <= number <= count:
                raise ValueError('Unsupported page encoding')
            start = base + (number-1)*page_size
            size = last if number == count else page_size
            if start+size > len(data):
                raise ValueError('Truncated page')
            dest = i*page_size
            size = min(size, max(0, len(image)-dest))
            image[dest:dest+size] = data[start:start+size]
        result.append((obj, image))
    return result

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    objects = load(a.exe.read_bytes())
    a.output.mkdir(parents=True, exist_ok=True)
    for obj, image in objects:
        (a.output / ('object-%d.bin' % obj['index'])).write_bytes(image)
        print(obj['index'], hex(obj['base']), len(image))
