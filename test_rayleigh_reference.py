import math
import unittest

from tools.rayleigh_reference import analytic_radius, analytic_time, arrival_time, radius_at_time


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

    def test_radius_curve_converges(self):
        times = (0.0, 0.3, 0.6, 0.85, 0.9)
        reference = [analytic_radius(t) for t in times]
        refined = [analytic_radius(t, intervals=8000) for t in times]
        self.assertLess(max(abs(a-b) for a, b in zip(reference, refined)), 1e-9)
        errors = [max(abs(radius_at_time(t, dt) - r)
                      for t, r in zip(times, reference))
                  for dt in (0.01, 0.005, 0.0025)]
        self.assertGreater(errors[0], errors[1])
        self.assertGreater(errors[1], errors[2])
        self.assertLess(errors[-1], 1e-5)
        self.assertEqual(radius_at_time(0, 0.01), 1.0)

    def test_invalid_curve_inputs(self):
        for time, dt in ((-1, 0.01), (1, 0.01), (0.3, 0),
                         (float("nan"), 0.01)):
            with self.assertRaises(ValueError):
                radius_at_time(time, dt)
        with self.assertRaises(ValueError):
            analytic_radius(float("nan"))


if __name__ == "__main__":
    unittest.main()
