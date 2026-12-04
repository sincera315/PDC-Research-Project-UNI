#!/usr/bin/env python3
"""plot_results.py -- Member 3: figures from results/bench.csv (needs matplotlib only).
Usage: python3 scripts/plot_results.py results/bench.csv [--weak "rmat:16:16@1,rmat:17:16@2,rmat:18:16@4,rmat:19:16@8"] [--outdir results/figs]
Figures: strong scaling S(p), efficiency E(p), ablation bars (largest p), router regret, weak scaling."""
import csv, sys, os, math, argparse, collections
import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt

ap = argparse.ArgumentParser(); ap.add_argument("csv"); ap.add_argument("--weak", default=""); ap.add_argument("--outdir", default="results/figs")
a = ap.parse_args(); os.makedirs(a.outdir, exist_ok=True)
rows = [r for r in csv.DictReader(open(a.csv)) if r["gate"] == "PASS"]
for r in rows:
    for k in ("threads", "min_ms", "seq_ms", "speedup", "efficiency"): r[k] = float(r[k])
    r["regret"] = float(r["regret"]) if r["regret"] else None
base = [r for r in rows if r["layer"] in ("L1", "L2")]
graphs = sorted({r["graph"] for r in base}); algos = sorted({r["algo"] for r in base})

def best_per_p(rs, layer):
    d = {}
    for r in rs:
        if r["layer"] == layer and (r["threads"] not in d or r["min_ms"] < d[r["threads"]]["min_ms"]): d[r["threads"]] = r
    return d

for g in graphs:
    for al in algos:
        rs = [r for r in base if r["graph"] == g and r["algo"] == al]
        if not rs: continue
        fig, ax = plt.subplots(1, 2, figsize=(10, 4)); ps = sorted({r["threads"] for r in rs})
        for layer, mk in (("L1", "o-"), ("L2", "s-")):
            d = best_per_p(rs, layer)
            if not d: continue
            x = sorted(d); ax[0].plot(x, [d[p]["speedup"] for p in x], mk, label=f"{layer} best config")
            ax[1].plot(x, [d[p]["efficiency"] for p in x], mk, label=f"{layer} best config")
        ax[0].plot(ps, ps, "k--", lw=.8, label="ideal"); ax[0].set(title=f"Strong scaling S(p) = T_seq/T_p\n{g} {al}", xlabel="threads p", ylabel="speedup vs sequential CSR")
        ax[1].axhline(1, color="k", ls="--", lw=.8); ax[1].set(title="Parallel efficiency E(p) = S(p)/p", xlabel="threads p", ylabel="E(p)")
        for x in ax: x.set_xscale("log", base=2); x.legend(); x.grid(alpha=.3)
        fig.tight_layout(); fig.savefig(f"{a.outdir}/strong_{g.replace(':','_').replace('/','_')}_{al}.png", dpi=130); plt.close(fig)

        pmax = max(ps); at = sorted([r for r in rs if r["threads"] == pmax], key=lambda r: r["min_ms"])[:15]
        fig, ax = plt.subplots(figsize=(10, 5)); ax.barh([r["config"].replace("-dynamic-vertex-parallel", "-dyn").replace("-vertex-parallel", "") for r in at][::-1], [r["speedup"] for r in at][::-1])
        ax.set(title=f"Ablation: top 15 configs at p={int(pmax)}\n{g} {al}", xlabel="speedup vs sequential CSR"); fig.tight_layout()
        fig.savefig(f"{a.outdir}/ablation_{g.replace(':','_').replace('/','_')}_{al}.png", dpi=130); plt.close(fig)

rg = collections.defaultdict(list)
for r in rows:
    if r["layer"].startswith("L3") and r["regret"]: rg[r["layer"]].append(r["regret"])
if rg:
    fig, ax = plt.subplots(figsize=(5, 4)); names = sorted(rg)
    ax.bar(names, [math.exp(sum(map(math.log, rg[n])) / len(rg[n])) for n in names]); ax.axhline(1, color="k", lw=.8)
    ax.set(title="Router regret (geo-mean, 1.0 = oracle)", ylabel="router time / best time"); fig.tight_layout(); fig.savefig(f"{a.outdir}/router_regret.png", dpi=130); plt.close(fig)

if a.weak:                       # weak scaling: one (graph, p) pair per point; best L2 config, best L1 config
    pts = [(t.split("@")[0], float(t.split("@")[1])) for t in a.weak.split(",")]
    fig, ax = plt.subplots(1, 2, figsize=(10, 4))
    for al in algos:
        for layer in ("L1", "L2"):
            ys = []; ss = []
            for g, p in pts:
                c = [r for r in base if r["graph"] == g and r["threads"] == p and r["algo"] == al and r["layer"] == layer]
                if c: b = min(c, key=lambda r: r["min_ms"]); ys.append(b["min_ms"]); ss.append(b["speedup"])
            if len(ys) == len(pts):
                ax[0].plot([p for _, p in pts], [ys[0] / y for y in ys], "o-", label=f"{layer} {al}  T(1)/T(p)")
                ax[1].plot([p for _, p in pts], ss, "o-", label=f"{layer} {al}  S(p)")
    ax[0].plot([p for _, p in pts], [1] * len(pts), "k--", lw=.8); ax[0].set(title="Weak scaling efficiency (ideal = 1)", xlabel="threads (work doubles with p)")
    ax[1].set(title="Speedup vs sequential at scaled size", xlabel="threads (work doubles with p)")
    for x in ax: x.legend(); x.grid(alpha=.3)
    fig.tight_layout(); fig.savefig(f"{a.outdir}/weak_scaling.png", dpi=130); plt.close(fig)
print("figures written to", a.outdir)
