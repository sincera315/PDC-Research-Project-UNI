import sys
import unittest
from pathlib import Path
import csv
import tempfile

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

    def test_default_cli_still_reads_v2_and_writes_v3(self):
        with tempfile.TemporaryDirectory() as tmp:
            results_dir = Path(tmp)
            for name in update_router_v3.CSV_NAMES:
                source = results_dir / f"{name}_v2.csv"
                with source.open("w", newline="") as stream:
                    writer = csv.DictWriter(stream, fieldnames=candidate(
                        "L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd", 2
                    ).keys())
                    writer.writeheader()
                    writer.writerow(candidate(
                        "L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd", 2
                    ))

            update_router_v3.main(["--results-dir", tmp])

            self.assertTrue((results_dir / "final_main_v3.csv").is_file())
            self.assertTrue((results_dir / "final_lj_v3.csv").is_file())
            self.assertTrue((results_dir / "final_usa_v3.csv").is_file())
            self.assertTrue((results_dir / "all_v3.csv").is_file())

    def test_named_inputs_and_suffix_preserve_new_measurement_statistics(self):
        with tempfile.TemporaryDirectory() as tmp:
            results_dir = Path(tmp)
            source = results_dir / "livejournal_bfs.csv"
            row = candidate("L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd", 2)
            row.update({"p25_ms": "1.5", "p75_ms": "2.5", "trials": "5", "median_ms": "2"})
            other = candidate("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "avx2", 1)
            other.update({"p25_ms": "0.8", "p75_ms": "1.2", "trials": "5", "median_ms": "1"})
            with source.open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=row.keys())
                writer.writeheader()
                writer.writerows((row, other))

            update_router_v3.main([
                "--results-dir", tmp, "--input", "final_lj=livejournal_bfs.csv", "--suffix", "v4",
            ])

            output = results_dir / "final_lj_v4.csv"
            self.assertTrue(output.is_file())
            with output.open(newline="") as stream:
                generated = [entry for entry in csv.DictReader(stream) if entry["layer"] == "L3-v3"]
            self.assertEqual(len(generated), 1)
            self.assertEqual(generated[0]["median_ms"], "2")
            self.assertEqual(generated[0]["p25_ms"], "1.5")
            self.assertEqual(generated[0]["p75_ms"], "2.5")
            self.assertEqual(generated[0]["trials"], "5")
            self.assertTrue((results_dir / "all_v4.csv").is_file())


if __name__ == "__main__":
    unittest.main()
