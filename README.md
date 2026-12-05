# PDC-Research-Project-UNI

Single-node, shared-memory graph-kernel research project. It compares sequential CSR baselines, OpenMP Layer 1 kernels, AVX2 Vector-Sparse Layer 2 kernels, and the Layer 3 adaptive selector for BFS and PageRankDelta. Each benchmark candidate is checked against the sequential baseline before its timing is recorded.

## Requirements

- GCC with C++17 and OpenMP support.
- An AVX2/FMA/BMI2-capable CPU to run Layer 2 binaries.
- Python 3 and Matplotlib only when generating figures.

## Build and test

```sh
make
make test
make bench_suite
```

`make` builds the sequential baseline and layer tests. `make test` runs the correctness tests on generated graphs. `make bench_suite` builds the combined Layer 1/2/3 benchmark.

Example benchmark (writes a new CSV; does not overwrite the checked-in final results):

```sh
mkdir -p results
OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite \
  --graphs rmat:18:16,grid:1000:1000 \
  --threads 1,2,4,8 --trials 3 \
  --out results/bench_local.csv
```

`--graphs` accepts comma-separated synthetic graph specs (`rmat:SCALE:EDGE_FACTOR`, `grid:ROWS:COLS`, `uniform:N:AVG_DEG`) or input paths. The benchmark reports `BENCH OK (0 gate failures)` on success and exits nonzero if any candidate fails the correctness gate. `--skip-dense-pull-bfs` optionally excludes pure DensePull BFS configurations; this is useful for very high-diameter graphs, where those configurations repeatedly scan the entire graph. It does not filter PageRankDelta configurations. `--usa-road-focused` selects edge-aware configurations only, uses AVX2 for Layer 2, omits pure DensePull BFS, and keeps all three directions for PageRankDelta. `make l3test` is a smaller hardware/benchmark run; it writes `results/bench.csv` and regenerates figures there, so avoid it if you need to preserve that intermediate file.

Vertex reordering is optional and disabled by default. Pass `--reorder degree` to order vertices by descending total degree before the baseline and candidate kernels run; the BFS source is remapped, and all comparisons use the same reordered graph. The CSV records `reorder_ms` separately from kernel timings and labels the mode in its final `reorder` column.

The benchmark also emits `L3-v3`. Its uniform-low-degree rule splits near-regular graphs (`skew < 2`, Layer 1 static) from more irregular low-degree graphs (`skew >= 2`, Layer 2 edge-aware SIMD, except BFS at `p=1`, which uses Layer 1 edge-aware). The threshold is based on the observed grid and USAroad results; treat v3 regret on those same graphs as in-sample, not as independent validation.

## Measurement protocol

The default is five timed trials per configuration (`--trials` sets the requested count); unusually slow configurations may be stopped after the first run, and the CSV's `trials` column records the actual count. Correctness is checked before timing is recorded. CSVs report the median and the p25–p75 range. For WSL2 runs, pin threads with `OMP_PLACES=cores OMP_PROC_BIND=close`; pinning does not eliminate timing noise from virtualization, hybrid P/E cores, host scheduling, or background activity, so interpret small differences cautiously.

The checked-in LiveJournal results are p=8 only. To collect a new p=1,2,4,8 scaling series without replacing them, write to a new CSV:

```sh
OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite \
  --graphs data/soc-LiveJournal1.txt --threads 1,2,4,8 --trials 5 \
  --out results/livejournal_scaling.csv
```

## Held-out evaluation

Router v3 thresholds remain frozen for held-out evaluation. These commands benchmark the two road graphs and a SNAP graph, then print router regret and write the table to `results/heldout_summary.md`:

```sh
OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite --graphs data/USA-road-d.CAL.gr,data/USA-road-d.FLA.gr,data/<social>.txt --threads 1,2,4,8 --trials 5 --out results/heldout.csv
python3 scripts/eval_heldout.py results/heldout.csv
```

## Datasets

