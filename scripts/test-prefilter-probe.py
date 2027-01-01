"""Small synthetic checks for the GL2 probe baker. Run with Python and NumPy."""

from pathlib import Path
import runpy
import struct
import tempfile
import unittest

import numpy as np


PROBE = runpy.run_path(str(Path(__file__).with_name("prefilter-probe.py")))


class ProbeTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.source = Path(temp.name) / "source.npy"
        self.output = Path(temp.name) / "000.dds"

    def bake(self, cube, **options):
        np.save(self.source, cube)
        PROBE["prefilter"](self.source, self.output, samples=128, **options)
        data = self.output.read_bytes()
        size = cube.shape[1]
        self.assertEqual(data[:4], b"DDS ")
        self.assertEqual(struct.unpack_from("<7I", data, 4),
                         (124, 0x2100F, size, size, size * 8, 0, size.bit_length()))
        self.assertEqual(struct.unpack_from("<II4s", data, 76), (32, 4, b"DX10"))
        self.assertEqual(struct.unpack_from("<2I", data, 108), (0x401008, 0xFE00))
        self.assertEqual(struct.unpack_from("<5I", data, 128), (10, 3, 4, 1, 0))
        offset = 148
        levels = [[] for _ in range(size.bit_length())]
        for _ in range(6):
            for level, faces in enumerate(levels):
                n = size >> level
                rgba = np.frombuffer(data, "<f2", 4 * n * n, offset).reshape(n, n, 4)
                self.assertTrue(np.all(rgba[..., 3] == 1))
                faces.append(rgba[..., :3].astype(np.float32))
                offset += rgba.nbytes
        self.assertEqual(offset, len(data))
        return [np.stack(faces) for faces in levels]

    def test_constant_linear_radiance_and_layout(self):
        cube = np.full((6, 8, 8, 4), (0.25, 3.5, 48, 0.125), np.float32)
        for level in self.bake(cube):
            self.assertTrue(np.all(level == [0.25, 3.5, 48]))

    def test_direction_and_roughness(self):
        cube = np.zeros((6, 16, 16, 3), np.float32)
        cube[0, 6:10, 6:10, 0] = 16
        levels = self.bake(cube)
        np.testing.assert_array_equal(levels[0], cube)
        self.assertGreater(levels[1][0].max(), levels[2][0].max())
        self.assertGreater(levels[2][0].max(), levels[-1][0].max())
        self.assertGreater(levels[2][2:].max(), levels[1][2:].max())
        # At roughness 1 the GGX kernel becomes cosine weighted. The light
        # covers about 0.235 sr at +X, so the 1x1 texel is near 16*0.23/pi.
        self.assertAlmostEqual(float(levels[-1][0, 0, 0, 0]), 1.17, delta=0.16)
        self.assertLess(float(levels[-1][1].max()), 0.01)
        self.assertTrue(all(not np.any(level[..., 1:]) for level in levels))

    def test_world_to_lookup_directions(self):
        cube = np.arange(6 * 4 * 4 * 3, dtype=np.float32).reshape(6, 4, 4, 3)
        base = self.bake(cube, world=True)[0]
        # World-space view, left and up of R_RenderCubemapSide.
        for face, opposite in enumerate((1, 0, 3, 2, 5, 4)):
            expected = cube[opposite, :, ::-1] if face in (2, 3) else cube[opposite, ::-1]
            np.testing.assert_array_equal(base[face], expected)

    def test_face_edges_and_corners(self):
        # R, G and B encode GL lookup X, Y and Z. Check all rotated borders.
        y, x = np.mgrid[-15:16:2, -15:16:2] / 16
        one = np.ones_like(x)
        dirs = np.array([(one, -y, -x), (-one, -y, x), (x, one, y),
                         (x, -one, -y), (x, -y, one), (-x, -y, -one)]).transpose(0, 2, 3, 1)
        cube = 1 + dirs / np.linalg.norm(dirs, axis=-1, keepdims=True)
        padded = PROBE["padded_cube"](cube)
        for axis in range(3):
            for a in (-1, 1):
                for b in (-1, 1):
                    for c in (-1, -0.5, 0.25, 1):
                        edge = np.roll([a, b, c], axis)
                        expected = 1 + edge / np.linalg.norm(edge)
                        sampled = PROBE["sample"](padded, edge)
                        np.testing.assert_allclose(sampled, expected, atol=0.015)

    def test_reject_bad_inputs_without_overwriting_output(self):
        self.output.write_bytes(b"previous")
        for cube in (np.zeros((5, 4, 4, 3)), np.zeros((6, 4, 3, 3)), np.zeros((6, 3, 3, 3)),
                     np.zeros((6, 4, 4, 3), dtype=np.uint8),
                     *(np.full((6, 4, 4, 3), v) for v in (np.nan, np.inf, -0.1, 65505.0))):
            np.save(self.source, cube)
            with self.assertRaises(ValueError):
                PROBE["prefilter"](self.source, self.output)
        self.assertEqual(self.output.read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
