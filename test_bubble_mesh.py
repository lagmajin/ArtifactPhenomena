import json
import math
import subprocess
import sys
import unittest
from collections import Counter

from tools.bubble_mesh import sphere_mesh
from tools.bubble_state import si_state


class BubbleMeshTests(unittest.TestCase):
    def setUp(self):
        self.document = si_state(0.001, 1000.0, 100000.0, 0.00006, 1e-7,
                                 (0.1, -0.2, 0.3))

    def test_geometry_and_outward_winding(self):
        vertices, normals, faces = sphere_mesh(self.document, 12, 6)
        center = self.document["state"]["center_m"]
        radius = self.document["state"]["radius_m"]
        self.assertEqual(len(vertices), 2 + 12*5)
        self.assertEqual(len(faces), 2*12*5)
        for vertex, normal in zip(vertices, normals):
            self.assertAlmostEqual(math.dist(vertex, center), radius, places=14)
            self.assertAlmostEqual(math.sqrt(sum(x*x for x in normal)), 1, places=14)
            for i in range(3):
                self.assertAlmostEqual(vertex[i], center[i]+radius*normal[i], places=14)
        for face in faces:
            self.assertEqual(len(set(face)), 3)
            a, b, c = [vertices[i-1] for i in face]
            u, v = [b[i]-a[i] for i in range(3)], [c[i]-a[i] for i in range(3)]
            cross = (u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0])
            self.assertGreater(sum(cross[i]*(a[i]-center[i]) for i in range(3)), 0)
        edges = Counter(tuple(sorted((face[i], face[(i+1) % 3])))
                        for face in faces for i in range(3))
        self.assertTrue(all(count == 2 for count in edges.values()))
        self.assertEqual(len(vertices) - len(edges) + len(faces), 2)

    def test_invalid_inputs(self):
        for document in ({}, {"schema": "artifactphenomena.ideal-cavity-state.v1",
                              "state": {"center_m": [0, 0, 0], "radius_m": 0}}):
            with self.assertRaises(ValueError):
                sphere_mesh(document)
        with self.assertRaises(ValueError):
            sphere_mesh(self.document, 2, 6)

    def test_cli_pipeline(self):
        command = [sys.executable, "-m", "tools.bubble_mesh", "--segments", "8", "--rings", "4"]
        result = subprocess.run(command, input=json.dumps(self.document),
                                capture_output=True, text=True, check=True)
        lines = result.stdout.splitlines()
        self.assertEqual(sum(line.startswith("v ") for line in lines), 26)
        self.assertEqual(sum(line.startswith("vn ") for line in lines), 26)
        self.assertEqual(sum(line.startswith("f ") for line in lines), 48)
        invalid = subprocess.run(command, input="{}", capture_output=True, text=True)
        self.assertNotEqual(invalid.returncode, 0)
        self.assertEqual(invalid.stdout, "")


if __name__ == "__main__":
    unittest.main()
