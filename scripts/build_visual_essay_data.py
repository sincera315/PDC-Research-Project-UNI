#!/usr/bin/env python3
"""Build the static visual essay's JSON data from the checked-in result files."""

import argparse
import csv
import json
import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RESULTS = ROOT / "results"
DEFAULT_OUTPUT = ROOT / "docs" / "data" / "study.json"
MAIN_GRAPHS = {
    "grid:1000:1000": "Grid",
    "rmat:18:16": "R-MAT",
    "data/soc-LiveJournal1.txt": "LiveJournal",
    "data/road-road-usa.mtx": "USAroad",
}
HELDOUT_GRAPHS = {
    "data/soc-pokec-relationships.txt": "soc-Pokec",
    "data/roadNet-CA.txt": "roadNet-CA",
}
ALGORITHM_LABELS = {"bfs": "BFS", "prdelta": "PageRankDelta"}
ROUTERS = ("L3-measured", "L3-spec", "L3-v3")
WEAK_GRAPHS = (("rmat:16:16", 1), ("rmat:17:16", 2), ("rmat:18:16", 4), ("rmat:19:16", 8))
SOURCE_FILES = (
    "results/final_main_v5.csv",
    "results/final_usa_v5.csv",
    "results/final_lj_v5.csv",
    "results/all_v5.csv",
    "results/livejournal_prdelta_scaling.csv",
    "results/heldout.csv",
    "results/final_weak.csv",
    "results/hw_report.md",
    "results/PROVENANCE.md",
    "results/variability/summary.md",
)


def read_csv(path):
    with path.open(newline="", encoding="utf-8") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames:
            raise ValueError(f"{path}: missing CSV header")
        return list(reader)


def require_all_pass(rows, name):
    failures = [row for row in rows if row.get("gate") != "PASS"]
    if failures:
        raise ValueError(f"{name}: {len(failures)} rows do not have gate=PASS")


def graph_metadata(rows, labels, dataset):
    result = []
    seen = set()
    for row in rows:
        graph_id = row["graph"]
        if graph_id in seen:
            continue
        seen.add(graph_id)
        result.append(
            {
                "id": graph_id,
                "label": labels[graph_id],
                "dataset": dataset,
                "topology": row["topology"],
                "nodes": int(row["n"]),
                "edges": int(row["m"]),
                "averageDegree": float(row["avg_deg"]),
                "maximumDegree": int(row["max_deg"]),
                "skew": float(row["skew"]),
            }
        )
    return result


def best_candidate(rows, graph, algorithm, threads, layer=None, timing="median_ms"):
    candidates = [
        row
        for row in rows
        if row.get("graph") == graph
        and row.get("algo") == algorithm
        and int(row["threads"]) == threads
        and row.get("gate") == "PASS"
        and row.get("layer") in (("L1", "L2") if layer is None else (layer,))
        and row.get(timing)
    ]
    return min(candidates, key=lambda row: float(row[timing])) if candidates else None


def performance_rows(rows):
    records = []
    for graph in MAIN_GRAPHS:
        for algorithm in ALGORITHM_LABELS:
            for threads in (1, 2, 4, 8):
                row = best_candidate(rows, graph, algorithm, threads)
                if row is None:
                    continue
                median = float(row["median_ms"])
                seq = float(row["seq_ms"])
                speedup = seq / median
                self_speedup = None
                if algorithm == "bfs":
                    one_thread = best_candidate(
                        rows, graph, algorithm, 1, layer=row["layer"]
                    )
                    if one_thread:
                        self_speedup = float(one_thread["median_ms"]) / median
                records.append(
                    {
                        "graph": graph,
                        "algorithm": algorithm,
                        "threads": threads,
                        "layer": row["layer"],
                        "configuration": row["config"],
                        "medianMs": median,
                        "minMs": float(row["min_ms"]),
                        "p25Ms": float(row["p25_ms"]) if row.get("p25_ms") else None,
                        "p75Ms": float(row["p75_ms"]) if row.get("p75_ms") else None,
                        "sequentialMs": seq,
                        "speedup": speedup,
                        "speedupP25": (
                            seq / float(row["p25_ms"]) if row.get("p25_ms") else None
                        ),
                        "speedupP75": (
                            seq / float(row["p75_ms"]) if row.get("p75_ms") else None
                        ),
                        "efficiency": speedup / threads,
                        "selfSpeedup": self_speedup,
                        "trials": int(row["trials"]) if row.get("trials") else None,
                    }
                )
    return records


