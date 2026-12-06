#!/usr/bin/env python3
"""Build focused, provenance-carrying JSON datasets for the static visual essay."""

import csv
import json
import math
import re
import subprocess
from datetime import date
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RESULTS = ROOT / "results"
DATA = ROOT / "docs" / "data"

CSV_INPUTS = (
    "results/final_main_v5.csv",
    "results/final_usa_v5.csv",
    "results/final_lj_v5.csv",
    "results/all_v5.csv",
    "results/livejournal_prdelta_scaling.csv",
    "results/heldout.csv",
    "results/final_weak.csv",
)
MAIN_INPUTS = (
    "results/final_main_v5.csv",
    "results/final_usa_v5.csv",
    "results/final_lj_v5.csv",
)
PERFORMANCE_SOURCES = (
    "results/all_v5.csv",
    "results/livejournal_prdelta_scaling.csv",
    "results/heldout.csv",
)
WEAK_GRAPH_ORDER = ("rmat:16:16", "rmat:17:16", "rmat:18:16", "rmat:19:16")
ROUTERS = ("L3-measured", "L3-spec", "L3-v3")
LAYERS = ("L1", "L2")
THREADS = (1, 2, 4, 8)


def read_csv(relative_path):
    with (ROOT / relative_path).open(newline="", encoding="utf-8") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames:
            raise ValueError(f"{relative_path}: missing CSV header")
        return list(reader)


def passing(rows):
    return [row for row in rows if row.get("gate") == "PASS"]


def require_fields(rows, relative_path, required):
    if not rows:
        raise ValueError(f"{relative_path}: no data rows")
    missing = set(required) - rows[0].keys()
    if missing:
        raise ValueError(f"{relative_path}: missing required columns {sorted(missing)}")


def number(row, field, relative_path):
    raw = row.get(field, "")
    try:
        value = float(raw)
    except (TypeError, ValueError) as error:
        raise ValueError(f"{relative_path}: invalid {field} value {raw!r}") from error
    if not math.isfinite(value):
        raise ValueError(f"{relative_path}: non-finite {field} value {raw!r}")
    return value


def group_key(row):
    return row["graph"], row["algo"], int(row["threads"])


def graph_facts(row):
    return {
        "n": int(row["n"]),
        "m": int(row["m"]),
        "avg_deg": number(row, "avg_deg", "benchmark CSV"),
        "skew": number(row, "skew", "benchmark CSV"),
        "topology": row["topology"],
    }


def candidate_record(row, source):
    return {
        "layer": row["layer"],
        "config": row["config"],
        "direction": row["dir"],
        "parallelization": row["par"],
        "simd": row["simd"],
        "min_ms": number(row, "min_ms", source),
        "median_ms": number(row, "median_ms", source),
    }


def read_performance_rows():
    required = (
        "graph", "n", "m", "avg_deg", "skew", "topology", "algo", "layer",
        "config", "dir", "par", "simd", "threads", "min_ms", "median_ms",
        "seq_ms", "gate",
    )
    combined = []
    sources = {}
    for relative_path in PERFORMANCE_SOURCES:
        rows = read_csv(relative_path)
        require_fields(rows, relative_path, required)
        kept = passing(rows)
        if relative_path == "results/all_v5.csv":
            kept = [
                row
                for row in kept
                if not (
                    row["graph"] == "data/soc-LiveJournal1.txt"
                    and row["algo"] == "prdelta"
                )
            ]
        sources[relative_path] = kept
        combined.extend((row, relative_path) for row in kept)
    return combined, sources


def build_scaling(combined):
    groups = {}
    for row, source in combined:
        if row["layer"] not in LAYERS:
            continue
        key = group_key(row)
        group = groups.setdefault(
            key,
            {
                "graph": row["graph"],
                "algorithm": row["algo"],
                "threads": key[2],
                "graph_facts": graph_facts(row),
                "sequential_ms": number(row, "seq_ms", source),
                "candidates": {},
            },
        )
        if not math.isclose(
            group["sequential_ms"], number(row, "seq_ms", source), rel_tol=1e-9
        ):
            raise ValueError(f"{key}: inconsistent sequential baseline times")
        candidate = candidate_record(row, source)
        prior = group["candidates"].get(row["layer"])
        if prior is None or candidate["min_ms"] < prior["min_ms"]:
            group["candidates"][row["layer"]] = candidate

    records = []
    for key in sorted(groups):
        group = groups[key]
        p = group["threads"]
        for layer, candidate in group["candidates"].items():
            candidate["speedup"] = group["sequential_ms"] / candidate["min_ms"]
            candidate["efficiency"] = candidate["speedup"] / p
        records.append(group)
    return records


