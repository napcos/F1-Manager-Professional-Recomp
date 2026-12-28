#!/usr/bin/env python3
"""Makes f1-hd.dat, the high-definition pictures that runtime/scenery.cpp shows.

    pack.py FOLDER f1-hd.dat

The folder and the finished file hold graphics of the game: keep both out of Git.

    game/NNN.png     the game's own background, 640x480 with its 256 colours
    art/NNN.jpg      the large picture for it: 856:480, so 108 of the game's
                     pixels more on each side
    art/NNNt.jpg     optional, grey and twice as wide: where the colour of the
                     team goes, and at its right how dark it is there
    icons.png        light, cover and lit form of the notification icons
    films/NAME/KKK.jpg, KKKt.jpg   the same for each frame of a film
    films/NAME.png   the game's own frames below each other
    pictures.json    {"team": [N...], "painted": [N...], "solid": [N...],
                      "icons": [N...], "patches": {"N": MOST},
                      "rest": {"N": [x, y]},
                      "still": {"N": [left, top, right, bottom]},
                      "films": [{"picture": N, "left": x, "top": y, "name": NAME}]}

"solid" lists backgrounds where pure green, magenta and blue are colours like
any other, and not marks for places that the game fills. "team" lists those
whose colours 193 to 250 the game replaces; other pictures with a NNNt.jpg get
the colour that the game used last. Where the game draws over one that is also
in "painted" in other shades of the team, the large picture stays and only
becomes lighter or darker. "patches" is for those where the game draws people
or things together with a piece of the background that is not quite the same:
MOST, 1 to 255, is how much its colours may differ for the large picture to be
shown there. "rest" is a place where the game's pointer is over nothing,
"still" a part whose small movements are not shown.
All numbers in the file are 32 bits, low byte first.
"""
import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

MARKERS = {(0, 255, 0), (255, 0, 255), (0, 0, 255)}  # colours the game draws over
IGNORED, PLAIN, TEAM, PAINTED = range(4)


def main(folder, target):
    about = json.loads((folder / "pictures.json").read_text())
    numbers = sorted(int(f.stem) for f in (folder / "art").glob("???.jpg"))
    films = [f for f in about["films"] if f["picture"] in numbers]
    frames = {f["name"]: sorted((folder / "films" / f["name"]).glob("???.jpg")) for f in films}
    start = 8 + 4 + 8 + len(numbers) * (8 + 8 + 4 + 8 + 16 + 256 + 768 + 640 * 480)
    start += 4 + sum(32 + 16 * len(f) for f in frames.values())
    head, blobs = io.BytesIO(), io.BytesIO()

    def word(*values):
        head.write(struct.pack(f"<{len(values)}I", *values))

    def add(data):
        word(start + blobs.tell() if data else 0, len(data))
        blobs.write(data)

    def art(file):
        add(file.read_bytes())
        colours = file.with_name(file.stem + "t.jpg")
        add(colours.read_bytes() if colours.exists() else b"")

    head.write(b"F1MHD002")
    word(len(numbers))
    add(np.asarray(Image.open(folder / "icons.png").convert("RGB")).tobytes())
    for n in numbers:
        image = Image.open(folder / "game" / f"{n:03}.png")
        palette = np.array((image.getpalette() + [0] * 768)[:768], np.uint8).reshape(256, 3)
        kinds = np.full(256, PLAIN, np.uint8)
        if n not in about["solid"]:
            kinds[[tuple(int(v) for v in c) in MARKERS for c in palette]] = IGNORED
        if n in about["team"]:
            kinds[193:251] = PAINTED if n in about.get("painted", []) else TEAM
        art(folder / "art" / f"{n:03}.jpg")
        word((n in about["icons"]) + 2 * about.get("patches", {}).get(str(n), 0), *about["rest"].get(str(n), (0, 0)), *about["still"].get(str(n), (0, 0, 0, 0)))
        head.write(kinds.tobytes() + palette.tobytes() + np.asarray(image, np.uint8).tobytes())
    word(len(films))
    for film in films:
        files = frames[film["name"]]
        strip = folder / "films" / (film["name"] + ".png")
        width, height = Image.open(strip).size
        word(numbers.index(film["picture"]), film["left"], film["top"], width, height // len(files), len(files))
        add(strip.read_bytes())
        for file in files:
            art(file)
    assert head.tell() == start
    target.write_bytes(head.getvalue() + blobs.getvalue())
    print(f"{len(numbers)} pictures, {len(films)} films, {target.stat().st_size >> 20} MB")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
