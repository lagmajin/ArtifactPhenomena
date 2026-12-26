import unittest

from tools.check_cavity_video import timing_note


class CameraTimingTests(unittest.TestCase):
    def test_container_rate_is_not_acquisition_rate(self):
        message = timing_note(20)
        self.assertIn("WARNING", message)
        self.assertIn("camera record fps=100000", message)

    def test_matching_rate(self):
        self.assertIn("agree", timing_note(100000))


if __name__ == "__main__":
    unittest.main()
