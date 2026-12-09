"""Capture live gallery doodles in Chromium and serve rotating monochrome clips to VFDs.

    python -m pip install Pillow
    npm install --prefix tools
    python tools/gallery_bridge.py --bind 0.0.0.0 --port 8787

Installed Chrome or Edge is supported. To install Playwright's Chromium instead:
    npx --prefix tools playwright install chromium

Set Gallery source on the clock to http://YOUR-PC-LAN-IP:8787. Read capture
status at /v1/status. Only CLI options choose capture URLs or browser selectors.
"""
import argparse
from collections import OrderedDict
from contextlib import suppress
from hashlib import sha256
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tempfile
import threading
import time
from urllib.parse import parse_qs, urlsplit

from PIL import Image
from gallery_import import DEFAULT_URL, MAX_PACKED, pack_frame

HEADER = struct.Struct("<4sHHHHI")
HERE = Path(__file__).resolve().parent


def check_clip(blob):
    if len(blob) < HEADER.size:
        raise ValueError("truncated clip header")
    magic, w, h, frames, period, size = HEADER.unpack_from(blob)
    if not (magic == b"VFD2" and 1 <= w <= 128 and 1 <= h <= 256
            and 2 <= frames <= 240 and 33 <= period <= 2000
            and 0 < size <= MAX_PACKED and size == ((w + 7) // 8) * h * frames
            and len(blob) == HEADER.size + size):
        raise ValueError("invalid clip dimensions, period or payload")


class ClipPool:
    def __init__(self, directory, capacity):
        self.directory = directory
        self.capacity = capacity
        self.lock = threading.Lock()
        self.cache = {}
        self.recent_seeds = OrderedDict()
        self.last_error = ""
        self.last_attempt = None
        self.source = ""
        directory.mkdir(parents=True, exist_ok=True)
        for slot in range(capacity):
            path = self.path(slot)
            try:
                if path.stat().st_size > MAX_PACKED + HEADER.size:
                    continue
                clip = path.read_bytes()
                check_clip(clip)
                self.cache[slot] = (path.stat().st_mtime, clip)
            except (OSError, ValueError):
                continue

    def path(self, slot):
        return self.directory / f"clip-{slot:02d}.vfd2"

    def put(self, clip, source):
        check_clip(clip)
        with self.lock:
            for _, previous in self.cache.values():
                if previous == clip:
                    self.source, self.last_error = source, ""
                    return
            free = set(range(self.capacity)).difference(self.cache)
            slot = min(free) if free else min(self.cache, key=lambda i: self.cache[i][0])
            path = self.path(slot)
            with tempfile.NamedTemporaryFile(dir=self.directory, delete=False, suffix=".part") as f:
                temp = Path(f.name)
                try:
                    f.write(clip)
                except BaseException:
                    f.close()
                    temp.unlink(missing_ok=True)
                    raise
            try:
                os.replace(temp, path)
            finally:
                temp.unlink(missing_ok=True)
            self.cache[slot] = (time.time(), clip)
            self.source, self.last_error = source, ""

    def get(self, seed):
        with self.lock:
            if not self.cache:
                return None
            # Repeated retries pick the same live slot until its cached clip is refreshed.
            slot = self.recent_seeds.get(seed)
            if slot not in self.cache:
                fingerprint = int.from_bytes(sha256(str(seed).encode()).digest()[:4], "little")
                slot = sorted(self.cache)[fingerprint % len(self.cache)]
            self.recent_seeds[seed] = slot
            self.recent_seeds.move_to_end(seed)
            if len(self.recent_seeds) > 128:
                self.recent_seeds.popitem(last=False)
            return self.cache[slot][1]

    def status(self):
        with self.lock:
            newest = max((ts for ts, _ in self.cache.values()), default=None)
            return {"clips": len(self.cache), "capacity": self.capacity, "lastSource": self.source,
                    "ageSeconds": None if newest is None else max(0, int(time.time()-newest)),
                    "lastAttemptUnix": self.last_attempt, "lastError": self.last_error}


def detect_spans(grayscale, axis):
    # Repeated dark/light gutters form near-uniform lines across a tiled canvas.
    # Reject uneven runs so sparse strokes inside a single artwork stay together.
    image = grayscale if axis == 0 else grayscale.transpose(Image.Transpose.TRANSPOSE)
    size, height = image.size
    spans, start = [], None
    for x in range(size + 1):
        active = False
        if x < size:
            lo, hi = image.crop((x, 0, x+1, height)).getextrema()
            active = hi - lo >= 18
        if active and start is None:
            start = x
        if not active and start is not None:
            if x-start >= max(12, size//18):
                spans.append((start/size, x/size))
            start = None
    widths = [b-a for a, b in spans]
    if len(spans) < 2 or len(spans) > 12 or max(widths)/min(widths) > 1.4 or sum(widths) < .62:
        return [(0, 1)]
    return spans


def tile_crop(image, grid, choices):
    if grid:
        cols, rows = grid
        x, y = random.randrange(cols), random.randrange(rows)
        xs, ys = (x/cols, (x+1)/cols), (y/rows, (y+1)/rows)
    elif choices == 1:
        thumb = image.convert("L")
        thumb.thumbnail((256, 256))
        xs, ys = random.choice(detect_spans(thumb, 0)), random.choice(detect_spans(thumb, 1))
    else:
        return None
    x0, x1 = [round(f*image.width) for f in xs]
    y0, y1 = [round(f*image.height) for f in ys]
    return x0, y0, x1-x0, y1-y0


class CaptureWorker:
    def __init__(self, options):
        self.options = options
        self.process = None

    def close(self):
        proc = self.process
        if proc is not None and proc.poll() is None:
            with suppress(OSError):
                proc.stdin.close()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()

    def capture(self, url):
        args = self.options
        if self.process is None or self.process.poll() is not None:
            self.process = subprocess.Popen(
                [args.node, str(HERE / "gallery_capture.cjs")], stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, text=True, encoding="utf-8")
        proc = self.process
        with tempfile.TemporaryDirectory(prefix="vfd-gallery-") as folder:
            request = {"url": url, "directory": folder, "selector": args.selector or "canvas",
                       "explicitSelector": args.selector is not None, "grid": args.grid, "hide": args.hide,
                       "fps": args.fps, "frames": args.frames, "chrome": args.chrome}
            watchdog = threading.Timer(90 + args.frames/args.fps, proc.kill)
            watchdog.daemon = True
            watchdog.start()
            try:
                proc.stdin.write(json.dumps(request) + "\n")
                proc.stdin.flush()
                line = proc.stdout.readline()
            finally:
                watchdog.cancel()
            if not line:
                raise RuntimeError("Capture worker stopped. Check Node, Playwright and Chromium.")
            result = json.loads(line)
            if result.get("error"):
                raise RuntimeError(result["error"])
            first = Path(folder) / "0.png"
            with Image.open(first) as im:
                crop = None if result.get("singlePiece") else tile_crop(im, args.grid, result["count"])
            packed = []
            size = None
            for i in range(args.frames):
                with Image.open(Path(folder) / f"{i}.png") as im:
                    current, frame = pack_frame(im, crop)
                if size and current != size:
                    raise ValueError("Artwork dimensions changed during capture")
                size = current
                packed.append(frame)
            if len(set(packed)) < 2:
                raise ValueError("Captured tile was static. Retrying with another selection.")
            body = b"".join(packed)
            return HEADER.pack(b"VFD2", *size, len(packed), result["period"], len(body)) + body, result["page"]


def capture_loop(options, pool, stop, worker):
    delay = 0
    failures = 0
    while not stop.wait(delay):
        with pool.lock:
            pool.last_attempt = int(time.time())
        try:
            blob, page = worker.capture(random.choice(options.page))
            pool.put(blob, page)
            failures = 0
            print("Captured", page, flush=True)
            delay = options.refresh if pool.status()["clips"] >= options.pool else 1
        except Exception as e:
            if stop.is_set():
                return
            with pool.lock:
                pool.last_error = str(e)
            print("Capture pending:", e, flush=True)
            failures = min(5, failures+1)
            delay = min(options.refresh, 2**failures)


def handler(pool):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            url = urlsplit(self.path)
            if url.path in ("/", "/v1/status"):
                return self.reply(200, "application/json", json.dumps(pool.status()).encode())
            if url.path != "/v1/clip":
                return self.reply(404, "text/plain", b"Unknown endpoint")
            params = parse_qs(url.query, keep_blank_values=True)
            seeds = params.get("seed", [])
            if (set(params) != {"seed"} or len(seeds) != 1 or not seeds[0].isascii()
                    or not seeds[0].isdigit() or len(seeds[0]) > 10 or int(seeds[0]) > 0xffffffff):
                return self.reply(400, "text/plain", b"Expected one unsigned 32-bit seed")
            blob = pool.get(int(seeds[0]))
            if blob is None:
                return self.reply(503, "text/plain", b"Gallery warming; see /v1/status")
            self.reply(200, "application/octet-stream", blob)

        def reply(self, code, mime, body):
            self.send_response(code)
            self.send_header("Content-Type", mime)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            if code == 503:
                self.send_header("Retry-After", "15")
            self.end_headers()
            with suppress(BrokenPipeError, ConnectionResetError):
                self.wfile.write(body)
    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--bind", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8787)
    parser.add_argument("--page", "--url", action="append", help="trusted artwork URL, repeat for several sources")
    parser.add_argument("--selector", help="artwork CSS selector; default opens one Immanence Pure preview, or finds canvases on other sites")
    parser.add_argument("--hide", action="append", default=[], help="extra overlay CSS selector to hide")
    parser.add_argument("--grid", type=int, nargs=2, metavar=("COLUMNS", "ROWS"), help="choose a random cell on a canvas grid")
    parser.add_argument("--chrome", help="path to a Chromium browser executable")
    parser.add_argument("--node", default=shutil.which("node") or "node", help="Node executable")
    parser.add_argument("--cache-dir", type=Path, default=Path(os.getenv("LOCALAPPDATA") or Path.home()/".cache")/"LargeVFD"/"gallery")
    parser.add_argument("--refresh", type=int, default=120, help="seconds between new clips after warmup")
    parser.add_argument("--pool", type=int, default=6)
    parser.add_argument("--frames", type=int, default=48)
    parser.add_argument("--fps", type=int, default=8)
    args = parser.parse_args()
    args.page = args.page or [DEFAULT_URL]
    if not all(urlsplit(u).scheme in ("http", "https") and urlsplit(u).hostname for u in args.page):
        parser.error("--page requires HTTP or HTTPS artwork URLs")
    if not (1 <= args.port <= 65535 and 1 <= args.pool <= 16 and 1 <= args.refresh <= 86400
            and 2 <= args.frames <= 240 and 1 <= args.fps <= 24 and (not args.grid or all(1 <= v <= 32 for v in args.grid))):
        parser.error("Invalid port, pool (1..16), refresh (1..86400), frames (2..240), fps (1..24), or grid (1..32)")
    pool = ClipPool(args.cache_dir, args.pool)
    stop = threading.Event()
    worker = CaptureWorker(args)
    with ThreadingHTTPServer((args.bind, args.port), handler(pool)) as server:
        print(f"Gallery bridge listening on {args.bind}:{args.port}, {pool.status()['clips']} cached clips", flush=True)
        thread = threading.Thread(target=capture_loop, args=(args, pool, stop, worker), daemon=True)
        thread.start()
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stop.set()
            worker.close()


if __name__ == "__main__":
    main()
