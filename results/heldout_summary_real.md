# Held-out evaluation

**held-out (thresholds not tuned on these graphs)**

## Per-case regret

| Graph | Algorithm | Threads | L3-measured | L3-spec | L3-v3 |
|---|---|---:|---:|---:|---:|
| data/roadNet-CA.txt | bfs | 1 | 1 | 1.16808 | 1 |
| data/roadNet-CA.txt | bfs | 2 | 1.43709 | 1 | 1 |
| data/roadNet-CA.txt | bfs | 4 | 2.09883 | 1 | 1 |
| data/roadNet-CA.txt | bfs | 8 | 2.87155 | 1 | 1 |
| data/roadNet-CA.txt | prdelta | 1 | 1.29744 | 1 | 1 |
| data/roadNet-CA.txt | prdelta | 2 | 1.11096 | 1 | 1 |
| data/roadNet-CA.txt | prdelta | 4 | 1 | 1.01071 | 1.01071 |
| data/roadNet-CA.txt | prdelta | 8 | 1.02431 | 1 | 1 |
| data/soc-pokec-relationships.txt | bfs | 1 | 1 | 1.37156 | 1 |
| data/soc-pokec-relationships.txt | bfs | 2 | 1.22743 | 1.03728 | 1.22743 |
| data/soc-pokec-relationships.txt | bfs | 4 | 1.01142 | 1.16588 | 1.01142 |
| data/soc-pokec-relationships.txt | bfs | 8 | 1.1355 | 1.0899 | 1.1355 |
| data/soc-pokec-relationships.txt | prdelta | 1 | 1.01606 | 3.78725 | 1.01606 |
| data/soc-pokec-relationships.txt | prdelta | 2 | 1 | 3.49904 | 1 |
| data/soc-pokec-relationships.txt | prdelta | 4 | 1.02927 | 2.6099 | 1.02927 |
| data/soc-pokec-relationships.txt | prdelta | 8 | 1.03189 | 2.6815 | 1.03189 |

## Per-graph and algorithm aggregates

| Graph | Algorithm | Router | Cases | Geometric-mean regret | Worst regret |
|---|---|---|---:|---:|---:|
| data/roadNet-CA.txt | bfs | L3-measured | 4 | 1.715515 | 2.871550 |
| data/roadNet-CA.txt | bfs | L3-spec | 4 | 1.039604 | 1.168080 |
| data/roadNet-CA.txt | bfs | L3-v3 | 4 | 1.000000 | 1.000000 |
| data/roadNet-CA.txt | prdelta | L3-measured | 4 | 1.102311 | 1.297440 |
| data/roadNet-CA.txt | prdelta | L3-spec | 4 | 1.002667 | 1.010710 |
| data/roadNet-CA.txt | prdelta | L3-v3 | 4 | 1.002667 | 1.010710 |
| data/soc-pokec-relationships.txt | bfs | L3-measured | 4 | 1.089629 | 1.227430 |
| data/soc-pokec-relationships.txt | bfs | L3-spec | 4 | 1.159546 | 1.371560 |
| data/soc-pokec-relationships.txt | bfs | L3-v3 | 4 | 1.089629 | 1.227430 |
| data/soc-pokec-relationships.txt | prdelta | L3-measured | 4 | 1.019226 | 1.031890 |
| data/soc-pokec-relationships.txt | prdelta | L3-spec | 4 | 3.103263 | 3.787250 |
| data/soc-pokec-relationships.txt | prdelta | L3-v3 | 4 | 1.019226 | 1.031890 |

## Overall router aggregates

| Router | Cases | Geometric-mean regret | Worst regret |
|---|---:|---:|---:|
| L3-measured | 16 | 1.203821 | 2.871550 |
| L3-spec | 16 | 1.391659 | 3.787250 |
| L3-v3 | 16 | 1.027251 | 1.227430 |

## v3 comparison notes

- data/roadNet-CA.txt / bfs: L3-v3 had higher regret than L3-measured in 0/4 shared thread cases; its group geometric-mean regret was 1.000000, not higher than L3-measured (1.715515).
- data/roadNet-CA.txt / bfs: L3-v3 had higher regret than L3-spec in 0/4 shared thread cases; its group geometric-mean regret was 1.000000, not higher than L3-spec (1.039604).
- data/roadNet-CA.txt / prdelta: L3-v3 had higher regret than L3-measured in 1/4 shared thread cases; its group geometric-mean regret was 1.002667, not higher than L3-measured (1.102311).
- data/roadNet-CA.txt / prdelta: L3-v3 had higher regret than L3-spec in 0/4 shared thread cases; its group geometric-mean regret was 1.002667, not higher than L3-spec (1.002667).
- data/soc-pokec-relationships.txt / bfs: L3-v3 had higher regret than L3-measured in 0/4 shared thread cases; its group geometric-mean regret was 1.089629, not higher than L3-measured (1.089629).
- data/soc-pokec-relationships.txt / bfs: L3-v3 had higher regret than L3-spec in 2/4 shared thread cases; its group geometric-mean regret was 1.089629, not higher than L3-spec (1.159546).
- data/soc-pokec-relationships.txt / prdelta: L3-v3 had higher regret than L3-measured in 0/4 shared thread cases; its group geometric-mean regret was 1.019226, not higher than L3-measured (1.019226).
- data/soc-pokec-relationships.txt / prdelta: L3-v3 had higher regret than L3-spec in 0/4 shared thread cases; its group geometric-mean regret was 1.019226, not higher than L3-spec (3.103263).
