"""Exploratory threshold measurements for backlit cavity videos.

The largest dark contour is not guaranteed to be the liquid/gas interface.
No camera calibration uncertainty or optical edge correction is applied.
"""
import math

import cv2

from tools.rayleigh_reference import radius_at_time

THRESHOLDS = (64, 128, 192)
PIXEL_X_M = 69.9e-6
PIXEL_Y_M = 69.6e-6
RECORD_FPS = 100000
CASES = {
    "00005": {"radius_m": 3.199e-3, "pressure_pa": 77090},
    "00006": {"radius_m": 3.197e-3, "pressure_pa": 77110},
}


def bounding_aspect(bbox):
    """Approximate physical width/height, including pixel quantization."""
    _, _, width, height = bbox
    if width <= 0 or height <= 0:
        raise ValueError("bounding box must have positive dimensions")
    return width * PIXEL_X_M / (height * PIXEL_Y_M)


def model_radius_m(time_s, case="00005"):
    """Ideal-model radius at elapsed physical time; density is an assumption."""
    if case not in CASES:
        raise ValueError("unknown cavity case")
    r0_m = CASES[case]["radius_m"]
    return parameterized_radius_m(time_s, r0_m, CASES[case]["pressure_pa"], 996.8)


def parameterized_radius_m(time_s, r0_m, pressure_pa, density_kg_m3):
    """Ideal radius for explicitly specified SI inputs, before collapse."""
    if any(not math.isfinite(v) or v <= 0
           for v in (r0_m, pressure_pa, density_kg_m3)):
        raise ValueError("physical parameters must be finite and positive")
    speed = math.sqrt(pressure_pa / density_kg_m3)
    tau = time_s / (r0_m / speed)
    if not (math.isfinite(tau) and 0 <= tau < 0.9):
        raise ValueError("time is outside the previously checked range")
    return r0_m * radius_at_time(tau, 0.0025)


def measure_frame(gray, threshold):
    """Equivalent radius and contour properties, or None for a border component."""
    mask = cv2.threshold(gray, threshold, 255, cv2.THRESH_BINARY_INV)[1]
    contours = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)[0]
    if not contours:
        return None
    contour = max(contours, key=cv2.contourArea)
    area = cv2.contourArea(contour)
    x, y, width, height = cv2.boundingRect(contour)
    h, w = gray.shape
    if area < 100 or x == 0 or y == 0 or x + width >= w or y + height >= h:
        return None
    radius_m = math.sqrt(area * PIXEL_X_M * PIXEL_Y_M / math.pi)
    return radius_m, area, (x, y, width, height)


def threshold_peaks(measurements):
    """Return each threshold's largest accepted contour in the fixed window."""
    peaks = {}
    for threshold in THRESHOLDS:
        valid = [(i, row[threshold][0]) for i, row in enumerate(measurements[:90])
                 if row[threshold] is not None]
        peaks[threshold] = max(valid, key=lambda item: item[1]) if valid else None
    return peaks


def residual_stats(rows, threshold):
    """Summarize observed-minus-model radius in metres, without uncertainty."""
    if threshold not in THRESHOLDS or not rows:
        raise ValueError("threshold must be supported and rows must not be empty")
    index = THRESHOLDS.index(threshold)
    residuals = [radii[index] - model for _, _, radii, model in rows]
    return {
        "count": len(residuals),
        "mean_m": sum(residuals) / len(residuals),
        "rmse_m": math.sqrt(sum(value*value for value in residuals) / len(residuals)),
        "max_abs_m": max(abs(value) for value in residuals),
    }


def summarize(measurements, case="00005"):
    """Use a fixed 0..89 search window and only pre-collapse sample rows."""
    valid = [(i, row[128]) for i, row in enumerate(measurements[:90]) if row[128] is not None]
    if not valid:
        raise ValueError("no qualifying dark region in the search window")
    peak, measurement = max(valid, key=lambda item: item[1][0])
    if case not in CASES:
        raise ValueError("unknown cavity case")
    r0_m = CASES[case]["radius_m"]  # maximum from the corresponding experiment log
    speed = math.sqrt(CASES[case]["pressure_pa"] / 996.8)  # assumed 26 C density
    time_scale = r0_m / speed
    rows = []
    for frame in range(peak, min(len(measurements), 90)):
        record = measurements[frame]
        if record[128] is None:
            break  # do not jump across an undetected interval into a rebound
        if (frame - peak) % 5:
            continue
        if any(record[threshold] is None for threshold in THRESHOLDS):
            continue
        tau = ((frame - peak) / RECORD_FPS) / time_scale
        if tau >= 0.9:
            continue  # restrict to the previously checked numerical range
        model_m = model_radius_m((frame - peak) / RECORD_FPS, case)
        radii = tuple(record[threshold][0] for threshold in THRESHOLDS)
        rows.append((frame, (frame - peak) / RECORD_FPS, radii, model_m))
    return peak, measurement[0], rows
