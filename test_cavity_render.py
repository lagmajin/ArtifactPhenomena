"""Optional renderer-check unit tests; no OpenGL context is required."""
import unittest

from PIL import Image, ImageDraw

from tools.render_bubble_views import check_silhouette


class RenderChecks(unittest.TestCase):
    def test_centered_silhouette(self):
        image = Image.new("RGB", (256, 256), "white")
        ImageDraw.Draw(image).ellipse((76, 76, 179, 179), fill="black")
        bbox, expected = check_silhouette(image)
        self.assertEqual(bbox, (76, 76, 179, 179))
        self.assertGreater(expected, 50)

    def test_blank_or_shifted_rejected(self):
        image = Image.new("RGB", (256, 256), "white")
        with self.assertRaises(ValueError):
            check_silhouette(image)
        ImageDraw.Draw(image).ellipse((10, 76, 113, 179), fill="black")
        with self.assertRaises(ValueError):
            check_silhouette(image)


if __name__ == "__main__":
    unittest.main()
