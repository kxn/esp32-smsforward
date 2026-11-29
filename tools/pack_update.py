"""Pack a compatible ESP-IDF build for manual LAN firmware updates.

The packer is target aware: the board descriptor, the chip id, the flash size
code and the A/B slot layout all differ between the 8 MB ESP32-S3 board and the
4 MB ESP32-C3 board, while the wrapper format and the update rules stay the same.
The build directory names the target, so a build is never packed with the wrong
board metadata.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import tempfile


PROJECT = "newsmsforward"
APP_BIN = f"{PROJECT}.bin"

# One entry per verified board. slot_size and partitions must match the
# partitions*.csv of the build directory.
TARGETS = {
    "esp32s3": {
        "layout": b"dual-ml307a-s3-ab1",
        "variant": b"8mb-octal-psram",
        "chip_id": 9,               # ESP_CHIP_ID_ESP32S3
        "flash_size_code": 3,       # ESP image header code for 8 MB
        "flash_size": "8MB",
        "psram_octal": True,
        "slot_size": 0x1E0000,
        "update_name": "esp32-smsforward-s3-ml307a.smsfw",
        "partitions": {
            "nvs": (1, 2, 0x9000, 0x6000, 0),
            "otadata": (1, 0, 0xF000, 0x2000, 0),
            "phy_init": (1, 1, 0x11000, 0x1000, 0),
            "ota_0": (0, 0x10, 0x20000, 0x1E0000, 0),
            "storage": (1, 0x81, 0x200000, 0x400000, 0),
            "ota_1": (0, 0x11, 0x600000, 0x1E0000, 0),
        },
    },
    "esp32c3": {
        "layout": b"dual-ml307a-c3-ab1",
        "variant": b"4mb-no-psram",
        "chip_id": 5,               # ESP_CHIP_ID_ESP32C3
        "flash_size_code": 2,       # ESP image header code for 4 MB
        "flash_size": "4MB",
        "psram_octal": False,
        "slot_size": 0x1D0000,
        "update_name": "esp32-smsforward-c3-ml307a.smsfw",
        "partitions": {
            "nvs": (1, 2, 0x9000, 0x6000, 0),
            "otadata": (1, 0, 0xF000, 0x2000, 0),
            "phy_init": (1, 1, 0x11000, 0x1000, 0),
            "ota_0": (0, 0x10, 0x20000, 0x1D0000, 0),
            "storage": (1, 0x81, 0x1F0000, 0x40000, 0),
            "ota_1": (0, 0x11, 0x230000, 0x1D0000, 0),
        },
    },
}

WRAPPER = struct.Struct("<8s32sI32s4x")
# ESP image header, first segment header, then the 256-byte ESP app descriptor.
APP_DESCRIPTOR_OFFSET = 24 + 8
BOARD_DESCRIPTOR_OFFSET = APP_DESCRIPTOR_OFFSET + 256

PARTITION_ENTRY = struct.Struct("<HBBII16sI")


def target_for_layout(layout):
    for name, spec in TARGETS.items():
        if spec["layout"] == layout:
            return name, spec
    raise ValueError(f"Unknown board layout {layout!r}")


def check_partition_table(table, expected_partitions):
    entries = {}
    if len(table) != 0xC00:
        raise ValueError("Expected a complete ESP-IDF partition table binary")
    for offset in range(0, len(table), PARTITION_ENTRY.size):
        entry = table[offset:offset + PARTITION_ENTRY.size]
        if entry[:16] == b"\xeb\xeb" + b"\xff" * 14:
            expected = hashlib.md5(table[:offset], usedforsecurity=False).digest()
            if entry[16:] != expected or any(byte != 0xFF for byte in table[offset + 32:]):
                raise ValueError("Partition table checksum or padding failed verification")
            if entries != expected_partitions:
                raise ValueError("Partition table does not match the dual ML307A A/B layout")
            return
        magic, kind, subtype, address, size, label, flags = PARTITION_ENTRY.unpack(entry)
        if magic != 0x50AA:
            break
        name = label.split(b"\0", 1)[0].decode("ascii")
        if name in entries:
            raise ValueError(f"Duplicate partition {name}")
        entries[name] = (kind, subtype, address, size, flags)
    raise ValueError("Partition table lacks a valid MD5 record")


def build_update(build):
    build = build.resolve()
    metadata = json.loads((build / "project_description.json").read_text(encoding="utf-8"))
    if (
        metadata["project_name"] != PROJECT
        or metadata["target"] not in TARGETS
        or metadata["app_bin"] != APP_BIN
        or Path(metadata["build_dir"]).resolve() != build
    ):
        raise ValueError(f"Expected the original {PROJECT} build directory")
    target = metadata["target"]
    spec = TARGETS[target]
    board_descriptor = struct.pack("<8s32s32s", b"SMSFBRD1", spec["layout"], spec["variant"])
    version = metadata["project_version"]
    if (
        not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version)
        or tuple(map(int, version.split("."))) < (1, 3, 0)
    ):
        raise ValueError("Expected a release version of 1.3.0 or later")

    config = json.loads((build / "config/sdkconfig.json").read_text(encoding="utf-8"))
    if config["ESPTOOLPY_FLASHSIZE"] != spec["flash_size"]:
        raise ValueError(f"Expected a {spec['flash_size']} Flash build configuration")
    if config.get("SPIRAM_MODE_OCT", False) is not spec["psram_octal"]:
        raise ValueError("Expected the documented PSRAM configuration for this target")
    if config["PARTITION_TABLE_OFFSET"] != 0x8000 or config["BOOTLOADER_APP_ROLLBACK_ENABLE"] is not True:
        raise ValueError("Expected the dual ML307A partition table offset and bootloader rollback")
    check_partition_table((build / "partition_table/partition-table.bin").read_bytes(),
                          spec["partitions"])

    app = (build / APP_BIN).read_bytes()
    board_end = BOARD_DESCRIPTOR_OFFSET + len(board_descriptor)
    if (
        not board_end + 32 <= len(app) <= spec["slot_size"]
        or app[0] != 0xE9
        or app[3] >> 4 != spec["flash_size_code"]
        or struct.unpack_from("<H", app, 12)[0] != spec["chip_id"]
        or app[23] != 1  # ESP image has an appended SHA-256 digest.
        or struct.unpack_from("<I", app, 28)[0] < board_end - APP_DESCRIPTOR_OFFSET
        or app[APP_DESCRIPTOR_OFFSET:APP_DESCRIPTOR_OFFSET + 4] != b"\x32\x54\xcd\xab"
        or app[48:80].split(b"\0", 1)[0] != version.encode("ascii")
        or app[80:112].split(b"\0", 1)[0] != PROJECT.encode("ascii")
        or app[BOARD_DESCRIPTOR_OFFSET:board_end] != board_descriptor
        or hashlib.sha256(app[:-32]).digest() != app[-32:]
    ):
        raise ValueError("Application image has an incompatible board, version, size, or digest")

    return WRAPPER.pack(b"SMSFUPD1", spec["layout"], len(app), hashlib.sha256(app).digest()) + app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="original ESP-IDF build directory")
    parser.add_argument("output", type=Path, nargs="?",
                        help="output .smsfw (defaults to the name of the build's target)")
    args = parser.parse_args()
    try:
        update = build_update(args.build)
        metadata = json.loads((args.build.resolve() / "project_description.json")
                              .read_text(encoding="utf-8"))
        output = args.output or Path(TARGETS[metadata["target"]]["update_name"])
        if output.suffix != ".smsfw":
            parser.error("output path must end in .smsfw")
        temp_path = None
        try:
            with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as partial:
                temp_path = Path(partial.name)
                partial.write(update)
            temp_path.replace(output)
            # A named temporary file is created 0600; the package is a release
            # artefact that another user (or the upload step in CI) must read.
            output.chmod(0o644)
        finally:
            if temp_path is not None:
                temp_path.unlink(missing_ok=True)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.error(str(error))
    print(f"{output} ({len(update)} bytes)")


if __name__ == "__main__":
    main()
