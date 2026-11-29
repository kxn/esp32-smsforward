#!/usr/bin/env python3
"""Flash a build without touching the BOOT button.

Both supported boards expose the chip's native USB-Serial/JTAG port, so esptool
can reset the chip into its ROM downloader over USB and write the image from
there. That matters on the ML307 carrier boards because the BOOT button is hard
to reach once the modem is plugged in.

Examples:
    python tools/flash.py --build                  # build + flash the ESP32-C3
    python tools/flash.py --target esp32s3 --build  # the 8 MB S3 board
    python tools/flash.py -p /dev/ttyACM0           # flash what is already built

The build directory owns the flash layout (flash_args), so this script stays
target agnostic: it just points esptool at the right one.
"""

from __future__ import annotations

import argparse
import glob
import os
import shutil
import subprocess
import sys

FIRMWARE_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "firmware")

# target -> (build directory, sdkconfig); both boards keep their own pair so a
# build of one never overwrites the other.
TARGETS = {
    "esp32c3": ("build-c3", "sdkconfig.c3"),
    "esp32s3": ("build", "sdkconfig"),
}

DEFAULT_PORT = "/dev/ttyACM0"


def _idf_python() -> str | None:
    """The python that owns esptool: the one ESP-IDF's export.sh put on PATH.

    Without export.sh the environment variable is missing, so also accept the
    interpreter ESP-IDF installed under ~/.espressif; that keeps the tool usable
    from a plain shell, which is how it usually gets called."""
    env = os.environ.get("IDF_PYTHON_ENV_PATH")
    if env:
        candidate = os.path.join(env, "bin", "python")
        if os.path.exists(candidate):
            return candidate
    for venv in sorted(glob.glob(os.path.expanduser("~/.espressif/python_env/*/bin/python")),
                       reverse=True):
        if os.path.exists(venv):
            return venv
    return None


def _esptool() -> list[str]:
    """Prefer the module form; the ESP-IDF python environment has it installed."""
    idf_python = _idf_python()
    # Running under a plain system python is the common mistake: esptool lives in
    # the ESP-IDF environment, so borrow it instead of failing with an import error.
    if idf_python and idf_python != sys.executable and not shutil.which("esptool"):
        probe = subprocess.run([idf_python, "-c", "import esptool"],
                               capture_output=True, text=True)
        if probe.returncode == 0:
            return [idf_python, "-m", "esptool"]
    return [sys.executable, "-m", "esptool"]


def _idf_env_problem() -> str | None:
    if not shutil.which("idf.py"):
        return ("idf.py is not on PATH; run '. $IDF_PATH/export.sh' first, or drop "
                "--build and flash an existing build directory")
    return None


def _build(target: str, build_dir: str, sdkconfig: str) -> int:
    problem = _idf_env_problem()
    if problem:
        sys.exit(problem)
    cmd = ["idf.py", "-B", build_dir, "-DIDF_TARGET=" + target,
           "-DSDKCONFIG=" + sdkconfig, "build"]
    print("+", " ".join(cmd))
    return subprocess.call(cmd, cwd=FIRMWARE_DIR)


def _flash(target: str, build_dir: str, port: str, baud: int) -> int:
    workdir = os.path.join(FIRMWARE_DIR, build_dir)
    args_file = os.path.join(workdir, "flash_args")
    if not os.path.isfile(args_file):
        sys.exit(f"{args_file} is missing; build {target} first (--build)")
    # esptool reads the offsets and images from flash_args, which keeps the
    # partition table authoritative for both boards.
    cmd = _esptool() + ["--chip", target, "-p", port, "-b", str(baud),
                        "--before", "default_reset", "--after", "hard_reset",
                        "write_flash", "@flash_args"]
    print("+", " ".join(cmd), f"(cwd {workdir})")
    return subprocess.call(cmd, cwd=workdir)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--target", default="esp32c3", choices=sorted(TARGETS))
    parser.add_argument("-p", "--port", default=DEFAULT_PORT)
    parser.add_argument("-b", "--baud", type=int, default=460800)
    parser.add_argument("--build", action="store_true", help="run idf.py build first")
    args = parser.parse_args(argv)

    build_dir, sdkconfig = TARGETS[args.target]
    if args.build and _build(args.target, build_dir, sdkconfig) != 0:
        return 1
    return _flash(args.target, build_dir, args.port, args.baud)


if __name__ == "__main__":
    raise SystemExit(main())
