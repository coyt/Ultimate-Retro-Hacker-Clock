"""Run the six-panel protocol suite on a host with C++17 and libcjson-dev.

On Debian/Ubuntu install g++, pkg-config and libcjson-dev, then run this file
with Python 3. The test uses local simulation only; it cannot contact a panel.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src"


def stage(build):
    # The two source files share the real JSON codec. Only the microcontroller
    # APIs, network, clock and flash need host doubles.
    for header in ("Arduino.h", "esp_err.h", "nvs.h"):
        (build / header).write_text('#include "device_stubs.h"\n')
    source = (SRC / "cluster.cpp").read_text(encoding="utf-8")
    # Standard and embedded includes are supplied by the test translation unit.
    core = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
    (build / "transport.inc").write_text(core)
    # Direct using declarations keep the simulated socket/time API separate
    # from any POSIX declarations indirectly included by the host C++ library.
    hardware = ("in_addr_t in_addr sockaddr sockaddr_in socklen_t AF_INET SOCK_DGRAM IPPROTO_UDP "
                "INADDR_ANY F_SETFL O_NONBLOCK htons inet_pton socket fcntl bind close sendto "
                "recvfrom timeval gettimeofday settimeofday millis esp_random").split()
    imports = " ".join("using hardware::" + symbol + ";" for symbol in hardware)
    instances = []
    entries = []
    for i in range(6):
        name = f"panel{i}"
        instances.append(f"namespace {name} {{ using ::cluster::Scene; using ::cluster::GroupCueLeadMs; {imports} bool masterOnline(); }}\n"
                         f"#define cluster {name}\n"
                         '#include "transport.inc"\n#undef cluster\n')
        names = ("configure", "tick", "slaveScene", "masterOnline", "peerOnline", "peerSynced")
        entries.append("{" + ", ".join(f"{name}::{fn}" for fn in names) + "}")
    (build / "panels.inc").write_text("\n".join(instances) +
        "\nconst PanelApi api[] = {\n" + ",\n".join(entries) + "\n};\n")


def main():
    with tempfile.TemporaryDirectory() as folder:
        build = Path(folder)
        stage(build)
        cflags = shlex.split(subprocess.check_output(
            ["pkg-config", "--cflags", "libcjson"], text=True))
        libs = shlex.split(subprocess.check_output(
            ["pkg-config", "--libs", "libcjson"], text=True))
        exe = build / ("cluster_test.exe" if os.name == "nt" else "cluster_test")
        subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17", "-O1",
                        "-UNDEBUG", "-I", str(build), "-I", str(HERE), "-I", str(SRC),
                        *cflags, str(HERE / "suite.cpp"), str(SRC / "settings.cpp"),
                        *libs, "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
