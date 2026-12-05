// adaptive_selector.h -- Member 3: Layer 3 Adaptive Topology Selector
// Looks at graph topology (average degree, degree skew) ONCE at the top of execution and routes
// to Layer 1 (OpenMP on CSR) or Layer 2 (Vector-Sparse + SIMD + OpenMP). The per-iteration
// frontier/out-degree switch (DensePull <-> SparsePush) stays inside the Hybrid schedules and is
// controlled by Route::hybrid_threshold.
//
// Two rules are provided so the report can compare them with data:
//   route_measured()  defaults taken from the i5-1235U measurements (LiveJournal, grid, R-MAT)
//   route_spec()      the original project hypothesis: uniform low-degree -> Layer 2,
//                     skewed -> Layer 1
#pragma once
#include "layer2_simd.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace l3 {

enum class Layer    { Layer1, Layer2 };
enum class Algo     { BFS, PRDelta };
enum class Topology { UniformLowDegree, Moderate, Skewed };

struct TopologyMetrics {
    uint64_t n = 0, m = 0;
    double avg_deg = 0, max_deg = 0, p99_deg = 0, cv = 0;   // cv = stddev / mean of out-degree
    double skew = 0;                                         // max_deg / avg_deg
};

// O(n) (+ nth_element for p99). off = outgoing CSR offsets, n+1 entries.
inline TopologyMetrics compute_metrics(uint64_t n, const uint64_t* off) {
    TopologyMetrics t; t.n = n; t.m = off[n];
    if (!n) return t;
    t.avg_deg = (double)t.m / (double)n;
    std::vector<uint32_t> d(n); double var = 0; uint32_t mx = 0;
    for (uint64_t v = 0; v < n; ++v) {
        d[v] = (uint32_t)(off[v + 1] - off[v]); mx = std::max(mx, d[v]);
        double x = d[v] - t.avg_deg; var += x * x;
    }
    t.max_deg = mx; t.cv = t.avg_deg > 0 ? std::sqrt(var / n) / t.avg_deg : 0;
    size_t k = std::min<size_t>(n - 1, (size_t)(0.99 * n));
    std::nth_element(d.begin(), d.begin() + k, d.end()); t.p99_deg = d[k];
    t.skew = t.avg_deg > 0 ? t.max_deg / t.avg_deg : 0;
    return t;
}

struct SelectorParams {
    double low_avg_deg   = 6.0;    // below this average degree a graph can be "uniform low-degree"
    double uniform_skew  = 16.0;   // ... if max/avg degree is also below this (grid: 1.0, USAroad ~4)
    double uniform_l2_skew = 2.0;  // split near-regular graphs from irregular low-degree road graphs
    double skewed_skew   = 64.0;   // at/above this max/avg degree the graph is "skewed" (LJ ~1400, R-MAT ~1000)
    int    avx2_max_threads = 8;   // above this, use '#pragma omp simd' instead of explicit AVX2 gathers
                                   // (LiveJournal t12: avx2 PRDelta got slower; E-cores gather poorly - 1 trial)
    double hybrid_threshold = 0.05;
    size_t static_below = 0;       // see l2::Config::static_below (0 = off)
};

struct Route {
    Layer layer = Layer::Layer1;
    l2::Dir dir = l2::Dir::Hybrid;
    l2::Par par = l2::Par::DynamicVertex;
    l2::Simd simd = l2::Simd::OmpSimd;     // Layer 2 only
    double hybrid_threshold = 0.05;
    size_t static_below = 0;
    Topology topo = Topology::Moderate;
    std::string reason;
};

inline Topology classify(const TopologyMetrics& t, const SelectorParams& p) {
    if (t.avg_deg < p.low_avg_deg && t.skew < p.uniform_skew) return Topology::UniformLowDegree;
    if (t.avg_deg >= p.low_avg_deg && t.skew >= p.skewed_skew) return Topology::Skewed;
    return Topology::Moderate;
}
inline const char* topo_name(Topology t) {
    return t == Topology::UniformLowDegree ? "uniform-low-degree" : t == Topology::Skewed ? "skewed" : "moderate";
}

