#!/usr/bin/env python3
"""Cross-check generated website JSON values against the checked-in result CSVs."""

import csv
import json
import math
import random
import re
from collections import defaultdict
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "docs" / "data"
BENCHMARK_FILES = (
    "results/all_v5.csv",
    "results/livejournal_prdelta_scaling.csv",
    "results/heldout.csv",
)
ROUTERS = ("L3-measured", "L3-spec", "L3-v3")
EXPECTED_GMEANS = {
    ("in-sample", "L3-v3"): 1.04,
    ("in-sample", "L3-measured"): 1.15,
    ("in-sample", "L3-spec"): 1.57,
    ("held-out", "L3-v3"): 1.03,
    ("held-out", "L3-measured"): 1.20,
    ("held-out", "L3-spec"): 1.39,
}
BENCHMARK_LITERAL_PATTERN = re.compile(
    r"(?<![A-Za-z0-9_])(?P<number>\d+\.\d+|\.\d+)(?:\s*(?:x|ms|GB/s|%))?",
    re.IGNORECASE,
)
LITERAL_ALLOWLIST = {
    ("docs/index.html", "0.16"): "Pinned KaTeX CDN version.",
    ("docs/index.html", "0.1"): "Average-degree input step.",
    ("docs/index.html", "0.01"): "Logarithmic skew-slider step.",
    ("docs/index.html", "1.0"): "Definition of the regret lower bound.",
    ("docs/index.html", "7.9"): "Pinned D3 CDN version.",
    ("docs/index.html", "3.2"): "Pinned Scrollama CDN version.",
    ("docs/js/app.js", "0.85"): "PageRank damping parameter in the teaching simulation.",
    ("docs/js/app.js", "1.0"): "Sequential baseline speedup and regret lower-bound text.",
    ("docs/js/app.js", ".2"): "D3 number-format precision.",
    ("docs/js/app.js", ".1"): "D3 number-format precision.",
    ("docs/js/app.js", "1.25"): "SVG text line-height multiplier.",
    ("docs/js/app.js", "0.13"): "Illustrative chart band padding.",
    ("docs/js/app.js", "1.5"): "SVG stroke width.",
    ("docs/js/app.js", "1.2"): "SVG text line-height multiplier.",
    ("docs/js/app.js", "1.12"): "Chart-axis padding factor.",
    ("docs/js/app.js", "0.4"): "Chart opacity setting.",
    ("docs/js/app.js", "0.65"): "Chart opacity setting.",
    ("docs/js/app.js", "0.3"): "Illustrative chart band padding.",
    ("docs/js/app.js", "1.18"): "Chart-axis padding factor.",
    ("docs/js/app.js", "1.08"): "Chart-axis padding factor.",
    ("docs/js/app.js", "2.5"): "SVG stroke width.",
    ("docs/js/app.js", ".3"): "D3 number-format precision.",
    ("docs/js/app.js", "1.15"): "Chart-axis padding factor.",
    ("docs/js/app.js", "0.28"): "Illustrative chart band padding.",
    ("docs/js/app.js", "0.1"): "Chart opacity setting.",
    ("docs/js/app.js", "0.58"): "Scrollama step offset.",
    ("docs/js/router.js", "6.0"): "Average-degree classification threshold from SelectorParams.",
    ("docs/js/router.js", "16.0"): "Uniform-skew classification threshold from SelectorParams.",
    ("docs/js/router.js", "2.0"): "Near-regular split threshold from SelectorParams.",
    ("docs/js/router.js", "64.0"): "Skewed classification threshold from SelectorParams.",
    ("docs/js/router.js", "0.05"): "Hybrid threshold default from SelectorParams.",
    ("docs/js/teaching.js", "0.25"): "Illustrative edge fade opacity.",
    ("docs/js/teaching.js", "0.65"): "SVG chart label placement multiplier.",
    ("docs/js/teaching.js", ".2"): "D3 number-format precision.",
    ("docs/js/teaching.js", ".0"): "D3 number-format precision.",
}


def read_passing(relative_path):
    with (ROOT / relative_path).open(newline="", encoding="utf-8") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames:
            raise ValueError(f"{relative_path}: missing CSV header")
        required = {"graph", "algo", "threads", "layer", "gate"}
        missing = required - set(reader.fieldnames)
        if missing:
            raise ValueError(f"{relative_path}: missing columns {sorted(missing)}")
        return [row for row in reader if row.get("gate") == "PASS"]


def read_json(name):
    path = DATA / name
    with path.open(encoding="utf-8") as stream:
        result = json.load(stream)
    if not result.get("source"):
        raise ValueError(f"{name}: missing source provenance")
    return result


def close(actual, expected):
    return math.isclose(actual, expected, rel_tol=1e-9, abs_tol=1e-9)


def check_documented_literals():
    failures = []
    files = [ROOT / "docs" / "index.html", *sorted((ROOT / "docs" / "js").glob("*.js"))]
    print("Documented decimal-literal allow-list:")
    for (relative_path, literal), reason in sorted(LITERAL_ALLOWLIST.items()):
        print(f"  - {relative_path}: {literal} — {reason}")

    for path in files:
        relative_path = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8")
        for line_number, line in enumerate(text.splitlines(), 1):
            for match in BENCHMARK_LITERAL_PATTERN.finditer(line):
                literal = match.group("number")
                if (relative_path, literal) not in LITERAL_ALLOWLIST:
                    failures.append(
                        f"unapproved decimal literal {literal} at "
                        f"{relative_path}:{line_number}"
                    )
    if failures:
        print("FAIL: unapproved decimal literals found:")
        for failure in failures:
            print(f"  - {failure}")
        return False
    print("PASS: all decimal literals are documented illustrative or configuration values")
    return True


