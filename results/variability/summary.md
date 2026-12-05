# p=8 BFS variability (not part of the v5 dataset)

For each CSV, the best time is the minimum `min_ms` among passing BFS Layer 1
and Layer 2 rows at p=8; speedup is the value recorded for that row. The main
v5 dataset uses only its primary BFS files, not these repeat/old-vs-new runs.

| Graph | Run | Build | Trials | Best time (ms) | Speedup |
|---|---|---|---:|---:|---:|
| rmat:18:16 | Main primary (`final_main_bfs_v5.csv`) | Current | 3 | 1.32001 | 8.67798 |
| rmat:18:16 | Main repeat (`final_main_bfs_v5b.csv`) | Current | 3 | 1.43525 | 7.19554 |
| grid:1000:1000 | Main primary (`final_main_bfs_v5.csv`) | Current | 3 | 14.5556 | 1.04632 |
| grid:1000:1000 | Main repeat (`final_main_bfs_v5b.csv`) | Current | 3 | 11.3986 | 1.42791 |
| LiveJournal | Original v3 (`final_lj_v3.csv`) | v3 | 1 run | 131.649 | 5.36663 |
| LiveJournal | Old run 1 (`lj_old_1.csv`) | Old | Not recorded | 150.545 | 5.50619 |
| LiveJournal | Old run 2 (`lj_old_2.csv`) | Old | Not recorded | 153.894 | 5.71654 |
| LiveJournal | New run 1 (`lj_new_1.csv`) | New/current | 7 | 174.557 | 4.85550 |
| LiveJournal | New run 2 (`lj_new_2.csv`) | New/current | 7 | 153.905 | 5.61870 |
| LiveJournal | v5 primary (`final_lj_bfs_v5.csv`) | Current | 7 | 182.892 | 3.88322 |

| Graph | Min-max best-time range (ms) | Runs included |
|---|---:|---|
| rmat:18:16 | 1.32001–1.43525 | Main primary and repeat |
| grid:1000:1000 | 11.3986–14.5556 | Main primary and repeat |
| LiveJournal | 131.649–182.892 | Original v3, old/new p=8 runs, and v5 primary |

The original LiveJournal v3 BFS value of 131.6 ms was one run in the observed
131–183 ms range. The old/new comparison CSVs do not include a trial-count
column for the old runs; no trial count is inferred. No variability rows were
added to the v5 measurement CSVs.
