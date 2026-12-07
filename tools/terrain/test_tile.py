import unittest

from PIL import Image

from tile import tile_texture


class TileTextureTests(unittest.TestCase):
    def test_minified_scan_retains_average_instead_of_aliasing(self):
        source = Image.new('RGB', (128, 128))
        source.putdata([(255, 255, 255) if (x // 2 + y // 2) % 2 else (0, 0, 0)
                        for y in range(128) for x in range(128)])
        origin = (.5 / 128, .5 / 128)
        filtered = tile_texture(source, origin, 1, 1, 16, 0, prefilter=True)
        unfiltered = tile_texture(source, origin, 1, 1, 16, 0)
        self.assertNotEqual(unfiltered.tobytes(), filtered.tobytes())
        self.assertEqual(filtered.getextrema(), ((128, 128),) * 3)

    def test_shared_gutters_match_at_negative_world_origin(self):
        source = Image.new('RGB', (32, 32))
        source.putdata([(x * 8, y * 8, (x ^ y) * 8)
                        for y in range(32) for x in range(32)])
        left = tile_texture(source, (-5, -3), 2, 1.125, 32, 3, prefilter=True)
        right = tile_texture(source, (-3, -3), 2, 1.125, 32, 3, prefilter=True)
        self.assertEqual(left.crop((26, 0, 32, 32)).tobytes(),
                         right.crop((0, 0, 6, 32)).tobytes())

    def test_bilinear_footprint_wraps_across_scan_boundary(self):
        source = Image.new('RGB', (2, 2))
        source.putdata([(0, 0, 0), (200, 200, 200)] * 2)
        pixels = tile_texture(source, (-.25, 0), 1, 2, 2, 0, prefilter=True)
        self.assertEqual(pixels.getpixel((0, 0)), (100, 100, 100))


if __name__ == '__main__':
    unittest.main()
