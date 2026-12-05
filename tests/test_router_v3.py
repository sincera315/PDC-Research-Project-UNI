import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import update_router_v3


def candidate(layer, direction, parallelization, simd, min_ms):
    return {
        "graph": "grid:10:10",
        "topology": "uniform-low-degree",
        "skew": "1.0",
        "algo": "bfs",
        "threads": "1",
        "layer": layer,
        "dir": direction,
        "par": parallelization,
        "simd": simd,
        "min_ms": str(min_ms),
        "median_ms": str(min_ms),
        "seq_ms": "10",
        "speedup": "1",
        "efficiency": "1",
        "gate": "PASS",
        "slow": "0",
        "oracle_ms": "",
        "regret": "",
        "config": "candidate",
    }


class RouterV3Tests(unittest.TestCase):
    def test_uniform_policy_splits_grid_and_road(self):
        self.assertEqual(
            update_router_v3.target_for("uniform-low-degree", 1.0, "bfs", 8),
            ("L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd"),
        )
        self.assertEqual(
            update_router_v3.target_for("uniform-low-degree", 3.7, "bfs", 1),
            ("L1", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "ompsimd"),
        )
        self.assertEqual(
            update_router_v3.target_for("uniform-low-degree", 3.7, "bfs", 8),
            ("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "avx2"),
        )
        self.assertEqual(
            update_router_v3.target_for("uniform-low-degree", 3.7, "prdelta", 8),
            ("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "avx2"),
        )

    def test_regret_uses_selected_and_oracle_measurements(self):
        rows = [
            candidate("L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd", 2),
            candidate("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "avx2", 1),
        ]
        result = update_router_v3.add_v3_rows(rows, "fixture.csv")
        self.assertEqual(len(result), 1)
        self.assertEqual(result[0]["layer"], "L3-v3")
        self.assertEqual(result[0]["min_ms"], "2")
        self.assertEqual(float(result[0]["oracle_ms"]), 1.0)
        self.assertEqual(float(result[0]["regret"]), 2.0)


if __name__ == "__main__":
    unittest.main()
