# v4clean dataset provenance

## Scope and validation

The v4clean CSVs are derived from the source CSVs below; no benchmark was run
to create them. All source rows selected for this dataset had `gate=PASS`, and
the regenerated router rows were selected only from passing candidate rows.
All rows in the four output CSVs were checked and have `gate=PASS`.

The source CSVs do not contain their original shell command lines. Therefore,
the original `bench_suite` invocations cannot be stated as exact provenance.
Actual trial counts below are taken from the source `trials` fields when
present. Missing trial metadata is recorded as unknown, not inferred.

## Row-group sources

| Output row group | Source file and filter | Build provenance | Threads | Trials in source | Original `bench_suite` command |
|---|---|---|---|---|---|
| Main BFS | [`final_main_bfs_v4.csv`](./final_main_bfs_v4.csv), `algo=bfs` | Current BFS kernels, including the serial cutoff; the source records `reorder=none`. | Grid and R-MAT: 1, 2, 4, 8 | Grid rows record 1 or 3 actual timed runs depending on row; R-MAT rows record 3. | Not recorded in the source file or task history. |
| Main PageRankDelta | [`final_main_v3.csv`](./final_main_v3.csv), `algo=prdelta` | v3 measurements. PageRankDelta kernel code is unchanged, as specified for this dataset. | Grid and R-MAT: 1, 2, 4, 8 | Not recorded; the source has no `trials` column. | Not recorded; carried forward from v3. |
| USAroad BFS | [`check_bfs_cutoff.csv`](./check_bfs_cutoff.csv), `algo=bfs` | Current BFS kernels, including the serial cutoff; focused configurations. | USAroad: 1, 2, 4, 8 | 3 actual timed runs, recorded per row. | Not retained; the source/task identifies it as focused with 3 trials. |
| USAroad PageRankDelta | [`final_usa_v3.csv`](./final_usa_v3.csv), `algo=prdelta` | v3 measurements. PageRankDelta kernel code is unchanged, as specified for this dataset. | USAroad: 1, 2, 4, 8 | Not recorded; the source has no `trials` column. | Not recorded; carried forward from v3. |
| LiveJournal BFS | [`final_lj_v4.csv`](./final_lj_v4.csv), `algo=bfs` | Current BFS kernels, including the serial cutoff, as supplied for this dataset. | LiveJournal: 1, 2, 4, 8 | 7 actual timed runs, recorded per row. | Not recorded in the source file or task history. |
| LiveJournal PageRankDelta | [`final_lj_v3.csv`](./final_lj_v3.csv), `algo=prdelta` | v3 measurements. PageRankDelta kernel code is unchanged, as specified for this dataset. | LiveJournal: 8 only | Not recorded; the source has no `trials` column. | Not recorded; carried forward from v3. |

The original benchmark command for each source CSV was not preserved in the
CSV or task record. In particular, the source metadata is insufficient to
claim an exact original command for the main BFS or LiveJournal runs. No
unverified command is presented as fact.

## Clean-dataset generation

The preparation step selected the algorithm named in the table from each
source, unioned the CSV columns, and rejected any selected row whose gate was
not `PASS`. It wrote temporary merged inputs, then ran the existing updater.
The exact updater invocation was:

```sh
/usr/bin/python3 scripts/update_router_v3.py \
  --input final_main=/tmp/pdc-v4clean-nzr3ukjd/final_main.csv \
  --input final_usa=/tmp/pdc-v4clean-nzr3ukjd/final_usa.csv \
  --input final_lj=/tmp/pdc-v4clean-nzr3ukjd/final_lj.csv \
  --suffix v4clean
```

The temporary merged inputs were removed after generation. The updater
preserved the source candidate and measured/spec router rows, removed prior
`L3-v3` rows, and regenerated `L3-v3` from the passing candidates. The output
row counts are 384 for main, 64 for USAroad, 120 for LiveJournal, and 568 for
the combined CSV.

Figures were generated without running benchmarks:

```sh
python3 scripts/plot_results.py results/final_main_v4clean.csv --outdir results/figs_main_v4clean
python3 scripts/plot_results.py results/final_usa_v4clean.csv --outdir results/figs_usa_v4clean
python3 scripts/plot_results.py results/final_lj_v4clean.csv --outdir results/figs_lj_v4clean
python3 scripts/plot_results.py results/all_v4clean.csv --outdir results/figs_all_v4clean
```

## Outputs

- [`final_main_v4clean.csv`](./final_main_v4clean.csv)
- [`final_usa_v4clean.csv`](./final_usa_v4clean.csv)
- [`final_lj_v4clean.csv`](./final_lj_v4clean.csv)
- [`all_v4clean.csv`](./all_v4clean.csv)
- [`figs_main_v4clean/`](./figs_main_v4clean/)
- [`figs_usa_v4clean/`](./figs_usa_v4clean/)
- [`figs_lj_v4clean/`](./figs_lj_v4clean/)
- [`figs_all_v4clean/`](./figs_all_v4clean/)

## v5 dataset