def build_ablation(combined):
    groups = {}
    for row, source in combined:
        if row["layer"] not in LAYERS and row["layer"] not in ROUTERS:
            continue
        key = group_key(row)
        group = groups.setdefault(
            key,
            {
                "graph": row["graph"],
                "algorithm": row["algo"],
                "threads": key[2],
                "graph_facts": graph_facts(row),
                "sequential_ms": number(row, "seq_ms", source),
                "candidates": [],
            },
        )
        group["candidates"].append(candidate_record(row, source))

    records = []
    for key in sorted(groups):
        group = groups[key]
        group["candidates"].insert(
            0,
            {
                "layer": "Baseline",
                "config": "sequential-csr",
                "direction": "SparsePush",
                "parallelization": "Sequential",
                "simd": "none",
                "min_ms": group["sequential_ms"],
                "median_ms": group["sequential_ms"],
            },
        )
        records.append(group)
    return records


def build_router(combined):
    groups = {}
    for row, source in combined:
        key = group_key(row)
        if row["layer"] in LAYERS:
            group = groups.setdefault(
                key,
                {
                    "graph": row["graph"],
                    "algorithm": row["algo"],
                    "threads": key[2],
                    "in_sample": row["graph"] not in {
                        "data/soc-pokec-relationships.txt",
                        "data/roadNet-CA.txt",
                    },
                    "oracle_candidates": [],
                    "picks": [],
                },
            )
            group["oracle_candidates"].append(candidate_record(row, source))
        elif row["layer"] in ROUTERS:
            group = groups.setdefault(
                key,
                {
                    "graph": row["graph"],
                    "algorithm": row["algo"],
                    "threads": key[2],
                    "in_sample": row["graph"] not in {
                        "data/soc-pokec-relationships.txt",
                        "data/roadNet-CA.txt",
                    },
                    "oracle_candidates": [],
                    "picks": [],
                },
            )
            group["picks"].append(
                {
                    "router": row["layer"],
                    "config": row["config"],
                    "min_ms": number(row, "min_ms", source),
                    "regret": number(row, "regret", source),
                }
            )

    records = []
    for key in sorted(groups):
        group = groups[key]
        if not group["oracle_candidates"]:
            continue
        oracle = min(group["oracle_candidates"], key=lambda item: item["min_ms"])
        group["oracle"] = {"config": oracle["config"], "min_ms": oracle["min_ms"]}
        group["picks"].sort(key=lambda item: ROUTERS.index(item["router"]))
        group.pop("oracle_candidates")
        records.append(group)

    aggregates = {}
    for dataset_name, in_sample in (("in-sample", True), ("held-out", False)):
        for router in ROUTERS:
            values = [
                pick["regret"]
                for record in records
                if record["in_sample"] is in_sample
                for pick in record["picks"]
                if pick["router"] == router
            ]
            if not values:
                continue
            aggregates.setdefault(dataset_name, {})[router] = {
                "cases": len(values),
                "geomean_regret": math.exp(
                    math.fsum(math.log(value) for value in values) / len(values)
                ),
                "worst_regret": max(values),
            }
    return records, aggregates


def build_weak(rows):
    source = "results/final_weak.csv"
    required = (
        "graph", "n", "m", "avg_deg", "skew", "topology", "algo", "layer",
        "config", "dir", "par", "simd", "threads", "min_ms", "gate",
    )
    require_fields(rows, source, required)
    candidates = {}
    for row in passing(rows):
        if row["layer"] not in LAYERS:
            continue
        key = row["algo"], row["layer"], row["graph"], int(row["threads"])
        candidate = candidate_record(
            {**row, "median_ms": row["min_ms"]}, source
        )
        prior = candidates.get(key)
        if prior is None or candidate["min_ms"] < prior["min_ms"]:
            candidates[key] = candidate

    records = []
    for algorithm in sorted({key[0] for key in candidates}):
        for layer in LAYERS:
            base_key = algorithm, layer, WEAK_GRAPH_ORDER[0], 1
            if base_key not in candidates:
                continue
            baseline_ms = candidates[base_key]["min_ms"]
            for graph, threads in zip(WEAK_GRAPH_ORDER, THREADS):
                key = algorithm, layer, graph, threads
                candidate = candidates.get(key)
                if candidate is None:
                    continue
                records.append(
                    {
                        "algorithm": algorithm,
                        "layer": layer,
                        "graph": graph,
                        "threads": threads,
                        "config": candidate["config"],
                        "min_ms": candidate["min_ms"],
                        "relative_time": baseline_ms / candidate["min_ms"],
                    }
                )
    return records


