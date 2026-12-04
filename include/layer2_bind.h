// layer2_bind.h -- Wires Member 2's Vector-Sparse Layer 2 kernels into Member 1's
// graph_api.h contracts (CSRGraph, BFSKernel, PRDeltaKernel, Correctness Gate).
#pragma once

#include "graph_api.h"
#include "layer2_simd.h"

namespace pdc {

vs::Graph make_vs(const CSRGraph& g);

BFSKernel make_l2_bfs(const vs::Graph& vg, l2::Simd simd = l2::Simd::Avx2,
                      bool conflict_free_push = true);

PRDeltaKernel make_l2_pagerank_delta(const vs::Graph& vg, l2::Simd simd = l2::Simd::Avx2,
                                     bool conflict_free_push = true);

}  // namespace pdc
