#!/usr/bin/env python3
"""Makes sample.dat and expected.txt, two short films of a moving test picture
in the format of tools/films/pack.py. Needs ffmpeg with x264, and numpy."""
import pathlib, struct, subprocess, sys, tempfile
import numpy
sys.path.insert(0, str(pathlib.Path(__file__).parents[2] / "tools/films"))
import pack

WIDTH, HEIGHT, FRAMES = 128, 72, 40
folder = pathlib.Path(__file__).parent
films, expected = [], []
for film in range(2):
    with tempfile.TemporaryDirectory() as work:
        file = pathlib.Path(work) / "a.mp4"
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"testsrc2=s={WIDTH}x{HEIGHT}:r=25,hue=h={film * 90}", "-frames:v", str(FRAMES), "-pix_fmt", "yuv420p",
                        "-c:v", "libx264", "-x264-params", "keyint=15:bframes=3:direct=spatial:partitions=b8x8:b-adapt=0", "-crf", "24", str(file)], check=True)
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(file), "-f", "rawvideo", "-"], check=True, capture_output=True).stdout
        frames = numpy.frombuffer(raw, numpy.uint8).reshape(FRAMES, -1).astype(int)
        for f in frames:
            size = WIDTH * HEIGHT
            y = f[:size].reshape(HEIGHT, WIDTH)
            u, v = (f[size + i * size // 4:][:size // 4].reshape(HEIGHT // 2, -1).repeat(2, 0).repeat(2, 1) - 128 for i in range(2))
            light = (y - 16) * 76309 + 32768
            bgr = numpy.stack([light + 132201 * u, light - 25675 * u - 53279 * v, light + 104597 * v], -1) >> 16
            total = 0
            for byte in bgr.clip(0, 255)[::-1].astype(numpy.uint8).tobytes():
                total = (total * 31 + byte) & 0xFFFFFFFF
            expected.append(total)
        # What the game shows: every pixel has the number of the frame, on a palette of the film.
        sums = [pack.checksum(bytes([i]) * 64000, bytes([film]) * 744) for i in range(FRAMES)]
        size, frames = pack.packets(file)
        films.append((f"FILM{film}.MOV", size, sums, frames))
pack.write(folder / "sample.dat", films)
(folder / "expected.txt").write_text("".join(f"{value}\n" for value in expected))
