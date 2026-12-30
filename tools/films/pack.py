#!/usr/bin/env python3
"""Makes f1-film.dat, the restored films that runtime/films.cpp shows.

    pack.py GAME.iso FOLDER f1-film.dat

GAME.iso is the Italian disc; the films of the English one are the same. The
folder has a restored film for each that is to be replaced, with its name, for
example S_MONZA.mp4: H.264, 8 bits, 4:2:0, all of the same size, and as many
frames as the original. The game's own picture is 4:3 in the middle, what is
left and right of it shows on wide screens. Their sound is not used: the game
plays its own. Needs numpy, pycdlib and ffmpeg.

The films and the finished file belong to the game: keep both out of Git.

The game goes on playing the films of the disc. Our runtime recognizes each
frame by a checksum of its colour numbers and palette, and shows the restored
one instead. All numbers are little-endian:

    "F1FILM01", u32 films, u32 width, u32 height, u32 0, u64 size of the file
    for each film: name (16 bytes), u32 frames, u32 0, u64 where its tables are
    tables: for each frame, in the order of showing: u64 checksum
            for each frame, in the order of decoding: u64 where, u32 size,
            u32 which frame it is, and 1 << 31 when decoding can start there
    the frames, as H.264 with start codes
"""
import concurrent.futures
import json
import pathlib
import struct
import subprocess
import sys
import tempfile

import numpy
import pycdlib

RECORD = 43797  # two frames, and the sound that goes with them
FACTOR, MASK = 0x9E3779B97F4A7C15, (1 << 64) - 1


def patterns(program):
    """The tables of the game's own decoder, from object 1 of F1.EXE."""
    start = program.index(b"LE\0\0")
    objects, pages = struct.unpack_from("<I", program, start + 0x40)[0], struct.unpack_from("<I", program, start + 0x80)[0]
    size = struct.unpack_from("<I", program, start + objects)[0]
    code = program[pages:pages + size]
    where, colours = 0x139FC0, 0x13A497
    if code[where + 8:where + 24] != bytes(12) + b"\1" * 4:
        raise SystemExit("This is not the F1.EXE of the Italian disc")
    count = 155
    return (numpy.frombuffer(code, numpy.uint8, count * 8, where).reshape(count, 8),
            numpy.frombuffer(code, numpy.uint8, count, colours).astype(numpy.int64))


def unpack(data):
    out, i = bytearray(), 0
    while i < len(data):
        count, kind = data[i] & 31, data[i] >> 5
        i += 1
        if kind in (0, 1, 6, 7):
            if kind:
                count += data[i] << 5
                i += 1
            out += data[i:i + count + 1]
            i += count + 1
            continue
        if kind == 2:
            back = data[i]
            i += 1
        elif kind == 3:
            count, back = count + (data[i] << 5), data[i + 1]
            i += 2
        elif kind == 4:
            back = data[i] | data[i + 1] << 8
            i += 2
        else:
            count, back = count + (data[i] << 5), data[i + 1] | data[i + 2] << 8
            i += 3
        count += 4
        back += count
        for _ in range(count):
            out.append(out[-back])
    return bytes(out)


def checksum(picture, palette):
    """As in runtime/films.cpp: 320x200 numbers of colours, then the colours 1 to 248."""
    value = 0
    for word in struct.unpack("<8093Q", picture + palette):
        value = (value ^ word) * FACTOR & MASK
        value ^= value >> 32
    return value


def checksums(film, blocks, colours):
    """Of each frame."""
    frames = []
    for at in range(0, len(film), RECORD):
        record = film[at:at + RECORD]
        first, second = struct.unpack_from("<2H", record)
        codes = numpy.frombuffer(unpack(record[0x301 + first:0x301 + first + second]), numpy.uint8)
        pixels = numpy.frombuffer(record[0x301:0x301 + first] + bytes(16), numpy.uint8)
        begins = numpy.concatenate([[0], numpy.cumsum(colours[codes])[:-1]])
        both = pixels[begins[:, None] + blocks[codes]].reshape(100, 160, 2, 2, 2).transpose(2, 0, 3, 1, 4)
        palette = bytes(value & 63 for value in record[4:4 + 248 * 3])
        for picture in both:
            frames.append(checksum(picture.tobytes(), palette))
    return frames


