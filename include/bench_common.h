// bench_common.h -- Member 3: graph generation/loading, sequential reference, standalone gate, timing.
// Standalone copy of what Member 1 owns; when wiring to the real project, replace gate_* by
// gate_and_time_* and the generators by Member 1's loader (see layer_bind notes).
#pragma once
#include "layer2_simd.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using vs::vid; using vs::eoff;

struct CSR { vid n = 0; std::vector<eoff> off; std::vector<vid> adj; };

inline CSR build_csr(vid n, std::vector<std::pair<vid, vid>> e, bool transpose, bool dedup) {
    if (transpose) for (auto& p : e) std::swap(p.first, p.second);
    CSR g; g.n = n; g.off.assign(n + 1, 0);
    for (auto& p : e) g.off[p.first + 1]++;
    for (vid i = 0; i < n; ++i) g.off[i + 1] += g.off[i];
    std::vector<vid> adj(e.size()); std::vector<eoff> pos(g.off.begin(), g.off.end() - 1);
    for (auto& p : e) adj[pos[p.first]++] = p.second;
    for (vid v = 0; v < n; ++v) std::sort(adj.begin() + g.off[v], adj.begin() + g.off[v + 1]);
    if (!dedup) { g.adj = std::move(adj); return g; }
    std::vector<eoff> no(n + 1, 0); g.adj.reserve(adj.size());       // drop duplicate edges (like Member 1's CSR)
    for (vid v = 0; v < n; ++v) {
        for (eoff i = g.off[v]; i < g.off[v + 1]; ++i)
            if (i == g.off[v] || adj[i] != adj[i - 1]) g.adj.push_back(adj[i]);
        no[v + 1] = g.adj.size();
    }
    g.off = std::move(no); return g;
}

inline std::vector<std::pair<vid, vid>> gen_edges(const std::string& spec, vid& n) {
    std::vector<std::pair<vid, vid>> e; std::mt19937_64 rng(12345);
    if (spec.rfind("rmat:", 0) == 0) {            // rmat:SCALE:EDGE_FACTOR
        int s, ef; sscanf(spec.c_str(), "rmat:%d:%d", &s, &ef); n = 1u << s;
        std::uniform_real_distribution<double> U(0, 1);
        for (uint64_t i = 0; i < (uint64_t)n * ef; ++i) {
            vid u = 0, v = 0;
            for (int b = 0; b < s; ++b) { double r = U(rng); u <<= 1; v <<= 1;
                if (r < 0.57) {} else if (r < 0.76) v |= 1; else if (r < 0.95) u |= 1; else { u |= 1; v |= 1; } }
            e.push_back({u, v});
        }
    } else if (spec.rfind("grid:", 0) == 0) {     // grid:ROWS:COLS  (bidirectional, road-like proxy)
        int R, C; sscanf(spec.c_str(), "grid:%d:%d", &R, &C); n = R * C;
        for (int r = 0; r < R; ++r) for (int c = 0; c < C; ++c) { vid a = r * C + c;
            if (c + 1 < C) { e.push_back({a, a + 1}); e.push_back({a + 1, a}); }
            if (r + 1 < R) { e.push_back({a, a + C}); e.push_back({a + C, a}); } }
    } else if (spec.rfind("uniform:", 0) == 0) {  // uniform:N:AVG_DEG
        int N, d; sscanf(spec.c_str(), "uniform:%d:%d", &N, &d); n = N;
        std::uniform_int_distribution<vid> U(0, n - 1);
        for (uint64_t i = 0; i < (uint64_t)n * d; ++i) e.push_back({U(rng), U(rng)});
    } else {                                      // SNAP text "src dst" ('#' comments)
        std::ifstream f(spec); std::string line; vid mx = 0;
        while (std::getline(f, line)) { if (line.empty() || line[0] == '#') continue;
            unsigned long a, b; if (sscanf(line.c_str(), "%lu %lu", &a, &b) == 2) { e.push_back({(vid)a, (vid)b}); mx = std::max<vid>(mx, std::max<vid>(a, b)); } }
        n = mx + 1;
    }
    return e;
}

inline std::vector<int32_t> ref_bfs(const CSR& o, vid src) {
    std::vector<int32_t> lv(o.n, -1); std::vector<vid> q{src}; lv[src] = 0;
    for (size_t h = 0; h < q.size(); ++h) { vid u = q[h];
        for (eoff i = o.off[u]; i < o.off[u + 1]; ++i) { vid v = o.adj[i]; if (lv[v] < 0) { lv[v] = lv[u] + 1; q.push_back(v); } } }
    return lv;
}
inline l2::PRResult ref_pr(const CSR& o, const l2::PRParams& P) {
    const size_t n = o.n; const double inv_n = 1.0 / n;
    l2::PRResult r; r.rank.assign(n, 0.0);
    std::vector<double> delta(n, inv_n), ngh(n, 0.0); std::vector<char> act(n, 1);
    for (int it = 0; it < P.max_iter; ++it) {
        for (size_t u = 0; u < n; ++u) if (act[u]) { eoff d = o.off[u + 1] - o.off[u]; if (!d) continue;
            double c = delta[u] / (double)d; for (eoff i = o.off[u]; i < o.off[u + 1]; ++i) ngh[o.adj[i]] += c; }
        double l1 = 0; size_t cnt = 0;
        for (size_t v = 0; v < n; ++v) { bool a; l2::pr_step(it == 0, ngh[v], r.rank[v], delta[v], a, P, inv_n);
            act[v] = a; ngh[v] = 0; l1 += std::fabs(delta[v]); cnt += a; }
        r.frontier_sizes.push_back(cnt); ++r.iterations;
        if (l2::pr_should_stop(l1, cnt, P)) break;
    }
    return r;
}
inline bool gate_bfs(const std::vector<int32_t>& a, const std::vector<int32_t>& b) { return a == b; }
inline bool gate_pr(const l2::PRResult& t, const l2::PRResult& s, size_t n) {
    double l1 = 0; for (size_t i = 0; i < n; ++i) l1 += std::fabs(t.rank[i] - s.rank[i]);
    if (!(l1 < 1e-6) || t.iterations != s.iterations) return false;
    size_t tol = 2 + n / 1000;
    for (size_t i = 0; i < s.frontier_sizes.size(); ++i) {
        size_t a = t.frontier_sizes[i], b = s.frontier_sizes[i];
        if ((a > b ? a - b : b - a) > tol) return false; }
    return true;
}
inline double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