// --- measured rule (defaults come from your i5-1235U results; re-tune thresholds with bench_suite) ---
inline Route route_measured(const TopologyMetrics& t, Algo algo, int threads, const SelectorParams& p = {}) {
    Route r; r.topo = classify(t, p); r.hybrid_threshold = p.hybrid_threshold; r.static_below = p.static_below;
    switch (r.topo) {
    case Topology::UniformLowDegree:       // grid: tiny frontiers, 4 edges/vertex; Layer 1 static hybrid was fastest
        r.layer = Layer::Layer1; r.dir = l2::Dir::Hybrid; r.par = l2::Par::StaticVertex;
        r.reason = "low avg degree and no hubs: scalar CSR + static chunks; per-level setup cost dominates"; break;
    case Topology::Skewed:                 // LiveJournal / R-MAT: no-atomic pull on Vector-Sparse + edge-aware chunks
        r.layer = Layer::Layer2; r.dir = l2::Dir::Hybrid; r.par = l2::Par::EdgeAwareDynamicVertex;
        r.simd = threads <= p.avx2_max_threads ? l2::Simd::Avx2 : l2::Simd::OmpSimd;
        r.reason = "hubs present: Vector-Sparse DensePull-SparsePush with edge-aware chunking";
        if (algo == Algo::BFS && threads >= 4) { r.layer = Layer::Layer1; r.par = l2::Par::DynamicVertex; r.reason = "BFS on skewed graph at p>=4: Layer 1 hybrid, dynamic chunks (measured faster than Layer 2)"; }
        break;
    default:
        r.layer = Layer::Layer1; r.dir = l2::Dir::Hybrid; r.par = l2::Par::DynamicVertex;
        r.reason = "no measured evidence for Layer 2 here: conservative Layer 1 hybrid, dynamic chunks"; break;
    }
    return r;
}

// --- original hypothesis, kept for comparison ---
inline Route route_spec(const TopologyMetrics& t, Algo, int threads, const SelectorParams& p = {}) {
    Route r; r.topo = classify(t, p); r.hybrid_threshold = p.hybrid_threshold; r.static_below = p.static_below;
    if (r.topo == Topology::UniformLowDegree) {
        r.layer = Layer::Layer2; r.dir = l2::Dir::Hybrid; r.par = l2::Par::EdgeAwareDynamicVertex;
        r.simd = threads <= p.avx2_max_threads ? l2::Simd::Avx2 : l2::Simd::OmpSimd;
        r.reason = "spec: uniform low-degree -> Vector-Sparse SIMD + OpenMP";
    } else {
        r.layer = Layer::Layer1; r.dir = l2::Dir::Hybrid; r.par = l2::Par::EdgeAwareDynamicVertex;
        r.reason = "spec: skewed/other -> edge-aware OpenMP hybrid push-pull";
    }
    return r;
}

// v3 separates near-regular grids from irregular low-degree road graphs, which
// share the old topology label but favor different layers in the measured data.
inline Route route_v3(const TopologyMetrics& t, Algo algo, int threads, const SelectorParams& p = {}) {
    Route r = route_measured(t, algo, threads, p);
    if (r.topo != Topology::UniformLowDegree) {
        r.reason = "v3: retain the measured rule outside uniform-low-degree graphs; " + r.reason;
        return r;
    }

    if (t.skew < p.uniform_l2_skew) {
        r.layer = Layer::Layer1;
        r.dir = l2::Dir::Hybrid;
        r.par = l2::Par::StaticVertex;
        r.reason = "v3: near-regular low-degree graph -> Layer 1 static chunks";
        return r;
    }

    if (algo == Algo::BFS && threads == 1) {
        r.layer = Layer::Layer1;
        r.dir = l2::Dir::Hybrid;
        r.par = l2::Par::EdgeAwareDynamicVertex;
        r.reason = "v3: irregular low-degree BFS at p=1 -> Layer 1 edge-aware";
        return r;
    }

    r.layer = Layer::Layer2;
    r.dir = l2::Dir::Hybrid;
    r.par = l2::Par::EdgeAwareDynamicVertex;
    r.simd = threads <= p.avx2_max_threads ? l2::Simd::Avx2 : l2::Simd::OmpSimd;
    r.reason = "v3: irregular low-degree graph -> Layer 2 SIMD with edge-aware chunks";
    return r;
}
}  // namespace l3
