import unittest
import tempfile
from pathlib import Path

import numpy as np
import cv2

from tools.check_cavity_video import check_geometry, dark_region_probe, timing_note, write_contact_sheet
from tools.cavity_measure import (bounding_aspect, measure_frame, model_radius_m,
                                  parameterized_radius_m, residual_stats, summarize, threshold_peaks)
from tools.cavity_time_sensitivity import compare, load_measurements
from tools.cavity_parameter_sensitivity import analyze


class CameraTimingTests(unittest.TestCase):
    def test_both_case_geometry(self):
        for case in ("00005", "00006"):
            check_geometry(case, 192, 192, 550)
            with self.assertRaises(RuntimeError):
                check_geometry(case, 192, 192, 549)
        with self.assertRaises(ValueError):
            check_geometry("unknown", 192, 192, 550)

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

    def test_radius_measurement_and_border_rejection(self):
        gray = np.full((192, 192), 255, dtype=np.uint8)
        cv2.circle(gray, (96, 96), 30, 0, -1)
        result = measure_frame(gray, 128)
        self.assertIsNotNone(result)
        radius_m, area, bbox = result
        self.assertEqual(bbox, (66, 66, 61, 61))
        self.assertAlmostEqual(radius_m, (area * 69.9e-6 * 69.6e-6 / np.pi)**0.5)
        gray[:, :70] = 0
        self.assertIsNone(measure_frame(gray, 128))

    def test_peak_time_and_model_start(self):
        measurements = [{t: None for t in (64, 128, 192)} for _ in range(90)]
        for i in range(20, 26):
            radius = 0.003 - (i - 20) * 0.0001
            measurements[i] = {t: (radius, 1000, (1, 1, 40, 40)) for t in (64, 128, 192)}
        peak, radius, rows = summarize(measurements)
        self.assertEqual(peak, 20)
        self.assertEqual(radius, 0.003)
        self.assertEqual(rows[0][1], 0)
        self.assertAlmostEqual(rows[0][3], 0.003199)
        self.assertAlmostEqual(rows[1][1], 5 / 100000)
        self.assertAlmostEqual(summarize(measurements, "00006")[2][0][3], 0.003197)
        measurements[22][128] = None
        self.assertEqual(len(summarize(measurements)[2]), 1)

    def test_model_time_sensitivity(self):
        self.assertAlmostEqual(model_radius_m(0), 0.003199)
        self.assertAlmostEqual(model_radius_m(0, "00006"), 0.003197)
        self.assertGreater(model_radius_m(0.00029), model_radius_m(0.00030))
        self.assertGreater(model_radius_m(0.00030), model_radius_m(0.00031))
        with self.assertRaises(ValueError):
            model_radius_m(-0.00001)
        with self.assertRaises(ValueError):
            model_radius_m(0, "unknown")

    def test_bbox_aspect_uses_both_pixel_scales(self):
        self.assertAlmostEqual(bounding_aspect((0, 0, 100, 100)), 69.9/69.6)
        self.assertAlmostEqual(bounding_aspect((0, 0, 50, 100)), 69.9/(2*69.6))
        with self.assertRaises(ValueError):
            bounding_aspect((0, 0, 0, 100))

    def test_residual_summary(self):
        rows = [(35, 0.0, (0.002, 0.003, 0.004), 0.003),
                (40, 0.00005, (0.001, 0.002, 0.003), 0.003)]
        stats = residual_stats(rows, 128)
        self.assertEqual(stats["count"], 2)
        self.assertAlmostEqual(stats["mean_m"], -0.0005)
        self.assertAlmostEqual(stats["rmse_m"], (0.000001 / 2)**0.5)
        self.assertAlmostEqual(stats["max_abs_m"], 0.001)
        for bad_rows, threshold in (([], 128), (rows, 127)):
            with self.assertRaises(ValueError):
                residual_stats(bad_rows, threshold)

    def test_time_sensitivity_uses_same_six_samples(self):
        rows = load_measurements()
        for case in ("00005", "00006"):
            for threshold in (64, 128, 192):
                for shift in (-10, 0, 10):
                    stats = compare(rows, case, shift, threshold)
                    self.assertEqual(stats["count"], 6)
                    self.assertGreaterEqual(stats["rmse_m"], 0)
        with self.assertRaises(ValueError):
            compare(rows[:-1], "00006", 0, 128)
        with self.assertRaises(ValueError):
            compare(rows, "00005", 20, 128)

    def test_parameter_sensitivity_uses_baseline_cases(self):
        rows = load_measurements()
        for case in ("00005", "00006"):
            result = analyze(rows, case)
            self.assertGreater(result["threshold_span_mean_m"], 0)
            self.assertGreaterEqual(result["threshold_span_max_m"],
                                    result["threshold_span_mean_m"])
            self.assertAlmostEqual(result["baseline_rmse_m"], compare(rows, case, 0, 128)["rmse_m"])
            for directions in result["perturbations"].values():
                self.assertGreater(directions[-1]["max_radius_change_m"], 0)
                self.assertGreater(directions[1]["max_radius_change_m"], 0)
        with self.assertRaises(ValueError):
            analyze(rows, "unknown")
        for values in ((0, 77090, 996.8), (0.003199, 0, 996.8),
                       (0.003199, 77090, float("nan"))):
            with self.assertRaises(ValueError):
                parameterized_radius_m(0, *values)

    def test_peak_by_threshold(self):
        rows = [
            {64: (0.002, 100, (1, 1, 1, 1)), 128: None, 192: (0.003, 100, (1, 1, 1, 1))},
            {64: (0.003, 100, (1, 1, 1, 1)), 128: None, 192: (0.002, 100, (1, 1, 1, 1))},
        ]
        peaks = threshold_peaks(rows)
        self.assertEqual(peaks[64], (1, 0.003))
        self.assertIsNone(peaks[128])
        self.assertEqual(peaks[192], (0, 0.003))

    def test_contact_sheet_wont_overwrite(self):
        frame = np.full((192, 192, 3), 255, dtype=np.uint8)
        cv2.circle(frame, (96, 96), 30, (0, 0, 0), -1)
        approved = Path.home() / "AppData/Local/Temp/opencode"
        with tempfile.TemporaryDirectory(dir=str(approved) if approved.is_dir() else None) as temp:
            path = Path(temp) / "audit.png"
            write_contact_sheet(path, [(35, frame)])
            original = path.read_bytes()
            self.assertTrue(original.startswith(b"\x89PNG"))
            with self.assertRaises(FileExistsError):
                write_contact_sheet(path, [(35, frame)])
            self.assertEqual(path.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
