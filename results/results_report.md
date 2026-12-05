# Graph-kernel benchmark results

## Executive summary

This report compares sequential CSR baselines, OpenMP Layer 1 kernels, AVX2/OpenMP Vector-Sparse Layer 2 kernels, and the Layer 3 topology router for BFS and PageRankDelta. Candidate kernel outputs are checked against the sequential baseline before timings are recorded.

The strongest p=8 result is 8.48x for BFS on R-MAT against the sequential baseline. This is not parallel scaling alone: the sequential BFS does not switch direction, while the best Layer 1 hybrid does, so part of the gain comes from doing less work. The best Layer 1 timings scale by about 3.71x from p=1 to p=8; see the [R-MAT BFS self-relative plot](./figs_selfrel/selfrel_rmat_18_16_bfs.png). PageRankDelta speedup at p=8 ranges from 1.26x on the grid to 2.09x on USAroad. Performance is graph- and algorithm-dependent: some single-thread parallel runs are slower than the sequential baseline, and the best layer differs between graphs.

Router v3 separates near-regular grids from more irregular low-degree graphs using degree skew. Its geometric-mean regret is 1.034 over the 26 recorded graph/algorithm/thread cases, compared with 1.168 for the previous measured rule and 1.460 for the original specification rule. This is an **in-sample comparison**: the v3 split was motivated by the same grid and USAroad measurements used to calculate regret. It is not independent validation or evidence that the threshold generalizes to unseen graphs.

## System and methodology

The benchmark ran under WSL2 on a 12th Gen Intel Core i5-1235U system with 6 cores / 12 logical CPUs, GCC 11.4.0, AVX2, FMA, and BMI2. The recorded memory-bandwidth report measures 22.2, 25.8, 28.0, 27.4, and 27.7 GB/s at 1, 2, 4, 8, and 12 threads respectively. Full environment details are in [`hw_report.md`](./hw_report.md).

For each graph, algorithm, and thread count, the benchmark records correctness-gated candidate timings. The speedup in this report is the sequential baseline time divided by the best passing candidate time at that thread count. Router regret is the router-selected candidate time divided by the best passing candidate time; 1.0 is optimal. The v3 regeneration uses the existing v2 candidate timings and adds v3 router rows; it does not rerun candidate timings.

### Datasets and coverage

| Graph | Vertices | Directed arcs | Thread counts | Notes |
|---|---:|---:|---|---|
| Grid (`grid:1000:1000`) | 1,000,000 | 3,996,000 | 1, 2, 4, 8 | Synthetic regular low-degree graph. |
| R-MAT (`rmat:18:16`) | 262,144 | 3,939,201 | 1, 2, 4, 8 | Synthetic skewed graph; used for scale testing, not as a substitute for Twitter. |
| LiveJournal | 4,847,571 | 68,475,391 | 8 only | SNAP social graph; no thread-scaling curve is available. |
| USAroad | 23,947,347 | 57,708,624 | 1, 2, 4, 8 | Real symmetric road graph loaded from Matrix Market; focused profile only. |

The USAroad profile measures edge-aware configurations, uses AVX2 for Layer 2, and omits pure DensePull BFS because of the graph's high diameter and prohibitive runtime. It is a measured road graph, not the grid proxy.

Twitter was not run because it exceeds the available 15 GiB memory budget. The main v2 runs omit p=12 because those measurements were noisy. All measurements were collected under WSL2; virtualization, hybrid P/E cores, and system scheduling can add timing variability. The available CSVs do not provide confidence intervals, so small differences should not be over-interpreted.

## Performance results

Best recorded candidate speedups at p=8, relative to the sequential CSR baseline:

| Graph | BFS speedup | BFS best layer | PageRankDelta speedup | PageRankDelta best layer |
|---|---:|---|---:|---|
| Grid | 1.37x | Layer 1 | 1.26x | Layer 1 |
| R-MAT | 8.48x | Layer 1 | 1.67x | Layer 2 |
| LiveJournal | 5.37x | Layer 1 | 1.70x | Layer 2 |
| USAroad | 1.01x | Layer 2 | 2.09x | Layer 2 |

These are per-case oracle results (the best passing candidate among those measured), not a claim that the router always selects that candidate. There is also parallel overhead: for example, the best p=1 grid PageRankDelta and USAroad BFS candidates are slower than their sequential baselines. USAroad BFS is only marginally faster at p=8 in the measured candidates.

