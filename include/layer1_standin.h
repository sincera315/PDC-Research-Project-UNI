// layer1_standin.h -- Member 3: SMALL STAND-IN for Layer 1 (OpenMP on plain CSR).
// Only exists so bench_suite can be built and tested without Member 1's tarball.
// Its timings are NOT Member 1's Layer 1 -- register Member 1's real kernels (see bench_suite.cpp,
// register_layer1()) before drawing any Layer 1 vs Layer 2 or routing conclusion.
#pragma once
#include "bench_common.h"
#include <omp.h>
namespace l1s {
using l2::Dir; using l2::Par;
inline bool use_pull(Dir d, eoff fdeg, eoff m) { return d == Dir::DensePull || (d == Dir::Hybrid && fdeg > 0.05 * (double)m); }

inline std::vector<int32_t> bfs(const CSR& out, const CSR& in, vid src, Dir d, Par p, int T) {
    const long n = out.n; const eoff m = out.off[n];
    std::vector<int32_t> lv(n, -1); lv[src] = 0;
    std::vector<vid> F{src}; eoff fdeg = out.off[src + 1] - out.off[src]; int32_t cur = 0;
    std::vector<std::vector<vid>> loc(T);
    for (;;) {
        size_t nf = 0;
        if (use_pull(d, fdeg, m)) {
            auto visit = [&](long v) -> int {
                if (lv[v] != -1) return 0;
                for (eoff i = in.off[v]; i < in.off[v + 1]; ++i) if (lv[in.adj[i]] == cur) { lv[v] = cur + 1; return 1; }
                return 0; };
            size_t cnt = 0;
            if (p == Par::StaticVertex) {
                #pragma omp parallel for schedule(static) num_threads(T) reduction(+ : cnt)
                for (long v = 0; v < n; ++v) cnt += visit(v);
            } else {
                #pragma omp parallel for schedule(dynamic, 1024) num_threads(T) reduction(+ : cnt)
                for (long v = 0; v < n; ++v) cnt += visit(v);
            }
            nf = cnt; F.clear(); fdeg = 0;
            if (d == Dir::Hybrid && nf) for (long v = 0; v < n; ++v) if (lv[v] == cur + 1) { F.push_back(v); fdeg += out.off[v + 1] - out.off[v]; }
        } else {
            auto expand = [&](long i) {
                vid u = F[i]; auto& o = loc[omp_get_thread_num()];
                for (eoff j = out.off[u]; j < out.off[u + 1]; ++j) { vid v = out.adj[j]; int32_t e = -1;
                    if (lv[v] == -1 && __atomic_compare_exchange_n(&lv[v], &e, cur + 1, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) o.push_back(v); } };
            if (p == Par::StaticVertex) {
                #pragma omp parallel for schedule(static) num_threads(T)
                for (long i = 0; i < (long)F.size(); ++i) expand(i);
            } else {
                #pragma omp parallel for schedule(dynamic, 64) num_threads(T)
                for (long i = 0; i < (long)F.size(); ++i) expand(i);
            }
            F.clear(); fdeg = 0;
            for (auto& l : loc) { for (vid v : l) { F.push_back(v); fdeg += out.off[v + 1] - out.off[v]; } l.clear(); }
            nf = F.size();
        }
        if (!nf) break;
        ++cur;
    }
    return lv;
}

inline l2::PRResult pagerank_delta(const CSR& out, const CSR& in, const l2::PRParams& P, Dir d, Par p, int T) {
    const long n = out.n; const eoff m = out.off[n]; const double inv_n = 1.0 / n;
    l2::PRResult res; res.rank.assign(n, 0.0); double* rank = res.rank.data();
    std::vector<double> delta(n, inv_n), ngh(n, 0.0), contrib(n, 0.0); std::vector<uint8_t> act(n, 1);
    eoff fdeg = m;
    for (int it = 0; it < P.max_iter; ++it) {
        #pragma omp parallel for schedule(static) num_threads(T)
        for (long v = 0; v < n; ++v) { eoff dg = out.off[v + 1] - out.off[v]; contrib[v] = (act[v] && dg) ? delta[v] / (double)dg : 0.0; }
        if (use_pull(d, fdeg, m)) {
            auto pull = [&](long v) { double s = 0; for (eoff i = in.off[v]; i < in.off[v + 1]; ++i) s += contrib[in.adj[i]]; ngh[v] = s; };
            if (p == Par::StaticVertex) {
                #pragma omp parallel for schedule(static) num_threads(T)
                for (long v = 0; v < n; ++v) pull(v);
            } else {
                #pragma omp parallel for schedule(dynamic, 1024) num_threads(T)
                for (long v = 0; v < n; ++v) pull(v);
            }
        } else {
            std::vector<vid> F; for (long v = 0; v < n; ++v) if (act[v]) F.push_back(v);
            auto push = [&](long i) { vid u = F[i]; double c = contrib[u]; if (c == 0.0) return;
                for (eoff j = out.off[u]; j < out.off[u + 1]; ++j) {
                    #pragma omp atomic
                    ngh[out.adj[j]] += c; } };
            if (p == Par::StaticVertex) {
                #pragma omp parallel for schedule(static) num_threads(T)
                for (long i = 0; i < (long)F.size(); ++i) push(i);
            } else {
                #pragma omp parallel for schedule(dynamic, 64) num_threads(T)
                for (long i = 0; i < (long)F.size(); ++i) push(i);
            }
        }
        double l1 = 0; size_t cnt = 0; uint64_t fd = 0; const bool first = it == 0;
        #pragma omp parallel for schedule(static) num_threads(T) reduction(+ : l1, cnt, fd)
        for (long v = 0; v < n; ++v) {
            bool a; l2::pr_step(first, ngh[v], rank[v], delta[v], a, P, inv_n);
            act[v] = a; ngh[v] = 0.0; l1 += std::fabs(delta[v]); cnt += a; fd += a ? (out.off[v + 1] - out.off[v]) : 0;
        }
        res.frontier_sizes.push_back(cnt); ++res.iterations; fdeg = fd;
        if (l2::pr_should_stop(l1, cnt, P)) break;
    }
    return res;
}
}  // namespace l1s
