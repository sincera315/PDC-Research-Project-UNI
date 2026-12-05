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

Final v2 CSVs are:

- `results/final_main_v2.csv` — main synthetic-graph runs.
- `results/final_lj_v2.csv` — LiveJournal runs (currently thread count 8 only).
- `results/final_usa_v2.csv` — focused USAroad runs: 40 measured configurations and 16 router rows, all correctness gates passed.
- `results/all_v2.csv` — combined main and LiveJournal v2 data; USAroad is reported separately.

The corresponding final figure sets are `results/figs_main_v2/`, `results/figs_lj_v2/`, `results/figs_usa_v2/`, and `results/figs_all_v2/`. Other CSVs and figure directories in `results/` are intermediate or exploratory outputs; use the v2 files above for the report. `results/hw_report.md` records hardware and memory-bandwidth details.

## Project checklist and next steps

### 1. Confirm requirements and benchmark plan

- [ ] Compare the final benchmark setup with the main implementation/specification document. That document is not present in this repository; confirm against the copy supplied for the project.
- [x] Identify the final result sources and figure folders; they are listed above.
- [x] Record hardware and memory-bandwidth details in `results/hw_report.md`.

### 2. Close or document dataset gaps

- [x] Load the real USAroad Matrix Market graph and pass correctness gates. The focused run is recorded separately from synthetic grid results.
- [x] Document the focused USAroad scope: `p=1,2,4,8`, excluding pure DensePull BFS due to runtime. This is not an exhaustive configuration sweep.
- [x] Document Twitter's 15 GiB memory limitation and distinguish larger synthetic R-MAT graphs from Twitter.
- [x] Document that LiveJournal results are only at `p=8`, and that `p=12` was omitted from the main runs due to noisy measurements.
- [ ] Rerun any omitted configurations only if the rubric requires them or a reliable measurement plan is available.

### 3. Make final results unambiguous

- [x] List the final v2 CSVs, including the separate USAroad CSV.
- [x] List the corresponding v2 figure folders and identify older outputs as intermediate/exploratory.
- [ ] In the standalone results report, map each table and figure to its source CSV and avoid mixing in intermediate results.

### 4. Document repository use

- [x] Document build, test, and benchmark commands.
- [x] Describe the relevant build files, headers, sources, tests, and scripts.
- [x] Explain final output locations and how to obtain LiveJournal and USAroad datasets.
- [x] Document the root Makefile's Layer 3 targets and the focused USAroad benchmark option.

### 5. Tidy up safely

- [x] Remove the unused `layer1_standin.h` and `bench_common.h` headers.
- [x] Deduplicate `.gitignore` entries and keep test fixtures trackable.

### 6. Verify from a clean clone

- [x] Build and run generated-graph tests in a fresh clone without relying on ignored local datasets.
- [x] Run a focused benchmark smoke test and confirm `BENCH OK (0 gate failures)`.
- [x] Run the USAroad benchmark against the local dataset; all 56 CSV rows have passing correctness gates.
- [ ] For final submission, confirm the report, cited dataset sources, CSVs, and figures are all included in the package.

### Recommended next action

Write the standalone results report using `results/final_main_v2.csv`, `results/final_lj_v2.csv`, `results/final_usa_v2.csv`, and the corresponding v2 figures. Explicitly state the dataset/thread-count limitations above. Then compare the report against the main implementation/specification document and confirm the final submission package.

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
| `scripts/hw_report.sh` | Writes the hardware and memory-bandwidth report. |
| `scripts/plot_results.py` | Plots scaling, ablation, router regret, and weak-scaling results. |
| `scripts/plot_selfrel.py` | Plots self-relative scaling results. |
