// layer1_omp.h -- Layer 1: OpenMP multi-core schedules (thread-level parallelism only, no SIMD).
// Compile this layer with -fopenmp.  Layout is always CSR.
#pragma once
#include "graph_api.h"

namespace pdc {

// Edge-aware chunking: split indices [0,n) into contiguous chunks holding ~target_edges edges each.
// `offsets` is a CSR-style prefix array of length n+1 (out_offsets, in_offsets, or a prefix sum of
// frontier out-degrees).  Returns boundaries b[0]=0 < b[1] < ... < b[k]=n; a vertex whose degree
// exceeds target_edges becomes a chunk of its own.  Cost: O(k log n).
std::vector<std::size_t> partition_by_edges(const eid_t* offsets, std::size_t n, eid_t target_edges);

// Honors cfg.direction (SparsePush | DensePull | DensePull-SparsePush), cfg.parallelization
// (static-vertex-parallel | dynamic-vertex-parallel | edge-aware-dynamic-vertex-parallel),
// cfg.num_threads, cfg.grain_size, cfg.target_edges_per_chunk, cfg.serial_cutoff_edges,
// cfg.hybrid_threshold.
BFSResult bfs_omp(const CSRGraph& g, vid_t src, const ScheduleConfig& cfg);
PRDeltaResult pagerank_delta_omp(const CSRGraph& g, const PRDeltaParams& p, const ScheduleConfig& cfg);

}  // namespace pdc
