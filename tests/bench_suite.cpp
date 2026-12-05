// bench_suite.cpp -- Member 3: gate-then-time benchmark across Layer 1, Layer 2 and the Layer 3 router.
// Every configuration is gated against the sequential baseline BEFORE its time is recorded.
// Output: console table + CSV (one row per graph/algo/config/threads, flushed row by row).
#include "adaptive_selector.h"
#include "graph_api.h"          // Member 1: CSRGraph, loaders, sequential baseline, Layer 1 kernels
#include "layer1_omp.h"        // Member 1: bfs_omp, pagerank_delta_omp
#include "reorder.h"
#include <omp.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <sstream>

using l3::Layer; using l3::Algo;
using vs::vid;
static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static const double INF = std::numeric_limits<double>::infinity();

struct Cand {
    Layer layer; l2::Dir dir; l2::Par par; l2::Simd simd; std::string name;
    std::function<std::vector<int32_t>(vid, int)> bfs;
    std::function<pdc::PRDeltaResult(int)> pr;
};
static const char* dn(l2::Dir d) { return d == l2::Dir::SparsePush ? "SparsePush" : d == l2::Dir::DensePull ? "DensePull" : "DensePull-SparsePush"; }
static const char* pn(l2::Par p) { return p == l2::Par::StaticVertex ? "static-vertex-parallel" : p == l2::Par::DynamicVertex ? "dynamic-vertex-parallel" : "edge-aware-dynamic-vertex-parallel"; }
static const char* sn(l2::Simd s) { return s == l2::Simd::Avx2 ? "avx2" : "ompsimd"; }

// ---- Layer 1 registration: Member 1's real OpenMP kernels (CSR) ------------------------------------
static pdc::Direction to_pdc(l2::Dir d) { return d == l2::Dir::SparsePush ? pdc::Direction::SparsePush : d == l2::Dir::DensePull ? pdc::Direction::DensePull : pdc::Direction::DensePullSparsePush; }
static pdc::Parallelization to_pdc(l2::Par p) { return p == l2::Par::StaticVertex ? pdc::Parallelization::StaticVertexParallel : p == l2::Par::DynamicVertex ? pdc::Parallelization::DynamicVertexParallel : pdc::Parallelization::EdgeAwareDynamicVertexParallel; }

