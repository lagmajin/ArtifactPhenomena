import math
import unittest

from tools.rayleigh_reference import analytic_time, arrival_time


class RayleighReferenceTests(unittest.TestCase):
    def test_complete_collapse_coefficient(self):
        # Independently expressed via the beta/gamma function.
        exact = math.sqrt(1.5) / 3 * math.gamma(5/6) * math.gamma(0.5) / math.gamma(4/3)
        self.assertAlmostEqual(analytic_time(0), exact, places=9)
        self.assertAlmostEqual(exact, 0.9146813565, places=9)

    def test_finite_radius_converges(self):
        reference = analytic_time(0.1)
        errors = [abs(arrival_time(dt, 0.1) - reference)
                  for dt in (0.001, 0.0005, 0.00025, 0.000125)]
        for coarse, fine in zip(errors, errors[1:]):
            self.assertGreater(coarse, fine)
        self.assertLess(errors[-1], 2e-6)

    def test_invalid_inputs_rejected(self):
        for dt, target in ((0, 0.1), (float("nan"), 0.1), (0.1, 0),
                           (0.1, 1), (0.1, float("nan"))):
            with self.assertRaises(ValueError):
                arrival_time(dt, target)


if __name__ == "__main__":
    unittest.main()
