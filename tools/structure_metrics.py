"""Structure metrics for rendered PAM frames.

Usage: python3 tools/structure_metrics.py frame.pam [more.pam ...]

Prints, per file:
  mean      mean alpha in [0, 1]
  entropy   Shannon entropy of the alpha histogram, normalised to [0, 1]
  peaks     local maxima of the alpha field (alpha > 8/255, greater than
            its four neighbours)
  spacing   mean nearest-neighbour distance between peaks, in pixels
            (0 when there are fewer than two peaks)
  aniso     horizontal / vertical gradient energy ratio (1 is isotropic)
  edges     fraction of pixels with a gradient magnitude above 32/255
  comps     4-connected components of the visible mask (alpha > 96; a
            brighter threshold separates peaks that a low one joins)
"""
import math
import sys
from pathlib import Path


def read_alpha(path):
    data = Path(path).read_bytes()
    head, payload = data.split(b"ENDHDR\n", 1)
    fields = dict(line.split(b" ", 1) for line in head.split(b"\n") if b" " in line)
    w, h = int(fields[b"WIDTH"]), int(fields[b"HEIGHT"])
    return w, h, payload[3::4]  # every fourth byte is alpha


def metrics(path):
    w, h, alpha = read_alpha(path)
    n = len(alpha)
    mean = sum(alpha) / n / 255
    histogram = [0] * 256
    for value in alpha:
        histogram[value] += 1
    entropy = 0.0
    for count in histogram:
        if count:
            p = count / n
            entropy -= p * math.log(p)
    entropy /= math.log(256)

    peaks = []
    for y in range(1, h - 1):
        row = alpha[y * w:(y + 1) * w]
        for x in range(1, w - 1):
            value = row[x]
            if value > 8 and value > row[x - 1] and value > row[x + 1] \
                    and value > alpha[(y - 1) * w + x] and value > alpha[(y + 1) * w + x]:
                peaks.append((x, y))
    spacing = 0.0
    if len(peaks) > 1:
        total = 0.0
        for i, (x, y) in enumerate(peaks):
            best = float("inf")
            for j, (px, py) in enumerate(peaks):
                if i == j:
                    continue
                d = (x - px) ** 2 + (y - py) ** 2
                if d < best:
                    best = d
            total += math.sqrt(best)
        spacing = total / len(peaks)

    gx = gy = 0.0
    edges = 0
    for y in range(1, h - 1):
        for x in range(1, w - 1):
            i = y * w + x
            dx = (alpha[i + 1] - alpha[i - 1]) / 510.0
            dy = (alpha[i + w] - alpha[i - w]) / 510.0
            gx += dx * dx
            gy += dy * dy
            if dx * dx + dy * dy > (32.0 / 255) ** 2:
                edges += 1
    aniso = gx / gy if gy > 0 else 0.0

    # 4-connected components of the bright mask.
    threshold = 96
    seen = bytearray(n)
    comps = 0
    for start in range(n):
        if seen[start] or alpha[start] <= threshold:
            continue
        comps += 1
        stack = [start]
        seen[start] = 1
        while stack:
            i = stack.pop()
            y, x = divmod(i, w)
            if x > 0 and not seen[i - 1] and alpha[i - 1] > threshold:
                seen[i - 1] = 1
                stack.append(i - 1)
            if x + 1 < w and not seen[i + 1] and alpha[i + 1] > threshold:
                seen[i + 1] = 1
                stack.append(i + 1)
            if y > 0 and not seen[i - w] and alpha[i - w] > threshold:
                seen[i - w] = 1
                stack.append(i - w)
            if y + 1 < h and not seen[i + w] and alpha[i + w] > threshold:
                seen[i + w] = 1
                stack.append(i + w)
    return mean, entropy, len(peaks), spacing, aniso, edges / n, comps


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for name in sys.argv[1:]:
        mean, entropy, peaks, spacing, aniso, edges, comps = metrics(name)
        print(f"{Path(name).name}: mean={mean:.4f} entropy={entropy:.6f} "
              f"peaks={peaks} spacing={spacing:.2f} aniso={aniso:.3f} "
              f"edges={edges:.4f} comps={comps}")
