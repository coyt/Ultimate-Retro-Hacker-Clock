"""Run real feed parsers against offline fixtures using C++17 and libcjson-dev."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src"


def stage(folder):
    feeds = (SRC / "feeds.cpp").read_text(encoding="utf-8")
    content = (SRC / "content.cpp").read_text(encoding="utf-8")
    # Inject a fixture transport before the production provider/parser code.
    provider = feeds[feeds.index("String encode("):feeds.index("void feedWorker(")]
    wrapping = content[content.index("int wrap("):content.index("void masthead(")]
    (folder / "provider.inc").write_text(provider + wrapping, encoding="utf-8")
    # Use the same row-to-cache mapping that runs on the panel. The host test
    # supplies a single-threaded lock and its existing stand-in Arduino String.
    (folder / "Arduino.h").write_text("", encoding="utf-8")
    slots = feeds[feeds.index("constexpr int cryptoBegin"):feeds.index("constexpr time_t validEpoch")]
    jobs = feeds[feeds.index("struct Job {"):feeds.index("portMUX_TYPE lock")]
    cache = feeds[feeds.index("Job jobs["):feeds.index("TaskHandle_t worker")]
    rows = feeds[feeds.index("void setJob("):feeds.index("void feeds::configure(")]
    lookup = feeds[feeds.index("bool feeds::quote("):feeds.index("void feeds::weather(")]
    (folder / "assignments.inc").write_text("namespace {\n" + slots + jobs + cache + rows + lookup, encoding="utf-8")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as scratch:
        folder = Path(scratch)
        stage(folder)
        flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", "libcjson"], text=True))
        executable = folder / ("feed-test.exe" if os.name == "nt" else "feed-test")
        subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17", "-UNDEBUG",
                        "-I", str(folder), "-I", str(SRC), str(HERE / "fixture.cpp"),
                        *flags, "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
