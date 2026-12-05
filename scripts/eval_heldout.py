#!/usr/bin/env python3
"""Summarize held-out router regrets from a bench_suite CSV."""

# Router v3 thresholds were frozen before held-out evaluation; this script does not tune them.
import argparse
import csv
import math
from pathlib import Path
import sys


ROUTERS = ("L3-measured", "L3-spec", "L3-v3")
REQUIRED_COLUMNS = {
    "graph", "algo", "threads", "layer", "config", "min_ms", "median_ms",
    "regret", "oracle_ms",
}
DEFAULT_SUMMARY = Path(__file__).resolve().parents[1] / "results" / "heldout_summary.md"


def markdown_cell(value):
    return str(value).replace("|", r"\|")


def regret_stats(values):
    if not values:
        return None
    regrets = [value for value, _ in values]
    return {
        "cases": len(regrets),
        "geomean": math.exp(math.fsum(math.log(value) for value in regrets) / len(regrets)),
        "worst": max(regrets),
    }


def format_stats(stats):
    if stats is None:
        return "0 | — | —"
    return f'{stats["cases"]} | {stats["geomean"]:.6f} | {stats["worst"]:.6f}'


def build_summary(csv_path):
    router_rows = {}
    with open(csv_path, newline="") as source:
        reader = csv.DictReader(source)
        missing = REQUIRED_COLUMNS - set(reader.fieldnames or ())
        if missing:
            raise ValueError(f"CSV is missing required columns: {', '.join(sorted(missing))}")
        for row in reader:
            router = row["layer"].strip()
            if router not in ROUTERS:
                continue
            raw_regret = row["regret"].strip()
            if not raw_regret:
                raise ValueError(f"{router} row has an empty regret value")
            regret = float(raw_regret)
            if not math.isfinite(regret) or regret <= 0:
                raise ValueError(f"{router} row has invalid regret: {raw_regret}")
            key = (row["graph"].strip(), row["algo"].strip(), int(row["threads"]), router)
            if key in router_rows:
                raise ValueError(f"duplicate router row for {key}")
            router_rows[key] = (regret, raw_regret)

    if not router_rows:
        raise ValueError("CSV contains no L3-measured, L3-spec, or L3-v3 rows")

    case_keys = sorted(
        {(graph, algo, threads) for graph, algo, threads, _ in router_rows},
        key=lambda case: (case[0], case[1], case[2]),
    )
    lines = [
        "# Held-out evaluation",
        "",
        "**held-out (thresholds not tuned on these graphs)**",
        "",
        "## Per-case regret",
        "",
        "| Graph | Algorithm | Threads | L3-measured | L3-spec | L3-v3 |",
        "|---|---|---:|---:|---:|---:|",
    ]
    for graph, algo, threads in case_keys:
        values = []
        for router in ROUTERS:
            item = router_rows.get((graph, algo, threads, router))
            values.append(item[1] if item else "—")
        lines.append(
            f"| {markdown_cell(graph)} | {markdown_cell(algo)} | {threads} | "
            + " | ".join(values)
            + " |"
        )

    groups = sorted({(graph, algo) for graph, algo, _ in case_keys})
    group_stats = {}
    lines.extend([
        "",
        "## Per-graph and algorithm aggregates",
        "",
        "| Graph | Algorithm | Router | Cases | Geometric-mean regret | Worst regret |",
        "|---|---|---|---:|---:|---:|",
    ])
    for graph, algo in groups:
        for router in ROUTERS:
            values = [
                router_rows[(graph, algo, threads, router)]
                for case_graph, case_algo, threads in case_keys
                if case_graph == graph and case_algo == algo
                and (graph, algo, threads, router) in router_rows
            ]
            stats = regret_stats(values)
            group_stats[(graph, algo, router)] = stats
            cells = format_stats(stats).split(" | ")
            lines.append(
                f"| {markdown_cell(graph)} | {markdown_cell(algo)} | {router} | "
                + " | ".join(cells)
                + " |"
            )

    lines.extend([
        "",
        "## Overall router aggregates",
        "",
        "| Router | Cases | Geometric-mean regret | Worst regret |",
        "|---|---:|---:|---:|",
    ])
    for router in ROUTERS:
        values = [value for key, value in router_rows.items() if key[3] == router]
        stats = regret_stats(values)
        lines.append(f"| {router} | {format_stats(stats)} |")

    lines.extend(["", "## v3 comparison notes", ""])
    for graph, algo in groups:
        for other in ("L3-measured", "L3-spec"):
            paired = [
                (router_rows[(graph, algo, threads, "L3-v3")][0],
                 router_rows[(graph, algo, threads, other)][0])
                for case_graph, case_algo, threads in case_keys
                if case_graph == graph and case_algo == algo
                and (graph, algo, threads, "L3-v3") in router_rows
                and (graph, algo, threads, other) in router_rows
            ]
            if not paired:
                continue
            worse = sum(v3 > comparison for v3, comparison in paired)
            v3_stats = group_stats[(graph, algo, "L3-v3")]
            other_stats = group_stats[(graph, algo, other)]
            gm_relation = "higher" if v3_stats["geomean"] > other_stats["geomean"] else "not higher"
            lines.append(
                f"- {markdown_cell(graph)} / {markdown_cell(algo)}: L3-v3 had higher regret than "
                f"{other} in {worse}/{len(paired)} shared thread cases; its group geometric-mean "
                f"regret was {v3_stats['geomean']:.6f}, {gm_relation} than "
                f"{other} ({other_stats['geomean']:.6f})."
            )

    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", help="bench_suite CSV from held-out graphs")
    parser.add_argument("--summary", type=Path, default=DEFAULT_SUMMARY,
                        help=f"Markdown output path (default: {DEFAULT_SUMMARY})")
    args = parser.parse_args(argv)
    try:
        report = build_summary(args.csv)
        args.summary.parent.mkdir(parents=True, exist_ok=True)
        args.summary.write_text(report)
    except (OSError, csv.Error, ValueError) as error:
        print(f"eval_heldout.py: {error}", file=sys.stderr)
        return 2
    print(report, end="")
    print(f"\nSummary written to {args.summary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
