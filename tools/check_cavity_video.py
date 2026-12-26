"""Fetch one published cavity video by ZIP range and inspect it with OpenCV.

Optional dependencies: remotezip and opencv-python. Downloads only the chosen
ZIP member when the server supports HTTP Range; the AVI is temporary.
The dataset is CC BY 4.0, DOI 10.5281/zenodo.5733740.
"""
import argparse
import tempfile
from pathlib import Path

import cv2
import numpy as np
from remotezip import RemoteZip
from tools.cavity_measure import RECORD_FPS as MEASURE_FPS
from tools.cavity_measure import (THRESHOLDS, bounding_aspect, measure_frame,
                                  model_radius_m, residual_stats, summarize, threshold_peaks)


URL = ("https://zenodo.org/api/records/5733740/files/"
       "cavities_00001_to_00050.zip/content")
MEMBER_SIZES = {"00005": (8705332, 20292608), "00006": (8885270, 20292608)}
CAMERA_GEOMETRY = {"00005": (192, 192, 550), "00006": (192, 192, 550)}
RECORD_FPS = 100000


def check_geometry(case, width, height, decoded_frames):
    """Compare the decoded video against the case's camera log."""
    if case not in CAMERA_GEOMETRY:
        raise ValueError("unknown cavity case")
    if (width, height, decoded_frames) != CAMERA_GEOMETRY[case]:
        raise RuntimeError("decoded dimensions or count differ from camera log")


def timing_note(container_fps, record_fps=RECORD_FPS):
    """Explain which rate to use; AVI playback rate is not acquisition rate."""
    if abs(container_fps - record_fps) > 1e-6:
        return (f"WARNING: container playback fps={container_fps:g} differs from "
                f"camera record fps={record_fps:g}; use the camera rate for physical time")
    return f"container and camera record fps agree ({record_fps:g})"


def dark_region_probe(gray, threshold):
    """Largest dark component, an exploratory diagnostic, not a bubble fit."""
    mask = cv2.threshold(gray, threshold, 255, cv2.THRESH_BINARY_INV)[1]
    contours = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)[0]
    if not contours:
        return None
    largest = max(contours, key=cv2.contourArea)
    return cv2.contourArea(largest), cv2.boundingRect(largest)


