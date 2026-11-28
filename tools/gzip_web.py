#!/usr/bin/env python3
"""Compress web/index.html so the firmware can embed the gzipped console page.

The page is served straight out of flash with ``Content-Encoding: gzip``; the
browser inflates it. That matters on the 4 MB ESP32-C3 board, where the page
plus two OTA slots and the wear-levelled spool partition have to share flash:
the uncompressed page costs ~96 KB, the gzip copy ~20 KB.

The output is byte-for-byte reproducible (fixed deflate level, no timestamp, no
file name) so that firmware images stay reproducible, which the release tooling
relies on.
"""
from __future__ import annotations

import gzip
import sys
from pathlib import Path


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print(f"usage: {argv[0]} <index.html> <out.gz>", file=sys.stderr)
        return 2
    src = Path(argv[1])
    dst = Path(argv[2])
    raw = src.read_bytes()
    if not raw:
        print(f"error: {src} is empty", file=sys.stderr)
        return 1
    packed = gzip.compress(raw, compresslevel=9, mtime=0)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(packed)
    print(f"{src} -> {dst}: {len(raw)} -> {len(packed)} bytes "
          f"({100 * len(packed) / len(raw):.1f}%)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
