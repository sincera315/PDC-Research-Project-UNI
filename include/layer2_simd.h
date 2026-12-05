// layer2_simd.h -- Member 2: Layer 2 kernels on Vector-Sparse layouts (AVX2, 4 x 64-bit lanes)
#pragma once
#include "vector_sparse.h"
#include "pr_semantics.h"
#include <vector>

namespace l2 {

enum class Dir  { SparsePush, DensePull, Hybrid };          // Hybrid = DensePull-SparsePush
enum class Par  { StaticVertex, DynamicVertex, EdgeAwareDynamicVertex };
enum class Simd { OmpSimd, Avx2 };   // OmpSimd: '#pragma omp simd' loops; Avx2: explicit gathers

struct Config {
    Dir    dir  = Dir::Hybrid;
    Par    par  = Par::EdgeAwareDynamicVertex;
    Simd   simd = Simd::Avx2;
    int    threads = 1;
    double hybrid_threshold = 0.05;     // pull if sum(out-degree of frontier) > thr * m  (same as Layer 1)
    size_t dynamic_grain    = 1024;     // vertices (or frontier entries) per chunk for DynamicVertex
    vs::eoff serial_cutoff_edges = 2048; // BFS sparse-push levels below this edge count run serially; 0 disables
    bool   conflict_free_push = true;   // use the per-vector CFREE flag in SparsePush
    size_t static_below = 0;            // work lists shorter than this use static-vertex-parallel (0 = off)
};

struct BFSResult { std::vector<int32_t> level; std::vector<vs::vid> parent; };   // level -1 = unreached
struct PRResult  { std::vector<double> rank; int iterations = 0; std::vector<size_t> frontier_sizes; };

BFSResult bfs(const vs::Graph& g, vs::vid src, const Config& c);
PRResult  pagerank_delta(const vs::Graph& g, const PRParams& p, const Config& c);

}  // namespace l2