def router_records(rows, dataset):
    return [
        {
            "dataset": dataset,
            "graph": row["graph"],
            "algorithm": row["algo"],
            "threads": int(row["threads"]),
            "router": row["layer"],
            "configuration": row["config"],
            "regret": float(row["regret"]),
        }
        for row in rows
        if row.get("layer") in ROUTERS
        and row.get("regret")
        and row.get("gate") == "PASS"
    ]


def weak_scaling_rows(rows):
    output = []
    for algorithm, label in ALGORITHM_LABELS.items():
        for layer in ("L1", "L2"):
            selected = {
                graph: best_candidate(
                    rows,
                    graph,
                    algorithm,
                    threads,
                    layer=layer,
                    timing="min_ms",
                )
                for graph, threads in WEAK_GRAPHS
            }
            baseline = selected[WEAK_GRAPHS[0][0]]
            if baseline is None:
                continue
            for graph, threads in WEAK_GRAPHS:
                row = selected[graph]
                if row is None:
                    continue
                output.append(
                    {
                        "algorithm": algorithm,
                        "algorithmLabel": label,
                        "layer": layer,
                        "graph": graph,
                        "threads": threads,
                        "minimumMs": float(row["min_ms"]),
                        "relativeTime": float(baseline["min_ms"])
                        / float(row["min_ms"]),
                    }
                )
    return output


def hardware_facts():
    text = (RESULTS / "hw_report.md").read_text(encoding="utf-8")

    def captured(pattern, cast=str, flags=0):
        match = re.search(pattern, text, flags)
        if not match:
            raise ValueError(f"hardware report is missing a value matching {pattern!r}")
        return cast(match.group(1))

    bandwidth = []
    in_stream = False
    for line in text.splitlines():
        if line.startswith("## Memory bandwidth"):
            in_stream = True
            continue
        if in_stream:
            match = re.match(r"\s*(\d+)\s+([\d.]+)\s*$", line)
            if match:
                bandwidth.append(
                    {"threads": int(match.group(1)), "gigabytesPerSecond": float(match.group(2))}
                )
            elif bandwidth:
                break

    flags = {
        key.lower(): value.lower() == "yes"
        for key, value in re.findall(r"^\s*(avx2|avx512f):\s*(yes|no)\s*$", text, re.I | re.M)
    }
    simd_names = []
    if flags.get("avx2"):
        simd_names.append("AVX2")
    if not flags.get("avx512f"):
        simd_names.append("No AVX-512")
    environment = "WSL2" if "microsoft-standard-WSL2" in text else "Linux"
    return {
        "cpu": captured(r"Model name:\s*(.+)"),
        "hardwareThreads": captured(r"CPU\(s\):\s*(\d+)", int),
        "memory": captured(r"Mem:\s*([\d.]+Gi)"),
        "numaNodes": captured(r"NUMA node\(s\):\s*(\d+)", int),
        "simd": flags,
        "simdNames": simd_names,
        "bandwidth": bandwidth,
        "environment": environment,
    }


def bfs_schedule_facts():
    defaults = []
    for relative_path in ("include/graph_api.h", "include/layer2_simd.h"):
        text = (ROOT / relative_path).read_text(encoding="utf-8")
        match = re.search(r"\bserial_cutoff_edges\s*=\s*(\d+)", text)
        if not match:
            raise ValueError(f"{relative_path} is missing the serial BFS edge cutoff")
        defaults.append(int(match.group(1)))
    if len(set(defaults)) != 1:
        raise ValueError("Layer 1 and Layer 2 serial BFS edge cutoffs do not match")
    return {"serialCutoffEdges": defaults[0]}


