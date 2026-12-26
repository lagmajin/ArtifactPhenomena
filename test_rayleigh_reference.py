import math
import json
import subprocess
import sys
import unittest

from tools.rayleigh_reference import analytic_radius, analytic_time, arrival_time, radius_at_time
from tools.rayleigh_reference import state_at_time
from tools.bubble_state import si_state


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

    def test_si_state_round_trip_and_scaling(self):
        r0, rho, dp = 0.001, 1000.0, 100000.0
        speed = math.sqrt(dp / rho)
        scale = r0 / speed
        tau, dt = 0.6, 0.001
        radius, velocity = state_at_time(tau, dt)
        state = si_state(r0, rho, dp, tau * scale, dt * scale, (1.0, 2.0, 3.0))
        self.assertEqual(state["state"]["center_m"], [1.0, 2.0, 3.0])
        self.assertAlmostEqual(state["state"]["time_s"] / scale, tau)
        self.assertAlmostEqual(state["state"]["radius_m"] / r0, radius)
        self.assertAlmostEqual(state["state"]["radial_velocity_m_s"] / speed, velocity)
        doubled = si_state(2*r0, rho, dp, 2*tau*scale, 2*dt*scale)
        self.assertAlmostEqual(doubled["state"]["radius_m"], 2*state["state"]["radius_m"])
        self.assertAlmostEqual(doubled["state"]["radial_velocity_m_s"],
                               state["state"]["radial_velocity_m_s"])

    def test_si_invalid_inputs(self):
        for args in ((0, 1000, 100000, 0, 1e-7),
                     (0.001, 0, 100000, 0, 1e-7),
                     (0.001, 1000, -1, 0, 1e-7),
                     (0.001, 1000, 100000, -1, 1e-7),
                     (0.001, 1000, 100000, 0, 0)):
            with self.assertRaises(ValueError):
                si_state(*args)
        with self.assertRaises(ValueError):
            si_state(0.001, 1000, 100000, 0, 1e-7, (0, float("nan"), 0))

    def test_si_cli_json(self):
        command = [sys.executable, "-m", "tools.bubble_state",
                   "--radius-m", "0.001", "--density-kg-m3", "1000",
                   "--pressure-difference-pa", "100000", "--time-s", "0.00006",
                   "--step-s", "0.0000001"]
        result = subprocess.run(command, capture_output=True, text=True, check=True)
        data = json.loads(result.stdout)
        self.assertEqual(data["schema"], "artifactphenomena.ideal-cavity-state.v1")
        self.assertAlmostEqual(data["state"]["radius_m"], 0.0007914558487)
        invalid = subprocess.run(command + ["--center-m", "0", "nan", "0"],
                                 capture_output=True, text=True)
        self.assertNotEqual(invalid.returncode, 0)
        self.assertEqual(invalid.stdout, "")


if __name__ == "__main__":
    unittest.main()
