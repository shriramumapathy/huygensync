#!/usr/bin/env python3
"""Writes packaging/windows/huysync.ico: the mark on the app's dark tile at 16 to 256 px, for the Windows
app's window and installer. The mark's pixels come from the tray's own renderer (apps/huysync-tray/
tray_icon.cpp, through a small program given as the first argument: SIZE -> ARGB bytes on stdout), so the
icon never differs from the tray's. Pillow (HPND) is needed to run this; its output is committed.

  python3 scripts/make_windows_icon.py PATH/TO/dump
"""
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw

TILE = (21, 22, 28, 255)
SIZES = [16, 24, 32, 48, 64, 128, 256]


def mark(dump: str, size: int) -> Image.Image:
    raw = subprocess.run([dump, str(size)], capture_output=True, check=True).stdout
    rgba = bytes(raw[i + k] for i in range(0, len(raw), 4) for k in (1, 2, 3, 0))
    return Image.frombytes("RGBA", (size, size), rgba)


def tile(dump: str, size: int) -> Image.Image:
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(img).rounded_rectangle((0, 0, size - 1, size - 1), radius=round(size * 0.22), fill=TILE)
    inner = round(size * 0.86)
    m = mark(dump, inner)
    img.alpha_composite(m, ((size - inner) // 2, (size - inner) // 2))
    return img


def main() -> None:
    dump = sys.argv[1]
    out = Path(__file__).resolve().parent.parent / "packaging" / "windows" / "huysync.ico"
    big = tile(dump, 256)
    big.save(out, format="ICO", sizes=[(s, s) for s in SIZES], append_images=[tile(dump, s) for s in SIZES[:-1]])
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
