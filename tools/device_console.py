#!/usr/bin/env python3
"""Talk to the SMS forwarder's USB-serial console.

The firmware puts its log and its command line on the native USB CDC port
(USB-Serial/JTAG on both supported boards), so the same host tool works for the
ESP32-C3 and the ESP32-S3 carrier.

Examples:
    python tools/device_console.py log --seconds 15
    python tools/device_console.py send "pa"
    python tools/device_console.py send "reboot" --seconds 8
    python tools/device_console.py reset

The console is a line-oriented REPL: commands are terminated with a newline and
the answer is whatever the firmware prints afterwards.
"""

from __future__ import annotations

import argparse
import sys
import time

DEFAULT_PORT = "/dev/ttyACM0"
DEFAULT_BAUD = 115200


def _serial():
    try:
        import serial  # type: ignore
    except ImportError:  # pragma: no cover - host only helper
        sys.exit("pyserial is missing; use the ESP-IDF python environment "
                 "($IDF_PATH/export.sh puts it first in PATH)")
    return serial


def _open(port: str, baud: int):
    serial = _serial()
    ser = serial.Serial(port, baud, timeout=0.1)
    # Keep the control lines idle: asserting them resets the chip, which would
    # restart the firmware right when we want to talk to it.
    ser.dtr = False
    ser.rts = False
    return ser


def _pump(ser, seconds: float, out=sys.stdout) -> None:
    end = time.time() + seconds
    while time.time() < end:
        data = ser.read(4096)
        if data:
            out.write(data.decode("utf-8", "replace"))
            out.flush()


def _pulse_reset(ser, seconds: float = 0.15) -> None:
    """Reset through the CDC control lines (no BOOT button needed)."""
    ser.dtr = False
    ser.rts = True
    time.sleep(seconds)
    ser.rts = False


def cmd_log(args) -> int:
    ser = _open(args.port, args.baud)
    try:
        if args.reset:
            _pulse_reset(ser)
        _pump(ser, args.seconds)
    finally:
        ser.close()
    return 0


def cmd_send(args) -> int:
    ser = _open(args.port, args.baud)
    try:
        # Give a freshly opened port a moment: opening the CDC device alone can
        # look like a line event to the firmware.
        _pump(ser, args.settle)
        ser.reset_input_buffer()
        ser.write((args.line + "\n").encode())
        ser.flush()
        _pump(ser, args.seconds)
    finally:
        ser.close()
    return 0


def cmd_script(args) -> int:
    """Open the port once and run several commands with a gap between them.

    Opening the port resets the chip, so a scripted session is the only way to
    look at a device that has already been running for a while.
    """
    ser = _open(args.port, args.baud)
    try:
        _pump(ser, args.settle)
        for line in args.command:
            sys.stdout.write("\n$ %s\n" % line)
            sys.stdout.flush()
            ser.write((line + "\n").encode())
            ser.flush()
            _pump(ser, args.gap)
        _pump(ser, args.tail)
    finally:
        ser.close()
    return 0


def cmd_reset(args) -> int:
    ser = _open(args.port, args.baud)
    try:
        _pulse_reset(ser)
        _pump(ser, args.seconds)
    finally:
        ser.close()
    return 0


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default=DEFAULT_PORT)
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD)
    sub = parser.add_subparsers(dest="action", required=True)

    p = sub.add_parser("log", help="dump the console output")
    p.add_argument("--seconds", type=float, default=10.0)
    p.add_argument("--reset", action="store_true", help="reset first")
    p.set_defaults(func=cmd_log)

    p = sub.add_parser("send", help="send one console command")
    p.add_argument("line")
    p.add_argument("--seconds", type=float, default=5.0)
    p.add_argument("--settle", type=float, default=1.5)
    p.set_defaults(func=cmd_send)

    p = sub.add_parser("script", help="run several commands in one session")
    p.add_argument("-c", "--command", action="append", required=True)
    p.add_argument("--gap", type=float, default=3.0)
    p.add_argument("--settle", type=float, default=2.0)
    p.add_argument("--tail", type=float, default=1.0)
    p.set_defaults(func=cmd_script)

    p = sub.add_parser("reset", help="reset the device via the CDC lines")
    p.add_argument("--seconds", type=float, default=10.0)
    p.set_defaults(func=cmd_reset)

    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
