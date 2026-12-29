#!/usr/bin/env python3
"""Adds the high-definition letters, buttons and other small images to f1-hd.dat.

    pack_sprites.py [--add] f1-hd.dat FOLDER [FOLDER...]

runtime/sprites.cpp shows them, and include/recomp/large_images.hpp describes
this part of the file. They go to the end of the file, in place of any that it
already has, or with "--add" after those: run this after pack.py. The pictures
of pack.py stay as they are, and programs that know nothing of small images
ignore them. The folders and the finished file hold graphics of the game: keep
them out of Git.

Each folder has a file sprites.json, a list with one entry for each image:

    {"game": "NAME.png",    the image of the game, with its numbers of colours
                            and 0 where it is empty, frames below each other
     "frames": N,           how many there are
     "solid": true,         optional: the game draws the colour 0 too
     "art": "NAME.png",     the large one: four times wider and higher, with
                            cover, or a JPEG file without
     "team": "NAME.png",    optional, grey with cover: where its cover says so
                            the team's colour goes, as dark as the grey
     "mono": N,             optional: only the cover of the large image counts,
                            the colour is number N of the palette, or the one
                            that the game asks for
     "pointer": true,       optional: the game's mouse pointer
     "colours": {"N": [r, g, b], ...}}   optional, up to four: what these numbers
                            of the image are in the palette that it is made for

With "colours" the large image is only shown while the palette has these, or
darker ones in the same proportion, as when the game fades in. An image can have
several entries, with a large one for each palette.

The textures of the 3D view, from 3D.RSC, have other entries. The game's image
is the whole texture as it is there, and only one entry of it counts:

    {"game": "NAME.png", "texture": true, "art": "NAME.jpg",
     "cover": "NAME.png",   optional, with cover, for the holes of the texture
     "colours": {...}}
"""
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

MARK = b"F1SPRIT1"
SCALE = 4


def checksum(pixels, solid):
    """As LargeImages::checksum."""
    value = 0xCBF29CE484222325
    for number in (pixels.shape[1], pixels.shape[0], int(solid), *pixels.tobytes()):
        value = (value ^ number) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return value


def main():
    arguments = sys.argv[1:]
    add = arguments[:1] == ["--add"]
    if add:
        del arguments[0]
    if len(arguments) < 2:
        sys.exit(__doc__)
    file = Path(arguments[0])
    data = file.read_bytes()
    numbers, parts, looks, known = {}, [], {}, {}
    if data[-8:] == MARK:
        start = struct.unpack("<I", data[-12:-8])[0]
        if add:
            count, look_count = struct.unpack_from("<II", data, start)
            for i in range(count):
                at = struct.unpack_from("<4I", data, start + 8 + 16 * i)
                parts.append(tuple(data[at[k] : at[k] + at[k + 1]] for k in (0, 2)))
                numbers[parts[-1]] = i
            for i in range(look_count):
                at = start + 8 + 16 * count + 32 * i
                known[struct.unpack_from("<Q", data, at)[0], data[at + 8 : at + 32]] = None
        data = data[:start]
    for folder in map(Path, arguments[1:]):
        for entry in json.loads((folder / "sprites.json").read_text()):
            game = np.array(Image.open(folder / entry["game"]))
            texture = entry.get("texture", False)
            frames, solid = entry.get("frames", 1), entry.get("solid", texture)
            height = game.shape[0] // frames
            names = tuple(folder / entry[n] if entry.get(n) else None for n in ("art", "cover" if texture else "team"))
            for name, mode in zip(names, ("RGBA", "LA")):
                if not name:
                    continue
                with Image.open(name) as image:
                    if image.mode != mode and (mode, image.mode) != ("RGBA", "RGB") or image.size != (game.shape[1] * SCALE, game.shape[0] * SCALE):
                        sys.exit(f"{name}: not {mode} or not {SCALE} times the size of {entry['game']}")
            pictures = tuple(name.read_bytes() if name else b"" for name in names)
            art = numbers.setdefault(pictures, len(parts))
            if art == len(parts):
                parts.append(pictures)
            mono = entry.get("mono")
            kind = 3 if texture else 2 if mono is not None else 1 if names[1] else 0
            colours = [(int(n), c) for n, c in entry.get("colours", {}).items()]
            for frame in range(frames):
                pixels = game[frame * height : (frame + 1) * height]
                if not solid and not pixels.any():
                    continue
                look = struct.pack("<HH4B", art, frame, kind, mono or 0, entry.get("pointer", False), len(colours))
                look += bytes(n for n, _ in colours).ljust(4, b"\0") + bytes(v for _, c in colours for v in c).ljust(12, b"\0")
                looks.setdefault((checksum(pixels, solid), look), None)

    # New ones take the place of those for the same image.
    new = {number for number, _ in looks}
    looks.update((key, None) for key in known if key[0] not in new)
    start = len(data)
    offset = start + 8 + 16 * len(parts) + 32 * len(looks)
    head, body = struct.pack("<II", len(parts), len(looks)), b""
    chunks = []
    for pictures in parts:
        for picture in pictures:
            head += struct.pack("<II", offset, len(picture))
            chunks.append(picture)
            offset += len(picture)
    body = b"".join(struct.pack("<Q", number) + look for number, look in looks)
    end = struct.pack("<I", start) + MARK
    new = file.with_name(file.name + ".new")
    new.write_bytes(data + head + body + b"".join(chunks) + end)
    new.replace(file)
    print(f"{len(parts)} large images for {len(looks)} of the game, {offset - start >> 10} KB")


if __name__ == "__main__":
    main()
