"""Fetch one published cavity video by ZIP range and inspect it with OpenCV.

Optional dependencies: remotezip and opencv-python. Downloads only the chosen
ZIP member when the server supports HTTP Range; the AVI is temporary.
The dataset is CC BY 4.0, DOI 10.5281/zenodo.5733740.
"""
import tempfile
from pathlib import Path

import cv2
from remotezip import RemoteZip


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


def main():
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
                while True:
                    ok, frame = capture.read()
                    if not ok:
                        break
                    if frame.shape[:2] != (height, width):
                        raise RuntimeError("frame dimensions changed")
                    count += 1
                print(f"opencv={cv2.__version__} width={width} height={height} "
                      f"container_fps={fps:g} declared_frames={declared} decoded_frames={count}",
                      flush=True)
                print(timing_note(fps), flush=True)
                if (width, height, count) != (192, 192, 550):
                    raise RuntimeError("decoded dimensions or count differ from camera log")
            finally:
                capture.release()


if __name__ == "__main__":
    main()
