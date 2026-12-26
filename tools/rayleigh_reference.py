"""Ideal spherical cavity collapse; dimensionless RK4 and quadrature reference.

Assumes an initially stationary empty spherical cavity, infinite incompressible
liquid, constant positive pressure difference, and no viscosity or surface
tension. This is a numerical research reference, not the cavitationrp effect.
"""
import argparse
import math


def acceleration(radius, velocity):
    return (-1.0 - 1.5 * velocity * velocity) / radius


def rk4(radius, velocity, dt):
    def derivative(r, v):
        if r <= 0:
            raise ValueError("step crossed the radius singularity; reduce dt")
        return v, acceleration(r, v)

    r1, v1 = derivative(radius, velocity)
    r2, v2 = derivative(radius + dt*r1/2, velocity + dt*v1/2)
    r3, v3 = derivative(radius + dt*r2/2, velocity + dt*v2/2)
    r4, v4 = derivative(radius + dt*r3, velocity + dt*v3)
    return (radius + dt*(r1 + 2*r2 + 2*r3 + r4)/6,
            velocity + dt*(v1 + 2*v2 + 2*v3 + v4)/6)


def arrival_time(dt, target):
    """Integrate to target radius, linearly interpolating the crossing."""
    if not (math.isfinite(dt) and dt > 0 and
            math.isfinite(target) and 0 < target < 1):
        raise ValueError("dt must be positive and target must be between 0 and 1")
    radius, velocity, time = 1.0, 0.0, 0.0
    while radius > target:
        next_radius, next_velocity = rk4(radius, velocity, dt)
        if next_radius <= target:
            return time + dt * (radius - target) / (radius - next_radius)
        radius, velocity = next_radius, next_velocity
        time += dt
        if time > 2:
            raise RuntimeError("collapse did not reach target")
    return time


def analytic_time(target, intervals=20000):
    """Integrate the Rayleigh first integral to a finite target radius.

    Substitute r=1-u² to remove the integrable singularity at r=1.
    Composite Simpson integration is used on the smooth transformed integral.
    """
    if not (math.isfinite(target) and 0 <= target < 1):
        raise ValueError("target must be in [0, 1)")
    if intervals < 2 or intervals % 2:
        raise ValueError("intervals must be a positive even integer")
    upper = math.sqrt(1 - target)

    def integrand(u):
        if u == 0:
            return math.sqrt(2.0)
        r = 1 - u*u
        # 1-r³ = u²(3-3u²+u⁴), avoiding cancellation near u=0.
        return math.sqrt(6.0) * r**1.5 / math.sqrt(3 - 3*u*u + u**4)

    step = upper / intervals
    total = integrand(0) + integrand(upper)
    for i in range(1, intervals):
        total += (4 if i % 2 else 2) * integrand(i * step)
    return total * step / 3


def state_at_time(time, dt):
    """Return dimensionless radius and velocity at the requested time."""
    if not (math.isfinite(time) and 0 <= time < 0.9146813565 and
            math.isfinite(dt) and dt > 0):
        raise ValueError("time must precede collapse and dt must be positive")
    radius, velocity = 1.0, 0.0
    steps = int(time / dt)
    for _ in range(steps):
        radius, velocity = rk4(radius, velocity, dt)
    remainder = time - steps * dt
    if remainder > 0:
        radius, velocity = rk4(radius, velocity, remainder)
    return radius, velocity


def radius_at_time(time, dt):
    """Integrate to a requested dimensionless time, shortening the last step."""
    return state_at_time(time, dt)[0]


def analytic_radius(time, intervals=4000):
    """Invert the first-integral travel time using bisection."""
    if not (math.isfinite(time) and 0 <= time < analytic_time(0, intervals)):
        raise ValueError("time must be nonnegative and precede collapse")
    if time == 0:
        return 1.0
    lower, upper = 0.0, 1.0
    for _ in range(40):
        radius = (lower + upper) / 2
        if analytic_time(radius, intervals) > time:
            lower = radius
        else:
            upper = radius
    return (lower + upper) / 2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", type=float, default=0.1)
    parser.add_argument("--dt", type=float, default=0.001)
    parser.add_argument("--curve", action="store_true",
                        help="compare radius at multiple dimensionless times")
    args = parser.parse_args()
    if args.curve:
        times = (0.0, 0.3, 0.6, 0.85, 0.9)
        reference = [analytic_radius(t) for t in times]
        print("time reference_radius " + " ".join(
            f"error_dt={dt:g}" for dt in (args.dt, args.dt/2, args.dt/4)))
        for t, r in zip(times, reference):
            errors = [abs(radius_at_time(t, dt) - r)
                      for dt in (args.dt, args.dt/2, args.dt/4)]
            print(f"{t:.2f} {r:.10f} " + " ".join(f"{e:.3g}" for e in errors))
        return
    reference = analytic_time(args.target)
    print(f"target R/R0={args.target:g}, quadrature time={reference:.10f}")
    for dt in (args.dt, args.dt/2, args.dt/4):
        time = arrival_time(dt, args.target)
        print(f"dt={dt:g} time={time:.10f} absolute error={abs(time-reference):.3g}")
    print(f"ideal full-collapse time coefficient={analytic_time(0):.10f}")


if __name__ == "__main__":
    main()
