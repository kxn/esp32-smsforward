"""Assemble the USB flashing bundle for one ESP-IDF build.

The release page offers two files per board: a ``.smsfw`` for the web updater
and a ``.zip`` for a first install over USB.  The zip carries the images the
build produced, the ``flash_args`` file that lists their offsets, and the
``.smsfw`` next to them so one download covers both paths.

The bundle is target aware for the same reason the packer is: the file name and
the archive contents name the board, so an S3 archive can never be mistaken for
a C3 one.  ``flash_args`` refers to ``bootloader/`` and ``partition_table/``
paths inside the build directory; inside the archive those images sit flat, so
the copied ``flash_args`` is rewritten to match.
"""

import argparse
import io
import json
from pathlib import Path
import re
import zipfile

import pack_update


TARGETS = {
    "esp32s3": {
        "archive": "esp32-smsforward-s3-ml307a.zip",
        "update": "esp32-smsforward-s3-ml307a.smsfw",
    },
    "esp32c3": {
        "archive": "esp32-smsforward-c3-ml307a.zip",
        "update": "esp32-smsforward-c3-ml307a.smsfw",
    },
}

# Images are small; refuse anything that suggests the wrong build directory was
# pointed at, which is the mistake this tool exists to prevent.
MAX_IMAGE_BYTES = 8 * 1024 * 1024

# A fixed timestamp keeps the archive reproducible: the same build inputs give a
# byte-identical zip, which makes "did the release change?" answerable.
ZIP_TIMESTAMP = (1980, 1, 1, 0, 0, 0)


def read_flash_args(build: Path) -> tuple[str, list[tuple[str, Path]]]:
    """Return the option line and the (offset, image) pairs of a build."""
    lines = [line.strip() for line in (build / "flash_args").read_text().splitlines() if line.strip()]
    if len(lines) < 2 or not lines[0].startswith("--"):
        raise ValueError("flash_args does not start with the esptool options line")
    images = []
    for line in lines[1:]:
        parts = line.split()
        if len(parts) != 2 or not re.fullmatch(r"0x[0-9a-fA-F]+", parts[0]):
            raise ValueError(f"flash_args entry is not 'offset path': {line}")
        offset, name = parts
        image = (build / name).resolve()
        if build.resolve() not in image.parents:
            raise ValueError(f"flash_args points outside the build directory: {name}")
        if not image.is_file():
            raise ValueError(f"flash_args lists a missing image: {name}")
        if image.stat().st_size > MAX_IMAGE_BYTES:
            raise ValueError(f"image is unexpectedly large: {name}")
        images.append((offset, image))
    names = [image.name for _, image in images]
    if len(set(names)) != len(names):
        raise ValueError("two flash_args images share a file name and would collide")
    return lines[0], images


def build_archive(build: Path, update: Path) -> tuple[bytes, str]:
    """Return the archive bytes and the file name it should be written as."""
    metadata = json.loads((build.resolve() / "project_description.json").read_text(encoding="utf-8"))
    try:
        spec = TARGETS[metadata["target"]]
    except KeyError:
        raise ValueError(f"Unsupported target: {metadata['target']}") from None
    options, images = read_flash_args(build)
    if not update.is_file():
        raise ValueError(f"missing update package: {update}")

    flash_args = "\n".join([options] + [f"{offset} {image.name}" for offset, image in images]) + "\n"

    # Write the archive into memory so a broken run leaves nothing behind.
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for offset, image in images:
            info = zipfile.ZipInfo(image.name, date_time=ZIP_TIMESTAMP)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, image.read_bytes())
        for name, payload in (("flash_args", flash_args.encode("ascii")),
                              (update.name, update.read_bytes())):
            info = zipfile.ZipInfo(name, date_time=ZIP_TIMESTAMP)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, payload)
    return buffer.getvalue(), spec["archive"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="original ESP-IDF build directory")
    parser.add_argument("output", type=Path, nargs="?",
                        help="output .zip (defaults to the name of the build's target)")
    args = parser.parse_args()
    try:
        metadata = json.loads((args.build.resolve() / "project_description.json")
                              .read_text(encoding="utf-8"))
        spec = TARGETS[metadata["target"]]
        update = args.build / spec["update"]
        if not update.is_file():
            update.write_bytes(pack_update.build_update(args.build))
        archive, default_name = build_archive(args.build, update)
        output = args.output or Path(default_name)
        if output.suffix != ".zip":
            parser.error("output path must end in .zip")
        output.write_bytes(archive)
        output.chmod(0o644)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.error(str(error))
    print(f"{output} ({len(archive)} bytes)")


if __name__ == "__main__":
    main()
