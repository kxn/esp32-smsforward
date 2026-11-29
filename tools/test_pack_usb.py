"""Checks for the USB bundle packer, which runs in CI on every release."""
import io
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

import pack_usb


def make_build(root: Path, target: str, images: dict[str, bytes] | None = None) -> Path:
    """Create the minimum a build directory needs for the packer."""
    build = root / "build"
    (build / "bootloader").mkdir(parents=True)
    (build / "partition_table").mkdir(parents=True)
    images = images or {
        "bootloader/bootloader.bin": b"\xE9boot",
        "partition_table/partition-table.bin": b"ptable",
        "newsmsforward.bin": b"\xE9app",
    }
    for name, payload in images.items():
        (build / name).write_bytes(payload)
    sizes = {"esp32s3": "8MB", "esp32c3": "4MB"}
    (build / "flash_args").write_text(
        f"--flash_mode dio --flash_freq 80m --flash_size {sizes[target]}\n"
        + "".join(f"{offset} {name}\n" for offset, name in [
            ("0x0", "bootloader/bootloader.bin"),
            ("0x8000", "partition_table/partition-table.bin"),
            ("0x20000", "newsmsforward.bin"),
        ])
    )
    (build / "project_description.json").write_text(
        json.dumps({"target": target, "project_version": "1.4.0", "project_name": "newsmsforward"})
    )
    update = build / pack_usb.TARGETS[target]["update"]
    update.write_bytes(b"SMSFUPD1" + b"x" * 32)
    return build


class PackUsbTests(unittest.TestCase):
    def test_archive_flattens_images_and_rewrites_flash_args(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = make_build(Path(tmp), "esp32c3")
            archive, name = pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32c3"]["update"])
            self.assertEqual(name, "esp32-smsforward-c3-ml307a.zip")
            with zipfile.ZipFile(io.BytesIO(archive)) as zipped:
                self.assertEqual(
                    set(zipped.namelist()),
                    {"bootloader.bin", "partition-table.bin", "newsmsforward.bin",
                     "esp32-smsforward-c3-ml307a.smsfw", "flash_args"},
                )
                flash_args = zipped.read("flash_args").decode()
                self.assertIn("0x20000 newsmsforward.bin", flash_args)
                self.assertNotIn("bootloader/bootloader.bin", flash_args)
                self.assertIn("--flash_size 4MB", flash_args)
                self.assertEqual(zipped.read("newsmsforward.bin"), b"\xE9app")

    def test_archive_name_follows_the_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = make_build(Path(tmp), "esp32s3")
            _, name = pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32s3"]["update"])
            self.assertEqual(name, "esp32-smsforward-s3-ml307a.zip")

    def test_unknown_target_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = make_build(Path(tmp), "esp32c3")
            spec = json.loads((build / "project_description.json").read_text())
            spec["target"] = "esp32"
            (build / "project_description.json").write_text(json.dumps(spec))
            with self.assertRaises(ValueError):
                pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32c3"]["update"])

    def test_images_outside_the_build_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build = make_build(root, "esp32c3")
            (root / "outside.bin").write_bytes(b"hello")
            (build / "flash_args").write_text(
                "--flash_size 4MB\n0x0 ../outside.bin\n0x8000 partition_table/partition-table.bin\n"
            )
            with self.assertRaises(ValueError):
                pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32c3"]["update"])

    def test_missing_image_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = make_build(Path(tmp), "esp32c3")
            (build / "newsmsforward.bin").unlink()
            with self.assertRaises(ValueError):
                pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32c3"]["update"])

    def test_repeated_file_names_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = make_build(Path(tmp), "esp32c3")
            (build / "dup").mkdir()
            (build / "dup" / "newsmsforward.bin").write_bytes(b"\xE9other")
            (build / "flash_args").write_text(
                "--flash_size 4MB\n0x0 newsmsforward.bin\n0x20000 dup/newsmsforward.bin\n"
            )
            with self.assertRaises(ValueError):
                pack_usb.build_archive(build, build / pack_usb.TARGETS["esp32c3"]["update"])

    def test_cli_writes_a_readable_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build = make_build(root, "esp32c3")
            output = root / "bundle.zip"
            result = subprocess.run(
                [sys.executable, str(Path(pack_usb.__file__)), str(build), str(output)],
                capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(output.stat().st_mode & 0o777, 0o644)
            self.assertIn(str(output), result.stdout)


if __name__ == "__main__":
    unittest.main()