static std::vector<Cand> register_layer1(const pdc::CSRGraph& g, const pdc::PRDeltaParams& prm) {
    std::vector<Cand> v;
    for (auto d : {l2::Dir::Hybrid, l2::Dir::DensePull, l2::Dir::SparsePush})
        for (auto p : {l2::Par::StaticVertex, l2::Par::DynamicVertex, l2::Par::EdgeAwareDynamicVertex}) {
            Cand c{Layer::Layer1, d, p, l2::Simd::OmpSimd, std::string("L1/") + dn(d) + "/" + pn(p), {}, {}};
            auto cfg = [=](int T) { pdc::ScheduleConfig k; k.direction = to_pdc(d); k.parallelization = to_pdc(p);
                                    k.layout = pdc::Layout::CSR; k.num_threads = T; return k; };
            c.bfs = [&g, cfg](vid s, int T) { return pdc::bfs_omp(g, s, cfg(T)).level; };
            c.pr  = [&g, cfg, prm](int T) { return pdc::pagerank_delta_omp(g, prm, cfg(T)); };
            v.push_back(std::move(c));
        }
    return v;
}
// Layer 2 reports |frontier| AFTER each iteration; Member 1 records it at the START of each iteration.
static pdc::PRDeltaResult to_pdc_result(const l2::PRResult& r, size_t n) {
    pdc::PRDeltaResult o; o.rank = r.rank; o.iterations = r.iterations;
    o.frontier_sizes.resize(r.iterations);
    for (int i = 0; i < r.iterations; ++i) o.frontier_sizes[i] = i == 0 ? n : r.frontier_sizes[i - 1];
    return o;
}
static std::vector<Cand> register_layer2(const vs::Graph& g, bool full, size_t static_below, const l2::PRParams& P) {
    std::vector<Cand> v; std::vector<l2::Par> pars{l2::Par::StaticVertex, l2::Par::EdgeAwareDynamicVertex};
    if (full) pars.insert(pars.begin() + 1, l2::Par::DynamicVertex);
    for (auto d : {l2::Dir::Hybrid, l2::Dir::DensePull, l2::Dir::SparsePush})
        for (auto p : pars) for (auto s : {l2::Simd::OmpSimd, l2::Simd::Avx2}) {
            Cand c{Layer::Layer2, d, p, s, std::string("L2/") + dn(d) + "/" + pn(p) + "/" + sn(s), {}, {}};
            auto cfg = [=](int T) { l2::Config k; k.dir = d; k.par = p; k.simd = s; k.threads = T; k.static_below = static_below; return k; };
            c.bfs = [&g, cfg](vid src, int T) { return l2::bfs(g, src, cfg(T)).level; };
            c.pr  = [&g, cfg, P](int T) { return to_pdc_result(l2::pagerank_delta(g, P, cfg(T)), g.n); };
            v.push_back(std::move(c));
        }
    return v;
}
// Same rules as Member 1's gate: L1 error < 1e-6, same iteration count, frontier sizes within tolerance.
static bool gate_bfs(const std::vector<int32_t>& a, const std::vector<int32_t>& b) { return a == b; }
static bool gate_pr(const pdc::PRDeltaResult& t, const pdc::PRDeltaResult& s) {
    if (t.rank.size() != s.rank.size() || t.iterations != s.iterations || t.frontier_sizes.size() != s.frontier_sizes.size()) return false;
    double l1 = 0; for (size_t i = 0; i < s.rank.size(); ++i) l1 += std::fabs(t.rank[i] - s.rank[i]);
    if (!(l1 < 1e-6)) return false;                                            // also rejects NaN
    size_t tol = 2 + s.rank.size() / 1000;
    for (size_t i = 0; i < s.frontier_sizes.size(); ++i) {
        size_t a = t.frontier_sizes[i], b = s.frontier_sizes[i];
        if ((a > b ? a - b : b - a) > tol) return false; }
    return true;
}
static int find_cand(const std::vector<Cand>& cs, const std::vector<double>& tm,
                     const l3::Route& r, bool& fallback) {
    fallback = false;
    for (size_t i = 0; i < cs.size(); ++i)
        if (tm[i] != INF && cs[i].layer == r.layer && cs[i].dir == r.dir && cs[i].par == r.par && (r.layer == Layer::Layer1 || cs[i].simd == r.simd)) return (int)i;
    fallback = true;
    l2::Par alt = r.par == l2::Par::EdgeAwareDynamicVertex ? l2::Par::DynamicVertex : r.par;
    for (size_t i = 0; i < cs.size(); ++i)
        if (tm[i] != INF && cs[i].layer == r.layer && cs[i].dir == r.dir && cs[i].par == alt && (r.layer == Layer::Layer1 || cs[i].simd == r.simd)) return (int)i;
    for (size_t i = 0; i < cs.size(); ++i) if (tm[i] != INF && cs[i].layer == r.layer && cs[i].dir == r.dir) return (int)i;
    return -1;
}

