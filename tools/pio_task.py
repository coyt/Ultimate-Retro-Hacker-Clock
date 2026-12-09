"""Run a VS Code build or upload using a compatible PlatformIO Core."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import venv

PROJECT = Path(__file__).resolve().parents[1]
MIN_VERSION = (6, 1, 19)


def python_in(directory):
    return directory / ("Scripts/python.exe" if os.name == "nt" else "bin/python")


def compatible(command, env):
    try:
        version = subprocess.run([*command, "--version"], env=env, cwd=PROJECT,
                                 capture_output=True, text=True, timeout=20)
    except (OSError, subprocess.TimeoutExpired):
        return False
    match = re.search(r"Core, version\s+(\d+)\.(\d+)\.(\d+)", version.stdout)
    return version.returncode == 0 and match and tuple(map(int, match.groups())) >= MIN_VERSION


def choose_core():
    env = os.environ.copy()
    host_tools = PROJECT / ".pio" / "host-tools"
    managed = Path(env.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "penv"
    for interpreter in (python_in(host_tools), python_in(managed), Path(sys.executable)):
        command = [str(interpreter), "-m", "platformio"]
        if interpreter.is_file() and compatible(command, env):
            return command, env
    cli = shutil.which("pio")
    if cli and compatible([cli], env):
        return [cli], env

    # Some Windows IDE installs retain the current Core while a dependency is
    # available only to system Python. Let system Python supply missing modules.
    packages = managed / "Lib" / "site-packages"
    if os.name == "nt" and (packages / "platformio").is_dir():
        combined = env.copy()
        combined["PYTHONPATH"] = os.pathsep.join(filter(None, (str(packages), env.get("PYTHONPATH"))))
        command = [sys.executable, "-m", "platformio"]
        if compatible(command, combined):
            return command, combined

    print("Installing a compatible PlatformIO Core in this project's .pio/host-tools", flush=True)
    venv.EnvBuilder(with_pip=True).create(host_tools)
    interpreter = str(python_in(host_tools))
    subprocess.run([interpreter, "-m", "pip", "install", "platformio>=6.1.19,<7"], check=True)
    return [interpreter, "-m", "platformio"], env


if __name__ == "__main__":
    command, environment = choose_core()
    sys.exit(subprocess.call([*command, *sys.argv[1:]], cwd=PROJECT, env=environment))
