"""Fetch one published cavity video by ZIP range and inspect it with OpenCV.

Optional dependencies: remotezip and opencv-python. Downloads only the chosen
ZIP member when the server supports HTTP Range; the AVI is temporary.
The dataset is CC BY 4.0, DOI 10.5281/zenodo.5733740.
"""
import argparse
import tempfile
from pathlib import Path

import cv2
from remotezip import RemoteZip
from tools.cavity_measure import RECORD_FPS as MEASURE_FPS
from tools.cavity_measure import THRESHOLDS, measure_frame, model_radius_m, summarize, threshold_peaks


URL = ("https://zenodo.org/api/records/5733740/files/"
       "cavities_00001_to_00050.zip/content")
MEMBER = ("cavities_00001_to_00050/cavity00005/"
          "cavity00005_movie8bit_enhanced.avi")
RECORD_FPS = 100000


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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", action="store_true",
                        help="print exploratory dark-region statistics every 25 frames")
    parser.add_argument("--measure", action="store_true",
                        help="print preliminary threshold radius comparison")
    args = parser.parse_args()
    with RemoteZip(URL, timeout=120) as archive:
        info = archive.getinfo(MEMBER)
        print(f"member={MEMBER} compressed={info.compress_size} "
              f"uncompressed={info.file_size} crc32={info.CRC:08x}", flush=True)
        # Explicitly restrict the download and extraction to the expected file.
        if info.file_size != 20292608 or info.compress_size != 8705332:
            raise ValueError("unexpected member size")
        approved_temp = Path.home() / "AppData/Local/Temp/opencode"
        parent = str(approved_temp) if approved_temp.is_dir() else None
        with tempfile.TemporaryDirectory(prefix="cavity-video-", dir=parent) as temp:
            path = Path(temp) / "cavity00005_enhanced.avi"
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
                while True:
                    ok, frame = capture.read()
                    if not ok:
                        break
                    if frame.shape[:2] != (height, width):
                        raise RuntimeError("frame dimensions changed")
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
                if (width, height, count) != (192, 192, 550):
                    raise RuntimeError("decoded dimensions or count differ from camera log")
                if args.measure:
                    for threshold, result in threshold_peaks(measurements).items():
                        if result is None:
                            print(f"threshold={threshold} peak=not_detected")
                        else:
                            index, radius = result
                            print(f"threshold={threshold} peak_frame={index} "
                                  f"peak_radius_mm={radius*1000:.6f}")
                    peak, radius, rows = summarize(measurements)
                    print(f"PRELIMINARY peak_frame={peak} threshold128_radius_mm={radius*1000:.6f}")
                    print("frame dt_us radius64_mm radius128_mm radius192_mm model_mm "
                          "model_if_time_minus_1frame_mm model_if_time_plus_1frame_mm")
                    for index, time_s, radii, model_m in rows:
                        shifted = []
                        for t in (time_s - 1/MEASURE_FPS, time_s + 1/MEASURE_FPS):
                            try:
                                shifted.append(f"{model_radius_m(t)*1000:.6f}")
                            except ValueError:
                                shifted.append("n/a")
                        print(f"{index} {time_s*1e6:.1f} "
                              + " ".join(f"{r*1000:.6f}" for r in radii)
                              + f" {model_m*1000:.6f} " + " ".join(shifted))
            finally:
                capture.release()


if __name__ == "__main__":
    main()
