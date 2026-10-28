"""Package the generated PNG artwork as a multi-resolution Windows ICO.

This only performs format conversion/downscaling; the artwork is not redrawn.
Requires Pillow: python -m pip install pillow
"""

import argparse
from pathlib import Path

from PIL import Image


SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with Image.open(args.source) as source:
        artwork = source.convert("RGBA")
    if artwork.width != artwork.height or artwork.width < max(SIZES):
        raise ValueError("Source must be square and at least 256 pixels wide")
    if artwork.getchannel("A").getextrema() != (0, 255):
        raise ValueError("Expected genuine transparent corners and opaque artwork")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    artwork.save(args.output, format="ICO", sizes=[(n, n) for n in SIZES])
    with Image.open(args.output) as packaged:
        assert packaged.ico.sizes() == {(n, n) for n in SIZES}
        for n in SIZES:
            frame = packaged.ico.getimage((n, n)).convert("RGBA")
            assert frame.size == (n, n)
            assert frame.getpixel((0, 0))[3] == 0
            assert frame.getchannel("A").getextrema()[1] == 255
    print(f"Verified {args.output}: {', '.join(str(n) for n in SIZES)} px, RGBA")


if __name__ == "__main__":
    main()
