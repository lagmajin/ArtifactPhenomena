"""Render an ideal cavity OBJ from two camera axes for geometry inspection.

Optional: numpy, Pillow, trimesh and pyglet 1.5.31 with working OpenGL.
This is an opaque diagnostic preview, not a physical air/water shader.
"""
import argparse
import io
import math
from pathlib import Path

import numpy as np
import trimesh
from PIL import Image, ImageDraw

from tools.bubble_mesh import sphere_mesh, write_obj
from tools.bubble_state import si_state


RESOLUTION = 256
FOV_DEG = 45.0
DISTANCE_RADII = 6.0


def check_silhouette(image):
    """Check centered, nonblank silhouette against a perspective sphere."""
    rgb = np.asarray(image.convert("RGB"))
    if rgb.shape != (RESOLUTION, RESOLUTION, 3):
        raise ValueError("unexpected render size")
    y, x = np.where(np.any(rgb < 245, axis=2))
    if len(x) == 0:
        raise ValueError("blank render")
    left, right, top, bottom = int(x.min()), int(x.max()), int(y.min()), int(y.max())
    cx, cy = (left + right) / 2, (top + bottom) / 2
    rx, ry = (right - left + 1) / 2, (bottom - top + 1) / 2
    focal_px = RESOLUTION / (2 * math.tan(math.radians(FOV_DEG) / 2))
    expected_radius = focal_px / math.sqrt(DISTANCE_RADII**2 - 1)
    if (abs(cx - (RESOLUTION - 1) / 2) > 2
            or abs(cy - (RESOLUTION - 1) / 2) > 2
            or abs(rx - expected_radius) > 3 or abs(ry - expected_radius) > 3):
        raise ValueError("silhouette center or size differs from perspective geometry")
    return (left, top, right, bottom), expected_radius


def render_views():
    state = si_state(0.001, 1000.0, 100000.0, 0.00006, 1e-7,
                     (0.1, -0.2, 0.3))
    center = np.array(state["state"]["center_m"])
    radius = state["state"]["radius_m"]
    data = io.StringIO()
    write_obj(data, *sphere_mesh(state, 64, 32))
    data.seek(0)
    mesh = trimesh.load(data, file_type="obj", process=False)
    radial_error = float(np.max(np.abs(np.linalg.norm(mesh.vertices - center, axis=1) - radius)))
    if radial_error >= 1e-14:
        raise ValueError("OBJ vertices do not preserve the SI center/radius")
    images = []
    report = []
    for label, angles, direction in (
            ("+Z", (0, 0, 0), (0, 0, 1)),
            ("+X", (0, math.pi/2, 0), (1, 0, 0))):
        scene = trimesh.Scene(mesh.copy())
        scene.set_camera(angles=angles, center=center, distance=radius * DISTANCE_RADII,
                         resolution=(RESOLUTION, RESOLUTION), fov=(FOV_DEG, FOV_DEG))
        scene.camera.z_near = radius / 100
        scene.camera.z_far = radius * 20
        position = scene.camera_transform[:3, 3]
        expected = center + np.array(direction) * radius * DISTANCE_RADII
        if not np.allclose(position, expected, rtol=0, atol=1e-12):
            raise ValueError("unexpected camera position")
        # Some platforms return a blank image with visible=False.
        png = scene.save_image(resolution=(RESOLUTION, RESOLUTION), visible=True)
        image = Image.open(io.BytesIO(png)).convert("RGB")
        bbox, expected_radius = check_silhouette(image)
        images.append(image)
        report.append((label, position, bbox, expected_radius))
    return state, radial_error, images, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True,
                        help="new PNG path; parent directory must already exist")
    args = parser.parse_args()
    if args.output.exists() or args.output.is_symlink():
        parser.error("output already exists")
    if not args.output.parent.is_dir():
        parser.error("output parent directory does not exist")
    state, radial_error, images, report = render_views()
    canvas = Image.new("RGB", (2*RESOLUTION, RESOLUTION+30), "white")
    for i, image in enumerate(images):
        canvas.paste(image, (i*RESOLUTION, 0))
    draw = ImageDraw.Draw(canvas)
    draw.text((8, RESOLUTION+8), "+Z view", fill="black")
    draw.text((RESOLUTION+8, RESOLUTION+8), "+X view", fill="black")
    encoded = io.BytesIO()
    canvas.save(encoded, format="PNG")
    with args.output.open("xb") as output:
        output.write(encoded.getvalue())
    print(f"center_m={state['state']['center_m']} radius_m={state['state']['radius_m']:.17g} "
          f"max_vertex_error_m={radial_error:.3g}")
    for label, position, bbox, expected in report:
        print(f"view={label} camera_m={position.tolist()} bbox={bbox} "
              f"analytic_sphere_radius_px={expected:.3f}")
    print(f"opaque diagnostic preview: {args.output}")


if __name__ == "__main__":
    main()