Datasets are intentionally excluded from Git (the repository-root `/data/` directory is ignored). LiveJournal is available from the [Stanford SNAP dataset page](https://snap.stanford.edu/data/soc-LiveJournal1.html). Download and unpack it as follows:

```sh
mkdir -p data
curl -L https://snap.stanford.edu/data/soc-LiveJournal1.txt.gz \
  -o data/soc-LiveJournal1.txt.gz
gzip -dk data/soc-LiveJournal1.txt.gz
```

The resulting `data/soc-LiveJournal1.txt` can be passed as a graph path, for example `--graphs data/soc-LiveJournal1.txt`. Cite the dataset’s source as directed by its provider.

USAroad is available from the [SuiteSparse Matrix Collection](https://sparse.tamu.edu/DIMACS10/road_usa). Its symmetric Matrix Market `.mtx` graph is supported directly; pass the extracted `.mtx` path to `--graphs`. The loader expands the stored symmetric entries and converts one-based coordinates to zero-based vertex IDs. Expected dimensions are 23,947,347 vertices and 57,708,624 directed arcs. The focused run uses edge-aware configurations at `p=1,2,4,8`, excludes pure DensePull BFS because of the graph’s 6,808-level diameter, and retains all directions for PageRankDelta.

```sh
mkdir -p data
curl -L https://suitesparse-collection-website.herokuapp.com/MM/DIMACS10/road_usa.tar.gz \
  -o data/road_usa.tar.gz
tar -xzf data/road_usa.tar.gz -C data
find data -iname '*road_usa*.mtx' -print
```

For the focused USAroad benchmark, pass the extracted `.mtx` file path:

```sh
OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite \
  --graphs /path/to/road_usa.mtx \
  --threads 1,2,4,8 --trials 3 --usa-road-focused \
  --out results/final_usa_v2.csv
```

The main v2 runs cover `p=1,2,4,8`; `p=12` was omitted because its measurements were noisy. LiveJournal has only `p=8`, so those results do not provide a scaling curve. Twitter is not included in the benchmark results because it exceeds the available 15 GiB memory budget; larger R-MAT graphs are used for synthetic scale tests and are not a substitute for Twitter topology.

## Results

The v2 CSVs preserve the original measurements and router comparison:

- `results/final_main_v2.csv` — main synthetic-graph runs.
- `results/final_lj_v2.csv` — LiveJournal runs (currently thread count 8 only).
- `results/final_usa_v2.csv` — focused USAroad runs: 40 measured configurations and 16 router rows, all correctness gates passed.
- `results/all_v2.csv` — combined main and LiveJournal v2 data; USAroad is reported separately.

Router v3 regret is recalculated from those existing correctness-gated candidate timings; the candidate timings themselves are not rerun. The v3 CSVs retain the measured/spec router rows and add one `L3-v3` row per graph, algorithm, and thread-count case:

- `results/final_main_v3.csv` — main synthetic graphs.
- `results/final_lj_v3.csv` — LiveJournal.
- `results/final_usa_v3.csv` — focused USAroad.
- `results/all_v3.csv` — combined v3 data across main, LiveJournal, and USAroad.

Regenerate those CSVs with `python3 scripts/update_router_v3.py`. The corresponding plots are in `results/figs_main_v3/`, `results/figs_lj_v3/`, `results/figs_usa_v3/`, and `results/figs_all_v3/`. Use v3 data for the current router comparison; v2 remains the timing baseline. Other CSVs and figure directories are intermediate or exploratory outputs. `results/hw_report.md` records hardware and memory-bandwidth details.

The standalone interpretation and figure-to-CSV mapping are in [`results/results_report.md`](results/results_report.md).

## Project checklist and next steps

### 1. Confirm requirements and benchmark plan

- [ ] Compare the final benchmark setup with the main implementation/specification document. That document is not present in this repository; confirm against the copy supplied for the project.
- [x] Identify the final result sources and figure folders; v2 timing baselines and v3 router comparisons are listed above.
- [x] Record hardware and memory-bandwidth details in `results/hw_report.md`.

### 2. Close or document dataset gaps

- [x] Load the real USAroad Matrix Market graph and pass correctness gates. The focused run is recorded separately from synthetic grid results.
- [x] Document the focused USAroad scope: `p=1,2,4,8`, excluding pure DensePull BFS due to runtime. This is not an exhaustive configuration sweep.
- [x] Document Twitter's 15 GiB memory limitation and distinguish larger synthetic R-MAT graphs from Twitter.
- [x] Document that LiveJournal results are only at `p=8`, and that `p=12` was omitted from the main runs due to noisy measurements.
- [ ] Rerun any omitted configurations only if the rubric requires them or a reliable measurement plan is available.

### 3. Make final results unambiguous

- [x] List the v2 timing baselines and v3 router-comparison CSVs, including USAroad.
- [x] List the corresponding v2/v3 figure folders and identify older outputs as intermediate/exploratory.
- [x] Fix the uniform-low-degree rule by separating near-regular graphs from irregular low-degree graphs; recompute v3 regret for all recorded graphs.
- [x] Write the standalone results report, map each table and figure to its source CSV, and state the coverage and WSL2 limitations.

### 4. Document repository use

- [x] Document build, test, and benchmark commands.
- [x] Describe the relevant build files, headers, sources, tests, and scripts.
- [x] Explain final output locations and how to obtain LiveJournal and USAroad datasets.
- [x] Document the root Makefile's Layer 3 targets, focused USAroad option, and Router v3 rule/regret method.

### 5. Tidy up safely

- [x] Remove the unused `layer1_standin.h` and `bench_common.h` headers.
- [x] Deduplicate `.gitignore` entries and keep test fixtures trackable.

### 6. Verify from a clean clone

- [x] Build and run generated-graph tests in a fresh clone without relying on ignored local datasets.
- [x] Run a focused benchmark smoke test with Router v3 and confirm `BENCH OK (0 gate failures)`.
- [x] Run the USAroad benchmark against the local dataset; all 56 CSV rows have passing correctness gates.
- [ ] For final submission, confirm the report, cited dataset sources, CSVs, and figures are all included in the package.

### Recommended next action

Prepare one-page defence notes for each team member, then compare the README/report against the main implementation/specification document and assemble the final submission package. The spec document and team member count/names are not in this checkout, so confirm those before finalizing.

## Project files

### Build files

| File | Purpose |
|---|---|
| `Makefile` | Builds the sequential baseline and tests; includes the Layer 3 rules. |
| `Makefile.layer2` | Layer 2 SIMD/OpenMP compilation and test targets. |
| `Makefile.layer3` | Combined benchmark, memory-bandwidth utility, and Layer 3 test target. |

### Headers

| File | Purpose |
|---|---|
| `include/adaptive_selector.h` | Topology metrics and Layer 3 routing rules. |
| `include/graph_api.h` | Shared CSR graph, kernel, baseline, and correctness-gate API. |
| `include/layer1_omp.h` | Layer 1 OpenMP kernel interface. |
| `include/layer2_bind.h` | Adapter interface between the shared graph API and Layer 2. |
| `include/layer2_simd.h` | Layer 2 SIMD kernel interface. |
| `include/pr_semantics.h` | Shared PageRankDelta update semantics. |
| `include/vector_sparse.h` | Layer 2 Vector-Sparse layout and graph representation. |

### Sources, tests, and scripts

| File | Purpose |
|---|---|
| `src/correctness_gate.cpp` | Validates BFS and PageRankDelta outputs against the sequential reference. |
| `src/graph_io.cpp` | Builds CSR graphs, loads supported graph formats, and generates synthetic graphs. |
| `src/layer1_omp.cpp` | OpenMP Layer 1 BFS and PageRankDelta kernels. |
| `src/layer2_bind.cpp` | Connects Layer 2 kernels to the shared graph API. |
| `src/layer2_simd.cpp` | SIMD/OpenMP Layer 2 kernels. |
| `src/main_seq.cpp` | Command-line driver for the sequential baseline. |
| `src/membw.cpp` | STREAM-triad-style memory-bandwidth measurement. |
| `src/seq_baseline.cpp` | Scalar sequential BFS and PageRankDelta reference kernels. |
| `src/vector_sparse.cpp` | Builds and checks the Layer 2 Vector-Sparse representation. |
| `tests/bench_suite.cpp` | Gate-then-time benchmark and Layer 3 routing comparison. |
| `tests/data/symmetric_small.mtx` | Small Matrix Market fixture for graph-loader tests. |
| `tests/selftest_seq.cpp` | Sequential baseline and correctness-gate self-tests. |
| `tests/test_layer1.cpp` | Layer 1 correctness and timing tests. |
| `tests/test_layer2.cpp` | Standalone Layer 2 smoke tests. |
| `tests/test_layer2_gate.cpp` | Layer 2 correctness-gated tests. |
| `tests/test_router.cpp` | Router v3 topology-rule tests. |
| `tests/test_router_v3.py` | Router v3 CSV regret calculation tests. |
| `scripts/hw_report.sh` | Writes the hardware and memory-bandwidth report. |
| `scripts/plot_results.py` | Plots scaling, ablation, router regret, and weak-scaling results. |
| `scripts/plot_selfrel.py` | Plots self-relative scaling results. |
| `scripts/update_router_v3.py` | Regenerates v3 router rows from existing measured candidate timings. |
