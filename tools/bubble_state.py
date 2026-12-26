"""Export the ideal Rayleigh spherical-cavity state in SI units as JSON."""
import argparse
import json
import math

if __package__:
    from .rayleigh_reference import state_at_time
else:
    from rayleigh_reference import state_at_time


def si_state(radius0_m, density_kg_m3, pressure_difference_pa, time_s,
             step_s, center_m=(0.0, 0.0, 0.0)):
    values = (radius0_m, density_kg_m3, pressure_difference_pa, step_s)
    if any(not math.isfinite(v) or v <= 0 for v in values):
        raise ValueError("radius, density, pressure difference and step must be positive finite values")
    if not math.isfinite(time_s) or time_s < 0:
        raise ValueError("time must be finite and nonnegative")
    if len(center_m) != 3 or any(not math.isfinite(v) for v in center_m):
        raise ValueError("center must contain three finite coordinates")
    velocity_scale = math.sqrt(pressure_difference_pa / density_kg_m3)
    time_scale = radius0_m / velocity_scale
    if not (math.isfinite(velocity_scale) and velocity_scale > 0 and
            math.isfinite(time_scale) and time_scale > 0):
        raise ValueError("parameters result in an invalid scale")
    tau = time_s / time_scale
    radius, velocity = state_at_time(tau, step_s / time_scale)
    return {
        "schema": "artifactphenomena.ideal-cavity-state.v1",
        "model": "rayleigh_empty_spherical_cavity",
        "assumptions": [
            "initially stationary spherical cavity",
            "infinite incompressible liquid",
            "constant positive pressure difference",
            "no gas, viscosity or surface tension",
        ],
        "parameters": {
            "initial_radius_m": radius0_m,
            "liquid_density_kg_m3": density_kg_m3,
            "pressure_difference_pa": pressure_difference_pa,
            "integration_step_s": step_s,
        },
        "state": {
            "time_s": time_s,
            "center_m": list(center_m),
            "radius_m": radius * radius0_m,
            "radial_velocity_m_s": velocity * velocity_scale,
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--radius-m", type=float, required=True)
    parser.add_argument("--density-kg-m3", type=float, required=True)
    parser.add_argument("--pressure-difference-pa", type=float, required=True)
    parser.add_argument("--time-s", type=float, required=True)
    parser.add_argument("--step-s", type=float, required=True)
    parser.add_argument("--center-m", type=float, nargs=3, default=(0.0, 0.0, 0.0))
    args = parser.parse_args()
    try:
        result = si_state(args.radius_m, args.density_kg_m3,
                          args.pressure_difference_pa, args.time_s,
                          args.step_s, args.center_m)
    except (ValueError, OverflowError) as exc:
        parser.error(str(exc))
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
