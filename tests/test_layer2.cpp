// test_layer2.cpp -- Member 2 standalone smoke test (own tiny CSR builder + own sequential reference).
// This does NOT replace Member 1's correctness gate; it lets you validate Layer 2 before wiring it in.
#include "layer2_simd.h"
#include <omp.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
using namespace vs;

struct CSR { vid n = 0; std::vector<eoff> off; std::vector<vid> adj; };
static CSR build_csr(vid n, std::vector<std::pair<vid, vid>> e, bool transpose) {
    if (transpose) for (auto& p : e) std::swap(p.first, p.second);
    CSR g; g.n = n; g.off.assign(n + 1, 0);
    for (auto& p : e) g.off[p.first + 1]++;
    for (vid i = 0; i < n; ++i) g.off[i + 1] += g.off[i];
    g.adj.resize(e.size()); std::vector<eoff> pos(g.off.begin(), g.off.end() - 1);
    for (auto& p : e) g.adj[pos[p.first]++] = p.second;
    for (vid v = 0; v < n; ++v) std::sort(g.adj.begin() + g.off[v], g.adj.begin() + g.off[v + 1]);
    return g;
}
static std::vector<std::pair<vid, vid>> gen_edges(const std::string& spec, vid& n) {
    std::vector<std::pair<vid, vid>> e; std::mt19937_64 rng(12345);
    if (spec.rfind("rmat:", 0) == 0) {            // rmat:SCALE:EDGE_FACTOR  (duplicates kept on purpose)
        int s, ef; sscanf(spec.c_str(), "rmat:%d:%d", &s, &ef); n = 1u << s;
        std::uniform_real_distribution<double> U(0, 1);
        for (uint64_t i = 0; i < (uint64_t)n * ef; ++i) {
            vid u = 0, v = 0;
            for (int b = 0; b < s; ++b) { double r = U(rng); u <<= 1; v <<= 1;
                if (r < 0.57) {} else if (r < 0.76) v |= 1; else if (r < 0.95) u |= 1; else { u |= 1; v |= 1; } }
            e.push_back({u, v});
        }
    } else if (spec.rfind("grid:", 0) == 0) {     // grid:R:C  bidirectional road-like mesh
        int R, C; sscanf(spec.c_str(), "grid:%d:%d", &R, &C); n = R * C;
        for (int r = 0; r < R; ++r) for (int c = 0; c < C; ++c) { vid a = r * C + c;
            if (c + 1 < C) { e.push_back({a, a + 1}); e.push_back({a + 1, a}); }
            if (r + 1 < R) { e.push_back({a, a + C}); e.push_back({a + C, a}); } }
    } else if (spec.rfind("uniform:", 0) == 0) {  // uniform:N:AVG_DEG
        int N, d; sscanf(spec.c_str(), "uniform:%d:%d", &N, &d); n = N;
        std::uniform_int_distribution<vid> U(0, n - 1);
        for (uint64_t i = 0; i < (uint64_t)n * d; ++i) e.push_back({U(rng), U(rng)});
    } else {                                      // SNAP text edge list "src dst", '#' comments
        std::ifstream f(spec); std::string line; vid mx = 0;
        while (std::getline(f, line)) { if (line.empty() || line[0] == '#') continue;
            unsigned long a, b; if (sscanf(line.c_str(), "%lu %lu", &a, &b) == 2) { e.push_back({(vid)a, (vid)b}); mx = std::max<vid>(mx, std::max<vid>(a, b)); } }
        n = mx + 1;
    }
    return e;
}

