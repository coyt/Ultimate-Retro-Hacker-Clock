"""Pack a live Immanence gallery canvas or animated GIF/WebP into V2 firmware.

python -m pip install Pillow
python tools/gallery_import.py my_animation.gif

For a fresh random visible canvas from immanencepure.xyz, also install Playwright:
python -m pip install playwright
python -m playwright install chromium
python tools/gallery_import.py --capture

Use --url for a specific artwork page, --selector for a canvas/tile, and --crop
for a monolithic grid. Use several local animations in a single invocation for
a playlist. Rebuild and upload the resulting project to install the selection.
"""

import argparse
import io
import secrets
import struct
import sys
import tempfile
import time
from pathlib import Path
from urllib.parse import urlsplit

from PIL import Image, ImageOps

DEFAULT_URL = "https://immanencepure.xyz/"
DEFAULT_OUTPUT = Path(__file__).resolve().parents[1] / "src" / "media" / "gallery_frames.h"
MAX_PACKED = 2 * 1024 * 1024


def pack_frame(im, crop):
    if crop:
        left, top, width, height = crop
        if left + width > im.width or top + height > im.height:
            raise ValueError("Crop rectangle extends outside the image")
        im = im.crop((left, top, left + width, top + height))
    # Composite alpha onto black before resampling into the panel's aspect ratio.
    rgb = Image.new("RGBA", im.size, "black")
    rgb.alpha_composite(im.convert("RGBA"))
    scaled = ImageOps.contain(rgb.convert("L"), (128, 256), Image.Resampling.LANCZOS)
    mono = scaled.convert("1", dither=Image.Dither.FLOYDSTEINBERG)
    return mono.size, mono.tobytes()


def file_frames(path, options):
    with Image.open(path) as src:
        if getattr(src, "n_frames", 1) < 2:
            raise ValueError(f"{path.name} has only one frame")
        # Respect source timing even when different frames have different delays.
        cursor = 0
        source_end = max(1, src.info.get("duration", 100))
        for sample in range(options.frames):
            target = sample * (1000.0 / options.fps)
            while target >= source_end and cursor + 1 < src.n_frames:
                cursor += 1
                src.seek(cursor)
                source_end += max(1, src.info.get("duration", 100))
            if target >= source_end:
                break
            yield pack_frame(src, options.crop)


def capture_frames(options):
    from playwright.sync_api import sync_playwright

    if urlsplit(options.url).hostname not in {"immanencepure.xyz", "www.immanencepure.xyz"}:
        raise ValueError("--url must be an artwork page on immanencepure.xyz")
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch()
        try:
            page = browser.new_page(viewport={"width": 960, "height": 720})
            page.goto(options.url, wait_until="domcontentloaded", timeout=25000)
            # Canvas-based galleries can install their pieces after the document,
            # including within frames. Select from currently visible elements.
            deadline = time.monotonic() + 15
            choices = []
            while not choices and time.monotonic() < deadline:
                for frame in page.frames:
                    for el in frame.locator(options.selector).all():
                        box = el.bounding_box(timeout=1000)
                        if box and box["width"] >= 32 and box["height"] >= 32 and (
                            box["x"] < 960 and box["y"] < 720 and
                            box["x"] + box["width"] > 0 and box["y"] + box["height"] > 0
                        ):
                            choices.append(el)
                if not choices:
                    page.wait_for_timeout(250)
            if not choices:
                raise ValueError("No visible artwork matched --selector on the requested page")
            artwork = secrets.choice(choices)
            print(f"Capturing a random visible artwork from {len(choices)} match(es).")
            start = time.monotonic()
            for sample in range(options.frames):
                time.sleep(max(0, start + sample / options.fps - time.monotonic()))
                with Image.open(io.BytesIO(artwork.screenshot(timeout=6000))) as shot:
                    yield pack_frame(shot, options.crop)
        finally:
            browser.close()


