"""Rebuild the Swan artwork masks after editing art/swan-counter.svg.

    python -m pip install PyMuPDF Pillow
    python tools/compile_swan_art.py

Normal firmware builds use the generated header directly.
"""
from pathlib import Path

import fitz
from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
NAMES = ["jackal", "cloth", "curl", "fireDrill", "vulture", "stick"]
WIDTH = 128
HEIGHT = 208


def main():
    with fitz.open(ROOT / "art/swan-counter.svg") as doc:
        page = doc[0]
        if page.rect.width != WIDTH * len(NAMES) or page.rect.height != HEIGHT:
            raise ValueError("Expected six adjacent 128 × 208 panels")
        pix = page.get_pixmap(matrix=fitz.Matrix(4, 4), colorspace=fitz.csGRAY)
    strip = Image.frombytes("L", (pix.width, pix.height), pix.samples)
    strip = strip.resize((WIDTH * len(NAMES), HEIGHT), Image.Resampling.LANCZOS)
    strip = strip.point(lambda v: 255 if v >= 116 else 0)
    lines = [
        "// Packed row-major ink masks rasterized from the editable art/swan-counter.svg.",
        "struct Sprite { uint8_t left, top, width, height; const uint8_t* bits; };",
    ]
    entries = []
    for index, name in enumerate(NAMES):
        start = WIDTH * index
        tile = strip.crop((start, 0, start + WIDTH, HEIGHT))
        bounds = tile.getbbox()
        if not bounds:
            raise ValueError(f"{name}: empty drawing")
        x, y = bounds[:2]
        mask = tile.crop(bounds).convert("1")
        data = mask.tobytes()
        lines.append(f"static constexpr uint8_t {name}[] = {{")
        for offset in range(0, len(data), 20):
            chunk = data[offset:offset+20]
            lines.append("    " + ", ".join(f"0x{value:02x}" for value in chunk) + ",")
        lines.append("};")
        entries.append(f"    {{{x},{y},{mask.width},{mask.height},{name}}},")
    lines.extend(["static constexpr Sprite symbols[] = {", *entries, "};"])
    (ROOT / "src/gfx/dharma_masks.inc").write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


if __name__ == "__main__":
    main()
