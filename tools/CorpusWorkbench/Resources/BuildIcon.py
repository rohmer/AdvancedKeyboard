"""Render the editable Corpus Workbench SVG to PNG and Windows icon frames.

Requires CairoSVG and Pillow. Uses no fonts, external images or network assets.
Run from any directory with: python tools/CorpusWorkbench/Resources/BuildIcon.py
"""
from __future__ import annotations

import io
from pathlib import Path

import cairosvg
from PIL import Image

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def main() -> None:
    resources = Path(__file__).resolve().parent
    rendered = cairosvg.svg2png(url=str(resources / "CorpusWorkbench.svg"), output_width=512, output_height=512)
    icon = Image.open(io.BytesIO(rendered)).convert("RGBA")
    icon.save(resources / "CorpusWorkbench.png", optimize=True)
    sizes = [(size, size) for size in SIZES]
    icon.save(resources / "CorpusWorkbench.ico", format="ICO", sizes=sizes, bitmap_format="bmp")
    with Image.open(resources / "CorpusWorkbench.ico") as check:
        if check.ico.sizes() != set(sizes):
            raise RuntimeError("Generated icon is missing a required size")
        for size in sizes:
            if check.ico.getimage(size).getextrema()[3] != (0, 255):
                raise RuntimeError(f"Missing transparent icon edge at {size}")
    print(f"Rendered CorpusWorkbench.png (512px) and {len(sizes)} ICO sizes")


if __name__ == "__main__":
    main()
