"""Convert an ideal cavity-state JSON document on stdin to an OBJ sphere."""
import argparse
import json
import math
import sys


def sphere_mesh(document, segments=32, rings=16):
    """Return SI-coordinate vertices, outward normals and 1-based triangles."""
    if not isinstance(document, dict) or document.get("schema") != "artifactphenomena.ideal-cavity-state.v1":
        raise ValueError("expected an ideal-cavity-state.v1 document")
    state = document.get("state")
    if not isinstance(state, dict):
        raise ValueError("missing state")
    center, radius = state.get("center_m"), state.get("radius_m")
    def finite_number(value):
        return (isinstance(value, (int, float)) and not isinstance(value, bool)
                and math.isfinite(value))
    if not isinstance(center, list) or len(center) != 3 or not all(map(finite_number, center)):
        raise ValueError("center_m must contain three finite coordinates")
    if not finite_number(radius) or radius <= 0:
        raise ValueError("radius_m must be positive and finite")
    if not (isinstance(segments, int) and not isinstance(segments, bool) and 3 <= segments <= 1024
            and isinstance(rings, int) and not isinstance(rings, bool) and 2 <= rings <= 512):
        raise ValueError("segments must be 3..1024 and rings must be 2..512")

    normals = [(0.0, 0.0, 1.0)]
    for j in range(1, rings):
        theta = math.pi * j / rings
        for i in range(segments):
            phi = 2 * math.pi * i / segments
            normals.append((math.sin(theta) * math.cos(phi),
                            math.sin(theta) * math.sin(phi), math.cos(theta)))
    normals.append((0.0, 0.0, -1.0))
    vertices = [tuple(center[k] + radius*n[k] for k in range(3)) for n in normals]
    if any(not all(map(math.isfinite, vertex)) for vertex in vertices):
        raise ValueError("center and radius produce non-finite vertices")
    faces = []
    def index(ring, i):
        return 2 + ring * segments + i % segments
    for i in range(segments):
        faces.append((1, index(0, i), index(0, i+1)))
    for ring in range(rings-2):
        for i in range(segments):
            a, b = index(ring, i), index(ring, i+1)
            c, d = index(ring+1, i), index(ring+1, i+1)
            faces.extend(((a, c, b), (b, c, d)))
    south = len(vertices)
    for i in range(segments):
        faces.append((south, index(rings-2, i+1), index(rings-2, i)))
    return vertices, normals, faces


def write_obj(out, vertices, normals, faces):
    out.write("# ArtifactPhenomena ideal spherical cavity; coordinates in metres\n")
    for v in vertices:
        out.write("v {:.17g} {:.17g} {:.17g}\n".format(*v))
    for n in normals:
        out.write("vn {:.17g} {:.17g} {:.17g}\n".format(*n))
    for face in faces:
        out.write("f " + " ".join(f"{i}//{i}" for i in face) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--segments", type=int, default=32)
    parser.add_argument("--rings", type=int, default=16,
                        help="number of latitude intervals from pole to pole")
    args = parser.parse_args()
    try:
        document = json.load(sys.stdin)
        vertices, normals, faces = sphere_mesh(document, args.segments, args.rings)
    except (ValueError, TypeError, OverflowError) as exc:
        parser.error(str(exc))
    write_obj(sys.stdout, vertices, normals, faces)


if __name__ == "__main__":
    main()
