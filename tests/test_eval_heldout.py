#!/usr/bin/env python3
import csv
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "eval_heldout.py"
FIELDS = [
    "graph", "n", "m", "avg_deg", "max_deg", "skew", "topology", "algo",
    "layer", "config", "dir", "par", "simd", "threads", "min_ms", "median_ms",
    "seq_ms", "speedup", "efficiency", "gate", "slow", "oracle_ms", "regret",
]


class HeldoutEvaluationTest(unittest.TestCase):
    def test_known_regrets_are_reported_and_saved(self):
        test_rows = [
            (1, "L3-measured", "1.0"),
            (1, "L3-spec", "2.0"),
            (1, "L3-v3", "1.5"),
            (2, "L3-measured", "1.5"),
            (2, "L3-spec", "1.0"),
            (2, "L3-v3", "2.0"),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            csv_path = Path(tmp) / "heldout.csv"
            summary_path = Path(tmp) / "summary.md"
            with csv_path.open("w", newline="") as output:
                writer = csv.DictWriter(output, fieldnames=FIELDS)
                writer.writeheader()
                for threads, router, regret in test_rows:
                    writer.writerow({
                        "graph": "road.gr", "algo": "bfs", "threads": threads,
                        "layer": router, "config": "test", "min_ms": "1",
                        "median_ms": "1", "oracle_ms": "1", "regret": regret,
                    })

            result = subprocess.run(
                [sys.executable, str(SCRIPT), str(csv_path), "--summary", str(summary_path)],
                check=False, capture_output=True, text=True,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("held-out (thresholds not tuned on these graphs)", result.stdout)
            self.assertIn("| road.gr | bfs | 1 | 1.0 | 2.0 | 1.5 |", result.stdout)
            self.assertIn("| L3-measured | 2 | 1.224745 | 1.500000 |", result.stdout)
            self.assertIn("| L3-spec | 2 | 1.414214 | 2.000000 |", result.stdout)
            self.assertIn("| L3-v3 | 2 | 1.732051 | 2.000000 |", result.stdout)
            self.assertIn("L3-v3 had higher regret than L3-measured in 2/2 shared thread cases", result.stdout)
            self.assertIn("L3-v3 had higher regret than L3-spec in 1/2 shared thread cases", result.stdout)
            report_end = result.stdout.index("\nSummary written to ")
            self.assertEqual(summary_path.read_text(), result.stdout[:report_end])


if __name__ == "__main__":
    unittest.main()
