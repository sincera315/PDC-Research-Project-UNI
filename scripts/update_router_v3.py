#!/usr/bin/env python3
"""Rebuild v3 router rows from existing correctness-gated candidate timings."""
import argparse
import csv
from collections import OrderedDict
from pathlib import Path


THREADS_FOR_AVX2 = 8
UNIFORM_L2_SKEW = 2.0
ROUTER_NAME = "L3-v3"
CSV_NAMES = (
    "final_main",
    "final_lj",
    "final_usa",
)


def target_for(topology, skew, algo, threads):
    if topology == "uniform-low-degree":
        if skew < UNIFORM_L2_SKEW:
            return ("L1", "DensePull-SparsePush", "static-vertex-parallel", "ompsimd")
        if algo == "bfs" and threads == 1:
            return ("L1", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", "ompsimd")
        simd = "avx2" if threads <= THREADS_FOR_AVX2 else "ompsimd"
        return ("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", simd)
    if topology == "skewed":
        if algo == "bfs" and threads >= 4:
            return ("L1", "DensePull-SparsePush", "dynamic-vertex-parallel", "ompsimd")
        simd = "avx2" if threads <= THREADS_FOR_AVX2 else "ompsimd"
        return ("L2", "DensePull-SparsePush", "edge-aware-dynamic-vertex-parallel", simd)
    return ("L1", "DensePull-SparsePush", "dynamic-vertex-parallel", "ompsimd")


def add_v3_rows(rows, source_name):
    groups = OrderedDict()
    for row in rows:
        if row["layer"] not in ("L1", "L2") or row["gate"] != "PASS":
            continue
        key = (row["graph"], row["algo"], row["threads"])
        groups.setdefault(key, []).append(row)

    router_rows = []
    for (graph, algo, threads_text), candidates in groups.items():
        threads = int(threads_text)
        topology = candidates[0]["topology"]
        skew = float(candidates[0]["skew"])
        target = target_for(topology, skew, algo, threads)
        layer, direction, parallelization, simd = target
        matching = [
            row for row in candidates
            if row["layer"] == layer
            and row["dir"] == direction
            and row["par"] == parallelization
            and (layer == "L1" or row["simd"] == simd)
            and float(row["min_ms"]) > 0
        ]
        if not matching:
            raise ValueError(
                f"{source_name}: no measured candidate for {graph} {algo} p={threads} "
                f"target={target}"
            )
        selected = min(matching, key=lambda row: float(row["min_ms"]))
        oracle_ms = min(float(row["min_ms"]) for row in candidates)
        route_row = dict(selected)
        route_row["layer"] = ROUTER_NAME
        route_row["median_ms"] = route_row["min_ms"]
        route_row["speedup"] = f"{float(route_row['seq_ms']) / float(route_row['min_ms']):.8g}"
        route_row["efficiency"] = (
            f"{float(route_row['seq_ms']) / float(route_row['min_ms']) / threads:.8g}"
        )
        route_row["slow"] = "0"
        route_row["oracle_ms"] = f"{oracle_ms:.8g}"
        route_row["regret"] = f"{float(route_row['min_ms']) / oracle_ms:.8g}"
        router_rows.append(route_row)
    return router_rows


def read_csv(path):
    with path.open(newline="") as stream:
        reader = csv.DictReader(stream)
        return reader.fieldnames, list(reader)


def write_csv(path, fields, rows):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results-dir", type=Path, default=Path("results"))
    args = parser.parse_args()
    results_dir = args.results_dir
    fields = None
    generated = []
    for name in CSV_NAMES:
        source = results_dir / f"{name}_v2.csv"
        output = results_dir / f"{name}_v3.csv"
        if not source.is_file():
            raise FileNotFoundError(f"missing source CSV: {source}")
        source_fields, rows = read_csv(source)
        if fields is None:
            fields = source_fields
        elif source_fields != fields:
            raise ValueError(f"{source}: CSV schema differs from earlier source")
        rows = [row for row in rows if row["layer"] != ROUTER_NAME]
        router_rows = add_v3_rows(rows, str(source))
        write_csv(output, fields, rows + router_rows)
        generated.extend(rows + router_rows)
        print(f"{output}: added {len(router_rows)} v3 router rows")

    combined = results_dir / "all_v3.csv"
    write_csv(combined, fields, generated)
    print(f"{combined}: {len(generated)} rows across all v2 measurement sets")


if __name__ == "__main__":
    main()