## Router v3

The prior uniform-low-degree category grouped the near-regular grid and USAroad even though their best layers differ. Router v3 keeps the existing topology category but applies a second decision using `max_degree / average_degree`:

- Skew below 2: Layer 1, hybrid direction, static vertex scheduling.
- Skew at least 2: Layer 2, hybrid direction, edge-aware scheduling, AVX2 up to 8 threads and OpenMP SIMD above 8 threads.
- Exception: irregular low-degree BFS at one thread uses Layer 1 edge-aware scheduling.
- Non-uniform-low-degree cases retain the previous measured rule.

The split is supported by the recorded grid skew (1.001) and USAroad skew (3.735). It is tuned on those observed graphs, so the resulting regret is descriptive/in-sample. Validate on additional held-out graph families before treating it as a general topology rule.

This exposes the original specification's uniform-low-degree contradiction for PageRankDelta: its uniform → Layer 2 rule is optimal on real USAroad (regret 1.0 at every measured thread count), but loses on the regular grid, where Layer 2 is 1.25–1.44x slower than the per-case oracle. Both graphs share the same coarse topology label, which is why v3 adds the skew split.

| Router | Cases | Geometric-mean regret | Worst regret |
|---|---:|---:|---:|
| Previous measured rule | 26 | 1.168x | 2.180x |
| Original spec rule | 26 | 1.460x | 3.492x |
| Router v3 | 26 | 1.034x | 1.559x |

Regret values are aggregated from `results/all_v3.csv`; the complete per-case route rows include the selected configuration, oracle time, and regret. USAroad's v3 regret is 1.0 in all eight cases because the threshold/exception is informed by that same dataset; it should not be presented as held-out performance.

## Tables, CSVs, and figures

Use the v3 CSVs for the router comparison and the v2 candidate measurements carried forward in those files:

| Results | Source CSV | Figures |
|---|---|---|
| Main grid and R-MAT scaling/ablations/router | [`final_main_v3.csv`](./final_main_v3.csv) | [`figs_main_v3/`](./figs_main_v3/) |
| LiveJournal scaling/ablations/router | [`final_lj_v3.csv`](./final_lj_v3.csv) | [`figs_lj_v3/`](./figs_lj_v3/) |
| USAroad scaling/ablations/router | [`final_usa_v3.csv`](./final_usa_v3.csv) | [`figs_usa_v3/`](./figs_usa_v3/) |
| Combined figures across all four recorded graph inputs | [`all_v3.csv`](./all_v3.csv) | [`figs_all_v3/`](./figs_all_v3/) |
| Self-relative thread scaling | Existing Layer 1/Layer 2 candidates | [`figs_selfrel/`](./figs_selfrel/) |

Each dataset figure folder contains `strong_<graph>_<algorithm>.png` scaling plots and `ablation_<graph>_<algorithm>.png` candidate comparisons. Each folder's `router_regret.png` summarizes the router rows in that CSV. The combined folder contains these plots for all graphs. The p=8 speedup table above is computed from the corresponding passing Layer 1/Layer 2 rows in these CSVs.
Self-relative plots show T(1)/T(p) within each layer, not speedup over the sequential baseline; the best configuration may differ by thread count.

## Reproduction

```sh
make
make test
make bench_suite
python3 scripts/update_router_v3.py
python3 scripts/plot_results.py results/all_v3.csv --outdir results/figs_all_v3
```

`scripts/update_router_v3.py` reads `final_main_v2.csv`, `final_lj_v2.csv`, and `final_usa_v2.csv`. It preserves their measured candidate timings and historical measured/spec router rows, then appends one `L3-v3` row per graph/algorithm/thread case and writes the four v3 CSVs. It does not need the large local datasets. To regenerate individual figure folders, run `scripts/plot_results.py` with each of `final_main_v3.csv`, `final_lj_v3.csv`, and `final_usa_v3.csv` and its matching output directory.

Dataset sources: [LiveJournal / SNAP](https://snap.stanford.edu/data/soc-LiveJournal1.html) and [USAroad / SuiteSparse Matrix Collection](https://sparse.tamu.edu/DIMACS10/road_usa).