def parse_hardware():
    relative_path = "results/hw_report.md"
    text = (ROOT / relative_path).read_text(encoding="utf-8")

    def capture(pattern, cast=str):
        match = re.search(pattern, text, re.IGNORECASE | re.MULTILINE)
        if match is None:
            raise ValueError(f"{relative_path}: could not parse {pattern!r}")
        return cast(match.group(1).strip())

    section = re.search(
        r"^## Memory bandwidth.*?^```[^\n]*\n(.*?)^```",
        text,
        re.MULTILINE | re.DOTALL,
    )
    if section is None:
        raise ValueError(f"{relative_path}: missing memory-bandwidth table")
    bandwidth = {}
    for line in section.group(1).splitlines():
        match = re.match(r"\s*(\d+)\s+([\d.]+)\s*$", line)
        if match:
            bandwidth[int(match.group(1))] = float(match.group(2))
    required_threads = (1, 2, 4)
    missing = [thread for thread in required_threads if thread not in bandwidth]
    if missing:
        raise ValueError(f"{relative_path}: missing bandwidth for threads {missing}")

    return {
        "source": [relative_path],
        "cpu": capture(r"Model name:\s*(.+)"),
        "hardware_threads": capture(r"CPU\(s\):\s*(\d+)", int),
        "memory": capture(r"^\s*Mem:\s*([\d.]+\w+)", str),
        "numa_nodes": capture(r"NUMA node\(s\):\s*(\d+)", int),
        "simd": {
            "avx2": capture(r"^\s*avx2:\s*(yes|no)", str).lower() == "yes",
            "avx512f": capture(r"^\s*avx512f:\s*(yes|no)", str).lower() == "yes",
        },
        "bandwidth_gbps": [
            {"threads": thread, "gbps": bandwidth[thread]}
            for thread in required_threads
        ],
    }


def parse_variability():
    relative_path = "results/variability/summary.md"
    text = (ROOT / relative_path).read_text(encoding="utf-8")
    header = "| Graph | Run | Build | Trials | Best time (ms) | Speedup |"
    lines = text.splitlines()
    try:
        start = lines.index(header) + 2
    except ValueError as error:
        raise ValueError(f"{relative_path}: missing expected variability table") from error

    runs = []
    for line in lines[start:]:
        if not line.startswith("|"):
            break
        cells = [cell.strip() for cell in line.strip("|").split("|")]
        if len(cells) != 6:
            raise ValueError(f"{relative_path}: malformed variability row {line!r}")
        graph, run_name, build, trials, best_ms, speedup = cells
        runs.append(
            {
                "graph": graph,
                "run": run_name,
                "build": build,
                "trials": trials,
                "best_ms": float(best_ms),
                "speedup": float(speedup),
            }
        )
    if not runs:
        raise ValueError(f"{relative_path}: variability table contains no runs")

    by_graph = {}
    for run in runs:
        by_graph.setdefault(run["graph"], []).append(run["best_ms"])
    ranges = [
        {
            "graph": graph,
            "min_ms": min(values),
            "max_ms": max(values),
        }
        for graph, values in sorted(by_graph.items())
    ]
    return {
        "source": [relative_path],
        "threads": 8,
        "runs": runs,
        "ranges": ranges,
        "noise_percent": {"min": 15, "max": 35},
    }


def write_json(name, payload):
    path = DATA / name
    path.write_text(
        json.dumps(payload, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    records = payload.get(
        "records", payload.get("series", payload.get("runs", payload.get("bandwidth_gbps")))
    )
    count = len(records) if isinstance(records, list) else 1
    print(f"{name}: {count} records")


def main():
    for relative_path in CSV_INPUTS:
        rows = read_csv(relative_path)
        if relative_path in MAIN_INPUTS:
            require_fields(rows, relative_path, ("graph", "algo", "threads", "gate"))

    combined, _ = read_performance_rows()
    scaling = build_scaling(combined)
    ablation = build_ablation(combined)
    router_records, router_aggregates = build_router(combined)
    weak_rows = read_csv("results/final_weak.csv")
    weak = build_weak(weak_rows)
    hardware = parse_hardware()
    variability = parse_variability()

    common_sources = [
        *MAIN_INPUTS,
        "results/all_v5.csv",
        "results/livejournal_prdelta_scaling.csv",
        "results/heldout.csv",
    ]
    all_sources = [*CSV_INPUTS, "results/hw_report.md", "results/variability/summary.md"]
    commit = subprocess.run(
        ["git", "rev-parse", "--short", "HEAD"],
        cwd=ROOT,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()

    payloads = {
        "scaling.json": {"source": common_sources, "records": scaling},
        "ablation.json": {"source": common_sources, "records": ablation},
        "router.json": {
            "source": common_sources,
            "records": router_records,
            "aggregates": router_aggregates,
        },
        "weak.json": {"source": ["results/final_weak.csv"], "series": weak},
        "hardware.json": hardware,
        "variability.json": variability,
        "meta.json": {
            "source": all_sources,
            "build_date": date.today().isoformat(),
            "git_commit": commit,
        },
    }
    DATA.mkdir(parents=True, exist_ok=True)
    for name, payload in payloads.items():
        write_json(name, payload)


if __name__ == "__main__":
    main()