struct Meas {
    bool ok = false, slow = false;
    double mn = -1, med = -1, p25 = -1, p75 = -1;
    int trials = 0;
};
static double percentile(const std::vector<double>& sorted, double p) {
    const double index = p * (sorted.size() - 1);
    const size_t lo = static_cast<size_t>(index);
    const size_t hi = std::min(lo + 1, sorted.size() - 1);
    return sorted[lo] + (index - lo) * (sorted[hi] - sorted[lo]);
}
template <class Run, class Gate>
static Meas measure(Run&& run, Gate&& gate, double seq_ms, int trials, double slow_factor) {
    Meas m; double t0 = now_ms(); auto r = run(); double t = now_ms() - t0;
    m.ok = gate(r); if (!m.ok) return m;
    std::vector<double> ts{t};
    if (t > slow_factor * seq_ms) { m.slow = true; }                // do not repeat pathological runs
    else for (int i = 1; i < trials; ++i) { t0 = now_ms(); run(); ts.push_back(now_ms() - t0); }
    std::sort(ts.begin(), ts.end());
    m.mn = ts.front();
    const size_t mid = ts.size() / 2;
    m.med = ts.size() % 2 ? ts[mid] : 0.5 * (ts[mid - 1] + ts[mid]);
    m.p25 = percentile(ts, 0.25);
    m.p75 = percentile(ts, 0.75);
    m.trials = static_cast<int>(ts.size());
    return m;
}