def unpack_clip(frames):
    pieces = []
    size = None
    for dims, data in frames:
        if size and size != dims:
            raise ValueError("Source frame geometry changed during capture")
        size = dims
        pieces.append(data)
    if len(pieces) < 2 or all(piece == pieces[0] for piece in pieces):
        raise ValueError("The selection produced no movement; select a different artwork or capture longer")
    return (*size, len(pieces), b"".join(pieces))


def write_header(path, clips, fps):
    path.parent.mkdir(parents=True, exist_ok=True)
    # One replace after the entire collection validates. A failed capture preserves the previous gallery.
    with tempfile.NamedTemporaryFile("w", encoding="ascii", newline="\n", dir=path.parent,
                                     prefix=".gallery-", suffix=".tmp", delete=False) as output:
        temp = Path(output.name)
        try:
            output.write("#pragma once\n#include <stdint.h>\nnamespace gallery_media {\n")
            output.write("struct Clip { uint16_t width, height, frames, periodMs; const uint8_t* data; };\n")
            for i, (_, _, _, data) in enumerate(clips):
                output.write(f"static constexpr uint8_t data{i}[] = {{\n")
                for start in range(0, len(data), 32):
                    output.write(",".join(f"0x{x:02x}" for x in data[start:start+32]) + ",\n")
                output.write("};\n")
            output.write("static constexpr Clip clips[] = {\n")
            for i, (w, h, n, _) in enumerate(clips):
                output.write(f"    {{{w}, {h}, {n}, {round(1000/fps)}, data{i}}},\n")
            output.write("};\nstatic constexpr unsigned count = sizeof(clips)/sizeof(clips[0]);\n}\n")
            output.close()
            temp.replace(path)
        finally:
            temp.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", type=Path, help="animated GIF, PNG or WebP")
    parser.add_argument("--capture", action="store_true", help="capture a live gallery canvas")
    parser.add_argument("--url", default=DEFAULT_URL)
    parser.add_argument("--selector", default="canvas", help="CSS selector for the artwork")
    parser.add_argument("--crop", type=int, nargs=4, metavar=("X", "Y", "W", "H"))
    parser.add_argument("--fps", type=int, default=8)
    parser.add_argument("--frames", type=int, default=64, help="maximum output frames per clip")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="firmware .h playlist or one .vfd API clip")
    options = parser.parse_args()
    if not options.capture and not options.files:
        parser.error("choose --capture or supply animation files")
    if not (1 <= options.fps <= 20 and 2 <= options.frames <= 240):
        parser.error("choose 1..20 fps and 2..240 frames")
    if options.crop and (min(options.crop[:2]) < 0 or min(options.crop[2:]) < 1):
        parser.error("invalid crop rectangle")
    ext = options.output.suffix.lower()
    if ext not in {".h", ".vfd"}:
        parser.error("--output must be a C++ header (.h) or one API clip (.vfd)")
    if ext == ".vfd" and len(options.files) + int(options.capture) != 1:
        parser.error("one .vfd contains exactly one animation")
    try:
        sources = [file_frames(path, options) for path in options.files]
        if options.capture:
            sources.append(capture_frames(options))
        clips = []
        size = 0
        for frames in sources:
            clip = unpack_clip(frames)
            size += len(clip[3])
            if size > MAX_PACKED:
                raise ValueError("Playlist exceeds 2 MiB; reduce --frames, --fps, or the number of clips")
            clips.append(clip)
        if ext == ".h":
            write_header(options.output, clips, options.fps)
        else:
            w, h, n, pixels = clips[0]
            header = struct.pack("<4sHHHHI", b"VFD2", w, h, n, round(1000/options.fps), len(pixels))
            options.output.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile("wb", delete=False, dir=options.output.parent) as tmp:
                temp = Path(tmp.name)
                try:
                    tmp.write(header + pixels)
                    tmp.close()
                    temp.replace(options.output)
                finally:
                    temp.unlink(missing_ok=True)
        print(f"Installed {len(clips)} clip(s), {size:,} packed bytes at {options.output}")
    except Exception as error:
        sys.exit(f"Gallery import failed: {error}")


if __name__ == "__main__":
    main()