The v5 measurement CSVs are assembled from the supplied source CSVs; no
benchmark was run during generation. Selected source rows and generated
router rows all have `gate=PASS`. The source CSVs do not embed shell history.
The benchmark command lines below reproduce the recorded graph, algorithm,
thread, trial, and focused-run settings; they are reconstructed from the
provided run metadata, not recovered terminal transcripts.

| Output row group | Source and filter | Build | Graphs / threads | Trials | Benchmark command |
|---|---|---|---|---|---|
| Main BFS | [`final_main_bfs_v5.csv`](./final_main_bfs_v5.csv), `algo=bfs` | Current BFS kernels, including the serial cutoff | `rmat:18:16`, `grid:1000:1000`; p=1,2,4,8 | 3 per row | `OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite --graphs rmat:18:16,grid:1000:1000 --algos bfs --threads 1,2,4,8 --trials 3 --out results/final_main_bfs_v5.csv` |
| Main PageRankDelta | [`final_main_v3.csv`](./final_main_v3.csv), `algo=prdelta` | v3 measurements; PageRankDelta code unchanged since commit `280136d` | Same two graphs; p=1,2,4,8 | Not recorded in source CSV | Not rerun; original command not recorded |
| USAroad BFS | [`check_bfs_cutoff_v5.csv`](./check_bfs_cutoff_v5.csv), `algo=bfs` | Current BFS kernels, focused USAroad configuration | `data/road-road-usa.mtx`; p=1,2,4,8 | 3 per row | `OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite --graphs data/road-road-usa.mtx --algos bfs --threads 1,2,4,8 --trials 3 --usa-road-focused --out results/check_bfs_cutoff_v5.csv` |
| USAroad PageRankDelta | [`final_usa_v3.csv`](./final_usa_v3.csv), `algo=prdelta` | v3 measurements; PageRankDelta code unchanged since commit `280136d` | `data/road-road-usa.mtx`; p=1,2,4,8 | Not recorded in source CSV | Not rerun; original command not recorded |
| LiveJournal BFS | [`final_lj_bfs_v5.csv`](./final_lj_bfs_v5.csv), `algo=bfs` | Current BFS kernels, including the serial cutoff | `data/soc-LiveJournal1.txt`; p=1,2,4,8 | 7 per row | `OMP_PLACES=cores OMP_PROC_BIND=close ./bench_suite --graphs data/soc-LiveJournal1.txt --algos bfs --threads 1,2,4,8 --trials 7 --out results/final_lj_bfs_v5.csv` |
| LiveJournal PageRankDelta | [`final_lj_v3.csv`](./final_lj_v3.csv), `algo=prdelta` | v3 measurements; PageRankDelta code unchanged since commit `280136d` | `data/soc-LiveJournal1.txt`; p=8 | Not recorded in source CSV | Not rerun; original command not recorded |

The unchanged PageRankDelta claim was checked against commit `280136d`: the
changes since that commit in the Layer 2 files are confined to BFS scheduling
and configuration binding.

### Variability-only inputs

These runs are not included in the v5 measurement CSVs. The main repeat is
[`final_main_bfs_v5b.csv`](./final_main_bfs_v5b.csv), a second current-build
run of the main graphs at p=1,2,4,8 with 3 trials. The four LiveJournal files
were copied without modification from `/tmp/lj_old_1.csv`, `/tmp/lj_old_2.csv`,
`/tmp/lj_new_1.csv`, and `/tmp/lj_new_2.csv` into
[`variability/`](./variability/). The old/new files cover p=8; the old CSVs
have no trial-count field, while the new CSVs record 7 trials. Their original
benchmark commands were not retained.

[`variability/summary.md`](./variability/summary.md) lists the best passing
p=8 BFS time and speedup for each run, with min-max ranges by graph. The
original LiveJournal v3 BFS value of 131.6 ms was one run in the observed
131–183 ms range (131.649–182.892 ms from the listed p=8 best-time rows).

### v5 generation, validation, and plots

The three updater inputs were prepared by selecting the listed BFS / PRDelta
rows and unioning their columns. The merged `/tmp` files were temporary and
were removed after generation. The exact updater invocation was:

```sh
python3 scripts/update_router_v3.py \
  --input final_main=/tmp/pdc-v5-merged-inputs/final_main.csv \
  --input final_usa=/tmp/pdc-v5-merged-inputs/final_usa.csv \
  --input final_lj=/tmp/pdc-v5-merged-inputs/final_lj.csv \
  --suffix v5
```

Figures were produced without running benchmarks:

```sh
python3 scripts/plot_results.py results/final_main_v5.csv --outdir results/figs_main_v5
python3 scripts/plot_results.py results/final_usa_v5.csv --outdir results/figs_usa_v5
python3 scripts/plot_results.py results/final_lj_v5.csv --outdir results/figs_lj_v5
python3 scripts/plot_results.py results/all_v5.csv --outdir results/figs_all_v5
```

| Output | Rows | Gate failures |
|---|---:|---:|
| [`final_main_v5.csv`](./final_main_v5.csv) | 384 | 0 |
| [`final_usa_v5.csv`](./final_usa_v5.csv) | 64 | 0 |
| [`final_lj_v5.csv`](./final_lj_v5.csv) | 120 | 0 |
| [`all_v5.csv`](./all_v5.csv) | 568 | 0 |