int main(int argc, char** argv) {
    std::string graphs = "rmat:16:16,grid:300:300", out_csv = "results/bench.csv", algos = "bfs,prdelta", set = "core";
    std::vector<int> threads{1, 2, 4, 8, 12}; int trials = 5; double slow_factor = 20;
    bool skip_dense_pull_bfs = false, usa_road_focused = false, reorder_degree = false;
    l3::SelectorParams SP;
    for (int i = 1; i < argc; ++i) {
        auto nx = [&]() { return std::string(i + 1 < argc ? argv[++i] : ""); };
        std::string a = argv[i];
        if (a == "--graphs") graphs = nx(); else if (a == "--out") out_csv = nx(); else if (a == "--algos") algos = nx();
        else if (a == "--set") set = nx(); else if (a == "--trials") trials = atoi(nx().c_str());
        else if (a == "--slow-factor") slow_factor = atof(nx().c_str()); 
        else if (a == "--skip-dense-pull-bfs") skip_dense_pull_bfs = true;
        else if (a == "--usa-road-focused") usa_road_focused = true;
        else if (a == "--reorder") {
            std::string mode = nx();
            if (mode == "degree") reorder_degree = true;
            else if (mode != "none") {
                fprintf(stderr, "unsupported reordering mode: %s (expected degree or none)\n", mode.c_str());
                return 2;
            }
        }
        else if (a == "--threads") { threads.clear(); std::stringstream ss(nx()); std::string t; while (std::getline(ss, t, ',')) threads.push_back(atoi(t.c_str())); }
        else if (a == "--static-below") SP.static_below = atol(nx().c_str());
        else if (a == "--low-avg-deg") SP.low_avg_deg = atof(nx().c_str());
        else if (a == "--uniform-skew") SP.uniform_skew = atof(nx().c_str());
        else if (a == "--uniform-l2-skew") SP.uniform_l2_skew = atof(nx().c_str());
        else if (a == "--skewed-skew") SP.skewed_skew = atof(nx().c_str());
        else if (a == "--avx2-max-threads") SP.avx2_max_threads = atoi(nx().c_str());
    }
    std::ofstream csv(out_csv);
    if (!csv) { fprintf(stderr, "cannot open %s (mkdir results ?)\n", out_csv.c_str()); return 2; }
    csv << "graph,n,m,avg_deg,max_deg,skew,topology,algo,layer,config,dir,par,simd,threads,min_ms,median_ms,seq_ms,speedup,efficiency,gate,slow,oracle_ms,regret,p25_ms,p75_ms,trials,reorder_ms,reorder\n";
    printf("hardware threads: %d | trials=%d | set=%s | slow-factor=%.0f\n", omp_get_num_procs(), trials, set.c_str(), slow_factor);

    int fails = 0; std::map<std::string, std::vector<double>> regrets;       // router -> regrets
    std::stringstream gs(graphs); std::string gtok;
    while (std::getline(gs, gtok, ',')) {
        std::string spec = gtok; std::vector<int> th = threads;               // "rmat:16:16@4" = only 4 threads (weak scaling)
        size_t at = gtok.find('@'); if (at != std::string::npos) { spec = gtok.substr(0, at); th = {atoi(gtok.c_str() + at + 1)}; }
        pdc::CSRGraph G = pdc::is_synthetic_spec(spec) ? pdc::make_synthetic(spec) : pdc::load_graph(spec);   // Member 1's loaders
        const vid original_src = pdc::pick_default_source(G);
        double reorder_ms = 0.0;
        const char* reorder_name = "none";
        vid src = original_src;
        if (reorder_degree) {
            const double reorder_start = now_ms();
            auto reordered = pdc::reorder_by_degree(G);
            reorder_ms = now_ms() - reorder_start;
            src = reordered.second[original_src];
            G = std::move(reordered.first);
            reorder_name = "degree";
        }
        const vid n = G.num_vertices;
        if (!G.has_in_csr()) { fprintf(stderr, "graph has no incoming CSR\n"); return 2; }
        vs::Graph vg = vs::build_graph(n, G.out_offsets.data(), G.out_edges.data(), G.in_offsets.data(), G.in_edges.data());
        auto M = l3::compute_metrics(n, G.out_offsets.data()); auto topo = l3::classify(M, SP);
        printf("\n=== %s: n=%u m=%llu avg_deg=%.2f max_deg=%.0f skew=%.1f cv=%.2f -> %s\n", spec.c_str(), n, (unsigned long long)M.m, M.avg_deg, M.max_deg, M.skew, M.cv, l3::topo_name(topo));
        pdc::PRDeltaParams prm;                                                    // Member 1's defaults (damping, epsilon, max_iterations)
        l2::PRParams P; P.damping = prm.damping; P.eps2 = prm.epsilon; P.max_iter = prm.max_iterations;
        std::vector<Cand> cands = register_layer1(G, prm); auto c2 = register_layer2(vg, set == "full", SP.static_below, P);
        for (auto& c : c2) cands.push_back(std::move(c));

        auto bref = pdc::bfs_sequential_csr(G, src).level; auto pref = pdc::pagerank_delta_sequential_push(G, prm);
        double sb = 1e300, sp = 1e300;
        for (int t = 0; t < std::max(3, trials); ++t) { double a = now_ms(); bref = pdc::bfs_sequential_csr(G, src).level; sb = std::min(sb, now_ms() - a);
                                                           a = now_ms(); pref = pdc::pagerank_delta_sequential_push(G, prm); sp = std::min(sp, now_ms() - a); }
        printf("sequential baseline: BFS %.2f ms | PRDelta %.2f ms (%d iters)\n", sb, sp, pref.iterations);
        printf("preprocessing: reorder=%s %.3f ms (excluded from kernel timings)\n", reorder_name, reorder_ms);
        char pre[256];
        snprintf(pre, sizeof pre, "%s,%u,%llu,%.4f,%.0f,%.3f,%s", spec.c_str(), n, (unsigned long long)M.m, M.avg_deg, M.max_deg, M.skew, l3::topo_name(topo));

        for (int algo = 0; algo < 2; ++algo) {
            if (algo == 0 && algos.find("bfs") == std::string::npos) continue;
            if (algo == 1 && algos.find("pr") == std::string::npos) continue;
            const char* an = algo ? "prdelta" : "bfs"; const double seq = algo ? sp : sb;
            for (int p : th) {
                std::vector<double> tm(cands.size(), INF);
                std::vector<Meas> measurements(cands.size());
                for (size_t ci = 0; ci < cands.size(); ++ci) {
                    auto& c = cands[ci]; Meas m;
                    if (algo == 0 && skip_dense_pull_bfs && c.dir == l2::Dir::DensePull) continue;
                    if (usa_road_focused &&
                        (c.par != l2::Par::EdgeAwareDynamicVertex ||
                         (c.layer == Layer::Layer2 && c.simd != l2::Simd::Avx2) ||
                         (algo == 0 && c.dir == l2::Dir::DensePull)))
                        continue;
                    if (algo == 0) m = measure([&] { return c.bfs(src, p); }, [&](const std::vector<int32_t>& r) { return gate_bfs(r, bref); }, seq, trials, slow_factor);
                    else           m = measure([&] { return c.pr(p); }, [&](const pdc::PRDeltaResult& r) { return gate_pr(r, pref); }, seq, trials, slow_factor);
                    measurements[ci] = m;
                    if (!m.ok) ++fails; else tm[ci] = m.mn;
                    csv << pre << ',' << an << ',' << (c.layer == Layer::Layer1 ? "L1" : "L2") << ',' << c.name << ',' << dn(c.dir) << ',' << pn(c.par) << ',' << sn(c.simd) << ','
                        << p << ',' << m.mn << ',' << m.med << ',' << seq << ',' << (m.ok ? seq / m.mn : 0) << ',' << (m.ok ? seq / m.mn / p : 0) << ',' << (m.ok ? "PASS" : "FAIL") << ',' << m.slow << ",,,";
                    if (m.ok) csv << m.p25 << ',' << m.p75 << ',' << m.trials;
                    else csv << ",,0";
                    csv << ',' << reorder_ms << ',' << reorder_name << '\n';
                    csv.flush();
                    if (!m.ok) printf("  FAIL %s %s p=%d\n", an, c.name.c_str(), p);
                }
                size_t best = std::min_element(tm.begin(), tm.end()) - tm.begin(); double oracle = tm[best];
                printf("[%s p=%-2d] oracle: %-70s %9.2f ms (%.2fx)\n", an, p, cands[best].name.c_str(), oracle, seq / oracle);
                struct R { const char* nm; l3::Route r; };
                for (auto& rr : {R{"L3-measured", l3::route_measured(M, algo ? Algo::PRDelta : Algo::BFS, p, SP)}, R{"L3-spec", l3::route_spec(M, algo ? Algo::PRDelta : Algo::BFS, p, SP)}, R{"L3-v3", l3::route_v3(M, algo ? Algo::PRDelta : Algo::BFS, p, SP)}}) {
                    bool fb; int ci = find_cand(cands, tm, rr.r, fb);
                    if (ci < 0 || tm[ci] == INF) { printf("          %-12s -> no usable candidate\n", rr.nm); continue; }
                    double regret = tm[ci] / oracle; regrets[rr.nm].push_back(regret);
                    printf("          %-12s -> %-70s %9.2f ms  regret %.2fx%s\n", rr.nm, cands[ci].name.c_str(), tm[ci], regret, fb ? " (fallback cand)" : "");
                    csv << pre << ',' << an << ',' << rr.nm << ',' << cands[ci].name << ',' << dn(cands[ci].dir) << ',' << pn(cands[ci].par) << ',' << sn(cands[ci].simd) << ',' << p << ','
                        << tm[ci] << ',' << measurements[ci].med << ',' << seq << ',' << seq / tm[ci] << ',' << seq / tm[ci] / p << ",PASS,0," << oracle << ',' << regret << ','
                        << measurements[ci].p25 << ',' << measurements[ci].p75 << ',' << measurements[ci].trials
                        << ',' << reorder_ms << ',' << reorder_name << "\n";
                    csv.flush();
                }
            }
        }
    }
    printf("\n--- router regret = router time / best-config time (1.00 = always picked the best) ---\n");
    for (auto& kv : regrets) { double lg = 0, mx = 0; for (double r : kv.second) { lg += std::log(r); mx = std::max(mx, r); }
        printf("%-12s geometric mean %.2fx | worst %.2fx | over %zu cases\n", kv.first.c_str(), std::exp(lg / kv.second.size()), mx, kv.second.size()); }
    printf("\nBENCH %s (%d gate failures) -> %s\n", fails ? "FAILED" : "OK", fails, out_csv.c_str());
    return fails ? 1 : 0;
}
