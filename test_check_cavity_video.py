import unittest

import numpy as np

from tools.check_cavity_video import dark_region_probe, timing_note


class CameraTimingTests(unittest.TestCase):
    def test_container_rate_is_not_acquisition_rate(self):
        message = timing_note(20)
        self.assertIn("WARNING", message)
        self.assertIn("camera record fps=100000", message)

    def test_matching_rate(self):
        self.assertIn("agree", timing_note(100000))

    def test_exploratory_dark_region(self):
        gray = np.full((30, 30), 255, dtype=np.uint8)
        self.assertIsNone(dark_region_probe(gray, 128))
        gray[10:20, 8:18] = 0
        area, bbox = dark_region_probe(gray, 128)
        self.assertEqual(bbox, (8, 10, 10, 10))
        self.assertEqual(area, 81)


if __name__ == "__main__":
    unittest.main()
