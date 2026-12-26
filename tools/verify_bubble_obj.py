"""Optional independent OBJ round-trip check using the external trimesh package."""
import io
import math

import trimesh

from tools.bubble_mesh import sphere_mesh, write_obj
from tools.bubble_state import si_state


def main():
    document = si_state(0.001, 1000.0, 100000.0, 0.00006, 1e-7,
                        (0.1, -0.2, 0.3))
    vertices, normals, faces = sphere_mesh(document, 32, 16)
    data = io.StringIO()
    write_obj(data, vertices, normals, faces)
    data.seek(0)
    mesh = trimesh.load(data, file_type="obj", process=False)
    center = document["state"]["center_m"]
    radius = document["state"]["radius_m"]
    error = max(abs(math.dist(vertex, center) - radius) for vertex in mesh.vertices)
    print(f"trimesh {trimesh.__version__}: vertices={len(mesh.vertices)} faces={len(mesh.faces)}")
    print(f"bounds center={(mesh.bounds[0] + mesh.bounds[1]) / 2}")
    print(f"radius_m={radius:.17g} max_radial_error_m={error:.3g}")
    print(f"watertight={mesh.is_watertight} winding_consistent={mesh.is_winding_consistent}")
    if (len(mesh.vertices) != 482 or len(mesh.faces) != 960 or error >= 1e-14
            or not mesh.is_watertight or not mesh.is_winding_consistent):
        raise RuntimeError("OBJ round-trip failed")


if __name__ == "__main__":
    main()