// ---------- sequential reference (scalar, no OpenMP) ----------
static std::vector<int32_t> ref_bfs(const CSR& o, vid src) {
    std::vector<int32_t> lv(o.n, -1); std::vector<vid> q{src}; lv[src] = 0;
    for (size_t h = 0; h < q.size(); ++h) { vid u = q[h];
        for (eoff i = o.off[u]; i < o.off[u + 1]; ++i) { vid v = o.adj[i]; if (lv[v] < 0) { lv[v] = lv[u] + 1; q.push_back(v); } } }
    return lv;
}
static l2::PRResult ref_pr(const CSR& o, const l2::PRParams& P) {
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

static bool test_bfs_serial_cutoff() {
    auto check_graph = [](const char* name, vid n, const std::vector<std::pair<vid, vid>>& edges) {
        CSR out = build_csr(n, edges, false), in = build_csr(n, edges, true);
        Graph g = build_graph(n, out.off.data(), out.adj.data(), in.off.data(), in.adj.data());
        const std::vector<int32_t> reference = ref_bfs(out, 0);
        for (int threads : {1, 2, 4, 8}) {
            for (size_t cutoff : {size_t(0), size_t(2048)}) {
                l2::Config c;
                c.dir = l2::Dir::SparsePush;
                c.par = l2::Par::EdgeAwareDynamicVertex;
                c.simd = l2::Simd::Avx2;
                c.threads = threads;
                c.serial_cutoff_edges = cutoff;
                const l2::BFSResult actual = l2::bfs(g, 0, c);
                if (actual.level != reference) {
                    std::fprintf(stderr, "L2 BFS cutoff mismatch: %s p=%d cutoff=%zu\n", name, threads,
                                 cutoff);
                    return false;
                }
            }
        }
        return true;
    };

    constexpr vid path_n = 10000;
    std::vector<std::pair<vid, vid>> path_edges;
    path_edges.reserve(size_t(path_n - 1) * 2);
    for (vid v = 0; v + 1 < path_n; ++v) {
        path_edges.emplace_back(v, v + 1);
        path_edges.emplace_back(v + 1, v);
    }
    if (!check_graph("path", path_n, path_edges)) return false;

    vid grid_n = 0;
    const auto grid_edges = gen_edges("grid:64:64", grid_n);
    if (!check_graph("grid", grid_n, grid_edges)) return false;
    std::printf("L2 BFS serial cutoff: PASS\n");
    return true;
}

// ---------- gate (standalone version of Member 1's rules) ----------
static bool gate_bfs(const std::vector<int32_t>& a, const std::vector<int32_t>& b, std::string& why) {
    for (size_t i = 0; i < a.size(); ++i) if (a[i] != b[i]) { why = "level mismatch at v=" + std::to_string(i); return false; }
    return true;
}
static bool gate_pr(const l2::PRResult& t, const l2::PRResult& s, size_t n, std::string& why) {
    double l1 = 0; for (size_t i = 0; i < n; ++i) l1 += std::fabs(t.rank[i] - s.rank[i]);
    if (!(l1 < 1e-6)) { why = "L1=" + std::to_string(l1); return false; }       // also rejects NaN
    if (t.iterations != s.iterations) { why = "iterations " + std::to_string(t.iterations) + " vs " + std::to_string(s.iterations); return false; }
    size_t tol = 2 + n / 1000;
    for (size_t i = 0; i < s.frontier_sizes.size(); ++i) {
        size_t a = t.frontier_sizes[i], b = s.frontier_sizes[i];
        if ((a > b ? a - b : b - a) > tol) { why = "frontier size differs at iter " + std::to_string(i); return false; } }
    return true;
}
template <class F> static double best_ms(int trials, F&& f) {
    double best = 1e300;
    for (int t = 0; t < trials; ++t) { auto a = std::chrono::steady_clock::now(); f();
        best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); }
    return best;
}
static const char* dn(l2::Dir d) { return d == l2::Dir::SparsePush ? "SparsePush" : d == l2::Dir::DensePull ? "DensePull" : "DensePull-SparsePush"; }
static const char* pn(l2::Par p) { return p == l2::Par::StaticVertex ? "static-vertex-parallel" : p == l2::Par::DynamicVertex ? "dynamic-vertex-parallel" : "edge-aware-dynamic-vertex-parallel"; }

