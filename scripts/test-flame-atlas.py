"""Exercise the flame packer without a renderer or a copy of the game data."""

import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path


GENERATOR = Path(__file__).with_name("generate-flame-atlas.py")


class FlameAtlasTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.source = Path(folder.name) / "frames.pk3"
        self.output = Path(folder.name) / "flame" / "atlas.tga"

    def write_frames(self, fault=None):
        with zipfile.ZipFile(self.source, "w", compression=zipfile.ZIP_DEFLATED) as pack:
            for index in range(23):
                # Alternating BGR and opaque BGRA inputs. Vary blue by frame and
                # green by scanline to catch both swapped cells and vertical flips.
                alpha = b"\xff" if index % 2 == 0 else b""
                header = struct.pack("<BBB9xHHBB", 0, 0, 2, 128, 128, 24 + 8 * len(alpha), 8 * len(alpha))
                pixels = b"".join((bytes((index + 2, y, 42)) + alpha) * 128 for y in range(128))
                if index == 22:
                    if fault == "missing":
                        continue
                    if fault == "short":
                        pixels = pixels[:-1]
                    if fault == "transparent":
                        pixels = pixels[:-1] + b"\x00"
                pack.writestr(f"gfx/flame/flame{index + 2:02}.tga", header + pixels)

    def generate(self, *args):
        return subprocess.run(
            [sys.executable, GENERATOR, "--source", self.source, "--output", self.output, *args],
            capture_output=True, check=True, text=True,
        ).stdout

    def test_cells_and_incremental_build(self):
        self.write_frames()
        self.generate("--staged")
        stamp = self.output.stat().st_mtime_ns
        sheet = self.output.read_bytes()
        self.assertEqual(len(sheet), 18 + 1024 * 512 * 3)
        self.assertEqual(struct.unpack_from("<HHBB", sheet, 12), (1024, 512, 24, 0))
        for index in range(32):
            row, col = divmod(index, 8)
            for y in range(128):
                start = 18 + ((384 - 128 * row + y) * 1024 + 128 * col) * 3
                pixel = bytes((index + 2, y, 42)) if index < 23 else bytes(3)
                self.assertEqual(sheet[start:start + 384], pixel * 128)
        self.generate("--staged")
        self.assertEqual(self.output.stat().st_mtime_ns, stamp)

    def test_reject_incomplete_or_transparent_sequence(self):
        for fault in ("missing", "short", "transparent"):
            with self.subTest(fault=fault):
                self.write_frames(fault)
                self.assertIn("Flame atlas skipped", self.generate())
                self.assertFalse(self.output.exists())

    def test_cleanup_is_limited_to_staged_sheets(self):
        self.write_frames()
        self.generate()
        old = self.output.read_bytes()
        self.source.write_bytes(b"bad archive")
        self.generate()
        self.assertEqual(self.output.read_bytes(), old)
        self.generate("--staged")
        self.assertFalse(self.output.exists())
        self.output.write_bytes(b"different file")
        self.generate("--staged")
        self.assertEqual(self.output.read_bytes(), b"different file")


if __name__ == "__main__":
    unittest.main()