def write_contact_sheet(path, samples):
    """Write a non-overwriting visual audit of threshold contours."""
    if not samples:
        raise ValueError("no frames for contact sheet")
    tiles = []
    colors = {64: (255, 100, 0), 128: (0, 220, 0), 192: (0, 100, 255)}
    for index, frame in samples:
        tile = frame.copy()
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        for threshold, color in colors.items():
            mask = cv2.threshold(gray, threshold, 255, cv2.THRESH_BINARY_INV)[1]
            contours = cv2.findContours(mask, cv2.RETR_EXTERNAL,
                                        cv2.CHAIN_APPROX_SIMPLE)[0]
            if contours:
                cv2.drawContours(tile, [max(contours, key=cv2.contourArea)], -1, color, 1)
        tile = cv2.copyMakeBorder(tile, 0, 28, 0, 0, cv2.BORDER_CONSTANT, value=(0, 0, 0))
        cv2.putText(tile, f"frame {index}", (5, 211), cv2.FONT_HERSHEY_SIMPLEX,
                    0.43, (255, 255, 255), 1, cv2.LINE_AA)
        tiles.append(tile)
    blank = np.zeros_like(tiles[0])
    while len(tiles) % 4:
        tiles.append(blank)
    sheet = np.vstack([np.hstack(tiles[i:i+4]) for i in range(0, len(tiles), 4)])
    ok, encoded = cv2.imencode(".png", sheet)
    if not ok:
        raise RuntimeError("failed to encode contact sheet")
    with open(path, "xb") as out:
        out.write(encoded.tobytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", action="store_true",
                        help="print exploratory dark-region statistics every 25 frames")
    parser.add_argument("--cavity", choices=tuple(MEMBER_SIZES), default="00005")
    parser.add_argument("--measure", action="store_true",
                        help="print preliminary threshold radius comparison")
    parser.add_argument("--sheet", type=Path,
                        help="write threshold-contour contact sheet (must not exist)")
    args = parser.parse_args()
    if args.sheet and (args.sheet.exists() or args.sheet.is_symlink()):
        parser.error("contact sheet already exists")
    if args.sheet and not args.sheet.parent.is_dir():
        parser.error("contact sheet parent directory does not exist")
    member = (f"cavities_00001_to_00050/cavity{args.cavity}/"
              f"cavity{args.cavity}_movie8bit_enhanced.avi")
    with RemoteZip(URL, timeout=120) as archive:
        info = archive.getinfo(member)
        print(f"member={member} compressed={info.compress_size} "
              f"uncompressed={info.file_size} crc32={info.CRC:08x}", flush=True)
        # Explicitly restrict the download and extraction to the expected file.
        if (info.compress_size, info.file_size) != MEMBER_SIZES[args.cavity]:
            raise ValueError("unexpected member size")
        approved_temp = Path.home() / "AppData/Local/Temp/opencode"
        parent = str(approved_temp) if approved_temp.is_dir() else None
        with tempfile.TemporaryDirectory(prefix="cavity-video-", dir=parent) as temp:
            path = Path(temp) / f"cavity{args.cavity}_enhanced.avi"
            with archive.open(info) as source, path.open("wb") as target:
                while chunk := source.read(1024 * 1024):
                    target.write(chunk)
            capture = cv2.VideoCapture(str(path))
            try:
                if not capture.isOpened():
                    raise RuntimeError("OpenCV cannot open the AVI")
                fps = capture.get(cv2.CAP_PROP_FPS)
                declared = int(capture.get(cv2.CAP_PROP_FRAME_COUNT))
                width = int(capture.get(cv2.CAP_PROP_FRAME_WIDTH))
                height = int(capture.get(cv2.CAP_PROP_FRAME_HEIGHT))
                count = 0
                measurements = []
                samples = []
                while True:
                    ok, frame = capture.read()
                    if not ok:
                        break
                    if frame.shape[:2] != (height, width):
                        raise RuntimeError("frame dimensions changed")
                    if args.sheet and count in (20, 30, 35, 40, 45, 50, 60, 65):
                        samples.append((count, frame.copy()))
                    if args.measure and count < 90:
                        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
                        measurements.append({threshold: measure_frame(gray, threshold)
                                             for threshold in THRESHOLDS})
                    if args.probe and count % 25 == 0:
                        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
                        probes = []
                        for threshold in (64, 128, 192):
                            result = dark_region_probe(gray, threshold)
                            if result:
                                area, bbox = result
                                probes.append(f"{threshold}:{area:.0f}/{bbox}")
                            else:
                                probes.append(f"{threshold}:none")
                        print(f"frame={count} mean={gray.mean():.1f} "
                              f"min={gray.min()} max={gray.max()} "
                              f"dark_area/bbox={' '.join(probes)}", flush=True)
                    count += 1
                print(f"opencv={cv2.__version__} width={width} height={height} "
                      f"container_fps={fps:g} declared_frames={declared} decoded_frames={count}",
                      flush=True)
                print(timing_note(fps), flush=True)
                check_geometry(args.cavity, width, height, count)
                if args.measure:
                    for threshold, result in threshold_peaks(measurements).items():
                        if result is None:
                            print(f"threshold={threshold} peak=not_detected")
                        else:
                            index, radius = result
                            print(f"threshold={threshold} peak_frame={index} "
                                  f"peak_radius_mm={radius*1000:.6f}")
                    peak, radius, rows = summarize(measurements, args.cavity)
                    print(f"PRELIMINARY peak_frame={peak} threshold128_radius_mm={radius*1000:.6f}")
                    print("frame dt_us radius64_mm radius128_mm radius192_mm model_mm "
                          "model_if_time_minus_1frame_mm model_if_time_plus_1frame_mm "
                          "threshold128_bbox_aspect_xy")
                    for index, time_s, radii, model_m in rows:
                        shifted = []
                        for t in (time_s - 1/MEASURE_FPS, time_s + 1/MEASURE_FPS):
                            try:
                                shifted.append(f"{model_radius_m(t, args.cavity)*1000:.6f}")
                            except ValueError:
                                shifted.append("n/a")
                        print(f"{index} {time_s*1e6:.1f} "
                              + " ".join(f"{r*1000:.6f}" for r in radii)
                              + f" {model_m*1000:.6f} " + " ".join(shifted)
                              + f" {bounding_aspect(measurements[index][128][2]):.6f}")
                    if rows:
                        for threshold in THRESHOLDS:
                            stats = residual_stats(rows, threshold)
                            print(f"threshold={threshold} samples={stats['count']} "
                                  f"mean_residual_mm={stats['mean_m']*1000:.6f} "
                                  f"rmse_mm={stats['rmse_m']*1000:.6f} "
                                  f"max_abs_mm={stats['max_abs_m']*1000:.6f}")
                if args.sheet:
                    write_contact_sheet(args.sheet, samples)
                    print(f"contact sheet: {args.sheet}", flush=True)
            finally:
                capture.release()


if __name__ == "__main__":
    main()