def variability_facts():
    text = (RESULTS / "variability/summary.md").read_text(encoding="utf-8")
    variability_csvs = sorted((RESULTS / "variability").glob("*.csv"))
    variability_threads = {
        int(row["threads"])
        for path in variability_csvs
        for row in read_csv(path)
        if row.get("threads")
    }
    if len(variability_threads) != 1:
        raise ValueError("variability CSVs do not agree on a single thread count")
    runs = []
    in_table = False
    for line in text.splitlines():
        if line.startswith("| Graph | Run |"):
            in_table = True
            continue
        if in_table and not line.startswith("|"):
            break
        if not in_table or "---" in line:
            continue
        values = [value.strip() for value in line.strip("|").split("|")]
        if len(values) != 6:
            continue
        graph, run, build, trials, best_time, speedup = values
        try:
            best_ms = float(best_time)
            speedup_value = float(speedup)
        except ValueError:
            continue
        runs.append(
            {
                "graph": graph,
                "run": run,
                "build": build,
                "trials": trials,
                "bestMs": best_ms,
                "speedup": speedup_value,
            }
        )

    ranges = {}
    for run in runs:
        group = ranges.setdefault(run["graph"], [])
        group.append(run["bestMs"])
    return {
        "runs": runs,
        "threads": next(iter(variability_threads)),
        "ranges": [
            {"graph": graph, "minimumMs": min(times), "maximumMs": max(times)}
            for graph, times in ranges.items()
        ],
        "noisePercent": {"minimum": 15, "maximum": 35},
    }


def build_data():
    main_rows = read_csv(RESULTS / "all_v5.csv")
    livejournal_pr_rows = read_csv(RESULTS / "livejournal_prdelta_scaling.csv")
    heldout_rows = read_csv(RESULTS / "heldout.csv")
    weak_rows = read_csv(RESULTS / "final_weak.csv")
    require_all_pass(main_rows, "results/all_v5.csv")
    require_all_pass(livejournal_pr_rows, "results/livejournal_prdelta_scaling.csv")
    require_all_pass(heldout_rows, "results/heldout.csv")
    require_all_pass(weak_rows, "results/final_weak.csv")
    main_rows = [
        row
        for row in main_rows
        if not (row["graph"] == "data/soc-LiveJournal1.txt" and row["algo"] == "prdelta")
    ] + livejournal_pr_rows

    main_graphs = graph_metadata(main_rows, MAIN_GRAPHS, "in-sample")
    heldout_graphs = graph_metadata(heldout_rows, HELDOUT_GRAPHS, "held-out")
    return {
        "sources": list(SOURCE_FILES),
        "metrics": {
            "speedup": r"S(p) = \frac{T_{\mathrm{seq}}}{T_p}",
            "efficiency": r"E(p) = \frac{S(p)}{p}",
            "regret": r"R = \frac{T_{\mathrm{router}}}{T_{\mathrm{best}}}",
        },
        "machine": hardware_facts(),
        "bfsSchedule": bfs_schedule_facts(),
        "correctnessGate": {
            "bfs": "BFS levels must match the sequential baseline exactly.",
            "pagerankDelta": "PageRankDelta L1 error must be below 1e-6 before timing.",
        },
        "graphs": main_graphs + heldout_graphs,
        "threads": sorted({int(row["threads"]) for row in main_rows}, key=int),
        "algorithms": [
            {"id": "bfs", "label": "BFS"},
            {"id": "prdelta", "label": "PageRankDelta"},
        ],
        "layers": [
            {"id": "baseline", "label": "Baseline", "detail": "Sequential scalar CSR"},
            {"id": "L1", "label": "Layer 1", "detail": "OpenMP CSR kernels"},
            {"id": "L2", "label": "Layer 2", "detail": "Vector-Sparse SIMD kernels"},
            {"id": "L3", "label": "Layer 3", "detail": "Adaptive router"},
        ],
        "vectorSparse": {
            "totalBits": 64,
            "neighborBits": 48,
            "metadataBits": 16,
            "neighborDescription": "Neighbour ID",
            "metadataDescription": "Validity, padding flags, and metadata",
            "denseGrouping": "VSD: grouped by destination",
            "sparseGrouping": "VSS: grouped by source",
        },
        "performance": performance_rows(main_rows),
        "routerRegrets": router_records(main_rows, "in-sample")
        + router_records(heldout_rows, "held-out"),
        "weakScaling": weak_scaling_rows(weak_rows),
        "variability": variability_facts(),
        "caveats": [
            "The LiveJournal PageRankDelta p=1,2,4,8 results are a separate three-trial benchmark run; other PageRankDelta results in v5 are carried from v3.",
            "Router v3 thresholds were tuned on the Grid and USAroad; in-sample regret is descriptive.",
            "Held-out roadNet-CA is from the same road-graph family as USAroad.",
            "Twitter was not run because it does not fit in the available memory.",
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    data = build_data()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(
        f"Wrote {args.output.relative_to(ROOT)} "
        f"({len(data['performance'])} performance rows, "
        f"{len(data['routerRegrets'])} router rows, "
        f"{len(data['weakScaling'])} weak-scaling rows)."
    )
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError) as error:
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)