def main():
    failures = []
    if not check_documented_literals():
        failures.append("unapproved decimal literals found in website source")

    json_names = (
        "scaling.json",
        "ablation.json",
        "router.json",
        "weak.json",
        "hardware.json",
        "variability.json",
        "meta.json",
    )
    loaded = {name: read_json(name) for name in json_names}
    print(f"PASS: all {len(json_names)} JSON files exist and carry source provenance")

    source_rows = []
    for relative_path in BENCHMARK_FILES:
        rows = read_passing(relative_path)
        if relative_path == "results/all_v5.csv":
            rows = [
                row
                for row in rows
                if not (
                    row["graph"] == "data/soc-LiveJournal1.txt"
                    and row["algo"] == "prdelta"
                )
            ]
        source_rows.extend(rows)

    scaling = loaded["scaling.json"]["records"]
    speedup_checks = []
    for record in scaling:
        for layer, candidate in record["candidates"].items():
            speedup_checks.append((record, layer, candidate))
    if len(speedup_checks) < 5:
        raise ValueError("scaling.json has fewer than five candidates to verify")

    rng = random.Random(20261206)
    for record, layer, candidate in rng.sample(speedup_checks, 5):
        matching = [
            row
            for row in source_rows
            if row["graph"] == record["graph"]
            and row["algo"] == record["algorithm"]
            and int(row["threads"]) == record["threads"]
            and row["layer"] == layer
        ]
        if not matching:
            failures.append(
                f"speedup source row missing: {record['graph']} {record['algorithm']} "
                f"p={record['threads']} {layer}"
            )
            continue
        expected = min(matching, key=lambda row: float(row["min_ms"]))
        expected_speedup = float(expected["seq_ms"]) / float(expected["min_ms"])
        expected_efficiency = expected_speedup / record["threads"]
        if (
            candidate["config"] != expected["config"]
            or not close(candidate["min_ms"], float(expected["min_ms"]))
            or not close(candidate["speedup"], expected_speedup)
            or not close(candidate["efficiency"], expected_efficiency)
        ):
            failures.append(
                f"speedup mismatch: {record['graph']} {record['algorithm']} "
                f"p={record['threads']} {layer}"
            )
    if not failures:
        print("PASS: five sampled speedups and efficiencies recompute from CSV rows")

    router_rows = [
        row for row in source_rows if row["layer"] in ROUTERS
    ]
    router_json_records = {
        (row["graph"], row["algorithm"], row["threads"]): row
        for row in loaded["router.json"]["records"]
    }
    router_samples = rng.sample(router_rows, min(5, len(router_rows)))
    for row in router_samples:
        key = row["graph"], row["algo"], int(row["threads"])
        record = router_json_records.get(key)
        if record is None:
            failures.append(f"router JSON group missing: {key}")
            continue
        pick = next(
            (item for item in record["picks"] if item["router"] == row["layer"]),
            None,
        )
        if pick is None:
            failures.append(f"router pick missing: {key} {row['layer']}")
            continue
        recomputed = float(row["min_ms"]) / float(row["oracle_ms"])
        if (
            pick["config"] != row["config"]
            or not close(pick["regret"], float(row["regret"]))
            or not math.isclose(pick["regret"], recomputed, rel_tol=1e-5)
        ):
            failures.append(f"regret mismatch: {key} {row['layer']}")
    if router_samples and not any("regret mismatch" in failure for failure in failures):
        print(f"PASS: {len(router_samples)} sampled router regrets recompute from CSV rows")

    coverage = defaultdict(set)
    for row in source_rows:
        if row["layer"] in ("L1", "L2"):
            coverage[(row["graph"], row["algo"])].add(int(row["threads"]))
    expected_coverage = {
        (record["graph"], record["algorithm"]): set()
        for record in loaded["scaling.json"]["records"]
    }
    for record in loaded["scaling.json"]["records"]:
        expected_coverage[(record["graph"], record["algorithm"])].add(
            record["threads"]
        )
    if dict(coverage) != expected_coverage:
        failures.append("scaling coverage does not match PASS rows in the source CSVs")
    missing = {
        key: sorted(set((1, 2, 4, 8)) - counts)
        for key, counts in coverage.items()
        if set((1, 2, 4, 8)) - counts
    }
    if dict(coverage) == expected_coverage:
        print("PASS: scaling JSON coverage exactly matches the PASS rows in CSVs")
        if missing:
            print("  Thread counts absent from source CSVs:")
            for (graph, algorithm), counts in sorted(missing.items()):
                print(f"  - {graph} / {algorithm}: p={counts}")
        else:
            print("  Every graph/algorithm has p=1,2,4,8.")

    aggregates = loaded["router.json"]["aggregates"]
    for (dataset, router), target in EXPECTED_GMEANS.items():
        actual = aggregates.get(dataset, {}).get(router, {}).get("geomean_regret")
        if actual is None or abs(actual - target) > 0.05:
            failures.append(
                f"{dataset} {router} geomean {actual!r} is not about {target}"
            )
    if not any("geomean" in failure for failure in failures):
        print("PASS: all six router geometric means are within 0.05 of the published values")

    if failures:
        print("FAIL:")
        for failure in failures:
            print(f"  - {failure}")
        raise SystemExit(1)
    print("PASS: site number validation complete")


if __name__ == "__main__":
    main()
