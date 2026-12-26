"""One-at-a-time input and image-threshold sensitivity, not uncertainty bounds."""
import math

from tools.cavity_measure import CASES, parameterized_radius_m
from tools.cavity_time_sensitivity import load_measurements


# Radius/pressure perturbations are logged ± values; density is illustrative.
PERTURBATIONS = {
    "r0_m": 0.007e-3,
    "pressure_pa": 0.79e3,
    "density_kg_m3": 1.0,
}
DENSITY_KG_M3 = 996.8


def analyze(rows, case):
    if case not in CASES:
        raise ValueError("unknown cavity case")
    selected = [(elapsed, radii) for c, _, elapsed, radii in rows
                if c == case and 50 <= elapsed <= 300]
    if [elapsed for elapsed, _ in selected] != list(range(50, 301, 50)):
        raise ValueError("expected exactly six ordered measurements")
    params = {
        "r0_m": CASES[case]["radius_m"],
        "pressure_pa": CASES[case]["pressure_pa"],
        "density_kg_m3": DENSITY_KG_M3,
    }
    times = [elapsed * 1e-6 for elapsed, _ in selected]
    baseline = [parameterized_radius_m(t, **params) for t in times]
    observed = [radii[1] for _, radii in selected]
    spans = [max(radii) - min(radii) for _, radii in selected]
    result = {"threshold_span_mean_m": sum(spans) / len(spans),
              "threshold_span_max_m": max(spans), "perturbations": {}}
    for name, delta in PERTURBATIONS.items():
        result["perturbations"][name] = {}
        for sign in (-1, 1):
            changed = dict(params)
            changed[name] += sign * delta
            radii = [parameterized_radius_m(t, **changed) for t in times]
            result["perturbations"][name][sign] = {
                "max_radius_change_m": max(abs(a-b) for a, b in zip(radii, baseline)),
                "rmse_m": math.sqrt(sum((a-b)**2 for a, b in zip(observed, radii)) / len(times)),
            }
    result["baseline_rmse_m"] = math.sqrt(
        sum((a-b)**2 for a, b in zip(observed, baseline)) / len(times))
    return result


def main():
    rows = load_measurements()
    for case in CASES:
        stats = analyze(rows, case)
        print(f"{case} n=6 threshold_span_mean_mm={stats['threshold_span_mean_m']*1000:.6f} "
              f"threshold_span_max_mm={stats['threshold_span_max_m']*1000:.6f} "
              f"baseline_rmse_mm={stats['baseline_rmse_m']*1000:.6f}")
        for name, directions in stats["perturbations"].items():
            for sign, values in directions.items():
                print(f"  {name} {sign*PERTURBATIONS[name]:+.9g} "
                      f"max_model_change_mm={values['max_radius_change_m']*1000:.6f} "
                      f"rmse_mm={values['rmse_m']*1000:.6f}")


if __name__ == "__main__":
    main()
