"""Exploratory residuals against rounded, derived cavity measurements.

Source: Obreschkow et al., Cavitation Bubble Data (Parabolic Flights, 2010),
Zenodo 10.5281/zenodo.5733740, CC BY 4.0. Measurements are modified by
thresholding, pixel calibration, equivalent-radius conversion and rounding.
"""
import csv
from pathlib import Path

from tools.cavity_measure import THRESHOLDS, model_radius_m, residual_stats


DATA = Path(__file__).resolve().parent.parent / "research/data/cavity_exploratory_radii.csv"
SHIFTS_US = (-10, 0, 10)


def load_measurements(path=DATA):
    """Load the reported, rounded measurements; preserve leading-zero IDs."""
    with path.open(newline="", encoding="utf-8") as stream:
        rows = []
        for row in csv.DictReader(stream):
            rows.append((row["case"], int(row["frame"]), int(row["elapsed_us"]),
                         tuple(float(row[f"radius{threshold}_mm"]) * 0.001
                               for threshold in THRESHOLDS)))
    return rows


def compare(rows, case, shift_us, threshold):
    """Use the same six 50–300 us samples for every shift and threshold."""
    if case not in ("00005", "00006") or shift_us not in SHIFTS_US:
        raise ValueError("unknown case or time shift")
    selected = [(frame, elapsed, radii) for c, frame, elapsed, radii in rows
                if c == case and 50 <= elapsed <= 300]
    if [elapsed for _, elapsed, _ in selected] != list(range(50, 301, 50)):
        raise ValueError("expected exactly six ordered measurements")
    comparisons = [(frame, elapsed * 1e-6, radii,
                    model_radius_m((elapsed + shift_us) * 1e-6, case))
                   for frame, elapsed, radii in selected]
    return residual_stats(comparisons, threshold)


def main():
    rows = load_measurements()
    print("case threshold shift_us n mean_residual_mm rmse_mm max_abs_mm")
    for case in ("00005", "00006"):
        for threshold in THRESHOLDS:
            for shift in SHIFTS_US:
                stats = compare(rows, case, shift, threshold)
                print(f"{case} {threshold} {shift:+d} {stats['count']} "
                      f"{stats['mean_m']*1000:.6f} {stats['rmse_m']*1000:.6f} "
                      f"{stats['max_abs_m']*1000:.6f}")


if __name__ == "__main__":
    main()