int main(int argc, char** argv) {
    std::string spec = "rmat:14:16"; std::vector<int> threads{1, 2, 4}; int trials = 3; bool all_par = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--graph") && i + 1 < argc) spec = argv[++i];
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) { threads.clear(); std::stringstream ss(argv[++i]); std::string t; while (std::getline(ss, t, ',')) threads.push_back(atoi(t.c_str())); }
        else if (!strcmp(argv[i], "--trials") && i + 1 < argc) trials = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--all-par")) all_par = true;
    }
    if (!test_bfs_serial_cutoff()) return 1;
    vid n = 0; auto edges = gen_edges(spec, n);
    CSR out = build_csr(n, edges, false), in = build_csr(n, edges, true); edges.clear(); edges.shrink_to_fit();
    Graph g = build_graph(n, out.off.data(), out.adj.data(), in.off.data(), in.adj.data());
    std::string err;
    bool lay_ok = verify_layout(g.vsd, n, in.off.data(), in.adj.data(), &err) && verify_layout(g.vss, n, out.off.data(), out.adj.data(), &err);
    printf("graph %s: n=%u m=%llu | hw threads=%d\n", spec.c_str(), n, (unsigned long long)g.m, omp_get_num_procs());
    printf("VSS: %zu vectors, padding %.1f%%, conflict-free %.1f%% | VSD: %zu vectors, padding %.1f%%\n", g.vss.num_vectors,
           100.0 * g.vss.padding / std::max<size_t>(1, g.vss.num_vectors * 4), 100.0 * g.vss.cfree_vectors / std::max<size_t>(1, g.vss.num_vectors),
           g.vsd.num_vectors, 100.0 * g.vsd.padding / std::max<size_t>(1, g.vsd.num_vectors * 4));
    printf("layout round-trip: %s %s\n", lay_ok ? "OK" : "FAIL", lay_ok ? "" : err.c_str());
    if (!lay_ok) return 1;

    vid src = 0; for (vid v = 0; v < n; ++v) if (out.off[v + 1] - out.off[v] > out.off[src + 1] - out.off[src]) src = v;
    l2::PRParams P; auto rb = ref_bfs(out, src); auto rp = ref_pr(out, P);
    double tb = best_ms(trials, [&] { rb = ref_bfs(out, src); }), tp = best_ms(trials, [&] { rp = ref_pr(out, P); });
    printf("sequential ref: BFS %.2f ms | PRDelta %.2f ms (%d iters)\n\n", tb, tp, rp.iterations);

    int fails = 0;
    printf("%-9s %-21s %-35s %-7s %3s  %9s %8s %6s\n", "algo", "direction", "schedule", "simd", "p", "time(ms)", "speedup", "gate");
    std::vector<l2::Par> pars{l2::Par::EdgeAwareDynamicVertex};
    if (all_par) pars = {l2::Par::StaticVertex, l2::Par::DynamicVertex, l2::Par::EdgeAwareDynamicVertex};
    for (int algo = 0; algo < 2; ++algo)
    for (auto d : {l2::Dir::SparsePush, l2::Dir::DensePull, l2::Dir::Hybrid})
    for (auto pr : pars) for (auto sm : {l2::Simd::OmpSimd, l2::Simd::Avx2}) for (int p : threads) {
        l2::Config c; c.dir = d; c.par = pr; c.simd = sm; c.threads = p; std::string why; bool ok;
        double ms, seq = algo == 0 ? tb : tp;
        if (algo == 0) { auto r = l2::bfs(g, src, c); ok = gate_bfs(r.level, rb, why);
            if (ok) ms = best_ms(trials, [&] { l2::bfs(g, src, c); }); }
        else { auto r = l2::pagerank_delta(g, P, c); ok = gate_pr(r, rp, n, why);
            if (ok) ms = best_ms(trials, [&] { l2::pagerank_delta(g, P, c); }); }
        if (!ok) { ++fails; printf("%-9s %-21s %-35s %-7s %3d  %9s %8s FAIL (%s)\n", algo ? "PRDelta" : "BFS", dn(d), pn(pr), sm == l2::Simd::Avx2 ? "avx2" : "ompsimd", p, "-", "-", why.c_str()); }
        else printf("%-9s %-21s %-35s %-7s %3d  %9.2f %7.2fx   ok\n", algo ? "PRDelta" : "BFS", dn(d), pn(pr), sm == l2::Simd::Avx2 ? "avx2" : "ompsimd", p, ms, seq / ms);
    }
    printf("\nLAYER 2 %s (%d gate failures)\n", fails ? "FAILED" : "OK", fails);
    return fails ? 1 : 0;
}
