#!/usr/bin/env python3
"""Turns the frames written by mc_doc_pictures --frames into the animated demo.

Usage: python tools/make_demo.py <frames dir> <out.gif> [--width 900]

The frames folder holds frame_NNN.png and frames.csv ("file,milliseconds" per line). Needs Pillow.
"""

import argparse
import csv
from pathlib import Path

from PIL import Image

MAX_BYTES = 3_000_000


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frames", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--width", type=int, default=900)
    args = parser.parse_args()

    images, durations = [], []
    with open(args.frames / "frames.csv", newline="", encoding="utf-8") as f:
        for name, milliseconds in csv.reader(f):
            image = Image.open(args.frames / name).convert("RGB")
            height = round(image.height * args.width / image.width)
            images.append(image.resize((args.width, height), Image.LANCZOS))
            durations.append(int(milliseconds))

    # One palette for all frames (taken from all of them): colours do not flicker between frames
    # and unchanged areas stay unchanged, which is what keeps the file small. No dithering, for
    # the same reason and for readable text.
    sheet = Image.new("RGB", (args.width, images[0].height * len(images)))
    for i, image in enumerate(images):
        sheet.paste(image, (0, i * image.height))
    palette = sheet.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    frames = [image.quantize(palette=palette, dither=Image.Dither.NONE) for image in images]

    args.out.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(args.out, save_all=True, append_images=frames[1:], duration=durations, loop=0,
                   optimize=True)
    size = args.out.stat().st_size
    print(f"{args.out}: {len(frames)} frames, {sum(durations) / 1000:.1f} s, {size / 1e6:.2f} MB")
    if size > MAX_BYTES:
        raise SystemExit("the animation is too large")


if __name__ == "__main__":
    main()