def packets(path):
    """The compressed frames in the order of decoding: data, place in the order of showing, whether decoding can start."""
    probe = ["ffprobe", "-v", "error", "-select_streams", "v:0", "-of", "json", "-show_entries"]
    info = json.loads(subprocess.run(probe + ["packet=pts,flags:stream=codec_name,pix_fmt,width,height", path], check=True, capture_output=True).stdout)
    stream = info["streams"][0]
    if (stream["codec_name"], stream["pix_fmt"]) != ("h264", "yuv420p"):
        raise SystemExit(f"{path} is not H.264 with 8 bits and 4:2:0")
    with tempfile.TemporaryDirectory() as folder:
        raw = pathlib.Path(folder) / "film.h264"
        # Each frame then begins with an access unit delimiter, which appears nowhere else.
        subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-map", "0:v:0", "-c", "copy", "-bsf:v", "h264_mp4toannexb,h264_metadata=aud=insert", raw], check=True)
        data = raw.read_bytes()
    parts = [b"\0\0\0\1\x09" + part for part in data.split(b"\0\0\0\1\x09")[1:]]
    if len(parts) != len(info["packets"]):
        raise SystemExit(f"{path}: {len(parts)} frames instead of {len(info['packets'])}")
    order = {pts: i for i, pts in enumerate(sorted(int(p["pts"]) for p in info["packets"]))}
    return (stream["width"], stream["height"]), [(part, order[int(p["pts"])], "K" in p["flags"]) for part, p in zip(parts, info["packets"])]


def prepare(job):
    name, film, path, blocks, colours = job
    size, frames = packets(path)
    sums = checksums(film, blocks, colours)
    if len(sums) != len(frames):
        raise SystemExit(f"{path} has {len(frames)} frames, the original {len(sums)}")
    if not frames[0][2]:
        raise SystemExit(f"{path} does not start with a whole picture")
    return name, size, sums, frames


def write(path, films):
    """films: name, size, checksums and packets of each. Returns the size of the file."""
    sizes = {size for _, size, _, _ in films}
    if len(sizes) != 1:
        raise SystemExit(f"The films are not all of the same size: {sizes}")

    tables = 32 + 32 * len(films)
    data = tables + sum(24 * len(sums) for _, _, sums, _ in films)
    total = data + sum(len(part) for _, _, _, frames in films for part, _, _ in frames)
    with open(path, "wb") as out:
        out.write(struct.pack("<8s4IQ", b"F1FILM01", len(films), *sizes.pop(), 0, total))
        for name, _, sums, _ in films:
            out.write(struct.pack("<16s2IQ", name.encode(), len(sums), 0, tables))
            tables += 24 * len(sums)
        for _, _, sums, frames in films:
            out.write(struct.pack(f"<{len(sums)}Q", *sums))
            for part, which, start in frames:
                out.write(struct.pack("<Q2I", data, len(part), which | start << 31))
                data += len(part)
        for _, _, _, frames in films:
            for part, _, _ in frames:
                out.write(part)
    return total


def main():
    disc = pycdlib.PyCdlib()
    disc.open(sys.argv[1])

    def read(path):
        with disc.open_file_from_iso(iso_path=path) as file:
            return file.read()

    names = {str(child.file_identifier(), "ascii").split(";")[0]: str(child.file_identifier(), "ascii") for child in disc.list_children(iso_path="/MOVIE") if child.is_file()}
    blocks, colours = patterns(read(next(f"/{child.file_identifier().decode()}" for child in disc.list_children(iso_path="/") if child.file_identifier().startswith(b"F1.EXE"))))
    jobs = []
    for path in sorted(pathlib.Path(sys.argv[2]).rglob("*.mp4")):
        name = path.stem.upper() + ".MOV"
        if name not in names:
            raise SystemExit(f"The disc has no {name}")
        jobs.append((name, read("/MOVIE/" + names[name]), path, blocks, colours))
    with concurrent.futures.ProcessPoolExecutor() as pool:
        films = list(pool.map(prepare, jobs))
    total = write(sys.argv[3], films)
    missing = sorted(set(names) - {name for name, *_ in films})
    print(f"{len(films)} films, {total} bytes" + (f"; still as on the disc: {', '.join(missing)}" if missing else ""))


if __name__ == "__main__":
    main()
