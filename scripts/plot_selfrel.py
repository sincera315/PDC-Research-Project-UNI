import csv, sys, os
import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
src, outdir = sys.argv[1], sys.argv[2]; os.makedirs(outdir, exist_ok=True)
rows = [r for r in csv.DictReader(open(src)) if r["gate"] == "PASS" and r["layer"] in ("L1", "L2")]
for g in sorted({r["graph"] for r in rows}):
    for al in sorted({r["algo"] for r in rows if r["graph"] == g}):
        fig, ax = plt.subplots(figsize=(5, 4)); ps = set()
        for layer, mk in (("L1", "o-"), ("L2", "s-")):
            best = {}
            for r in rows:
                if r["graph"] == g and r["algo"] == al and r["layer"] == layer:
                    p, t = int(r["threads"]), float(r["min_ms"])
                    if p not in best or t < best[p]: best[p] = t
            if 1 in best and len(best) > 1:
                x = sorted(best); ps |= set(x); ax.plot(x, [best[1] / best[p] for p in x], mk, label=layer + " best config")
        if not ps: plt.close(fig); continue
        x = sorted(ps); ax.plot(x, x, "k--", lw=.8, label="ideal")
        ax.set(title=f"Self-relative speedup T(1)/T(p)\n{g} {al}", xlabel="threads p", ylabel="T(1)/T(p)")
        ax.set_xscale("log", base=2); ax.legend(); ax.grid(alpha=.3); fig.tight_layout()
        fig.savefig(f"{outdir}/selfrel_{g.replace(':','_').replace('/','_')}_{al}.png", dpi=130); plt.close(fig)
print("written to", outdir)
