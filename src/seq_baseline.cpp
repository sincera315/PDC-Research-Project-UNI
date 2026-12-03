// seq_baseline.cpp -- Sequential CSR baseline: scalar, single-threaded.
// No OpenMP, no SIMD intrinsics, no vectorization pragmas.  The Makefile also compiles this
// file with -fno-tree-vectorize -fno-tree-slp-vectorize so that -O3 cannot auto-vectorize
// the baseline and inflate later SIMD speedups.
#include "graph_api.h"

#include <cmath>
#include <stdexcept>

namespace pdc {

// ------------------------------------------------------------------------ BFS
// Top-down level-synchronous BFS over outgoing CSR with a FIFO queue.
BFSResult bfs_sequential_csr(const CSRGraph& g, vid_t src) {
  const vid_t n = g.num_vertices;
  if (src >= n) throw std::out_of_range("bfs_sequential_csr: source out of range");
  BFSResult r;
  r.level.assign(n, kUnreached);
  r.parent.assign(n, kUnreached);
  std::vector<vid_t> queue;
  queue.reserve(n);
  queue.push_back(src);
  r.level[src] = 0;
  r.parent[src] = std::int32_t(src);
  for (std::size_t head = 0; head < queue.size(); ++head) {
    const vid_t u = queue[head];
    const std::int32_t next = r.level[u] + 1;
    for (const vid_t* p = g.out_begin(u); p != g.out_end(u); ++p) {
      const vid_t v = *p;
      if (r.level[v] == kUnreached) {
        r.level[v] = next;
        r.parent[v] = std::int32_t(u);
        queue.push_back(v);
      }
    }
  }
  r.num_reached = vid_t(queue.size());
  r.max_level = r.level[queue.back()];
  return r;
}

// ---------------------------------------------------------------- PageRankDelta
// SparsePush reference: active vertices scatter delta/outdeg to outgoing neighbours.
PRDeltaResult pagerank_delta_sequential_push(const CSRGraph& g, const PRDeltaParams& p) {
  const vid_t n = g.num_vertices;
  const double one_over_n = n ? 1.0 / double(n) : 0.0;
  PRDeltaResult r;
  r.rank.assign(n, one_over_n);
  std::vector<double> delta(n, one_over_n), ngh_sum(n, 0.0);
  std::vector<vid_t> frontier(n), next;
  for (vid_t v = 0; v < n; ++v) frontier[v] = v;

  for (int iter = 0; iter < p.max_iterations && !frontier.empty(); ++iter) {
    r.frontier_sizes.push_back(frontier.size());
    for (vid_t v = 0; v < n; ++v) ngh_sum[v] = 0.0;
    for (vid_t u : frontier) {
      const eid_t deg = g.out_degree(u);
      if (deg == 0) continue;
      const double contrib = delta[u] / double(deg);
      for (const vid_t* q = g.out_begin(u); q != g.out_end(u); ++q) ngh_sum[*q] += contrib;
    }
    next.clear();
    for (vid_t v = 0; v < n; ++v)
      if (pr_delta_update_vertex(iter, ngh_sum[v], p, one_over_n, r.rank[v], delta[v]))
        next.push_back(v);
    frontier.swap(next);
  }
  r.iterations = int(r.frontier_sizes.size());
  return r;
}

// DensePull baseline: each destination reads its incoming neighbours (needs in-CSR).
// Used to validate the incoming CSR and as the semantic reference for DensePull schedules.
PRDeltaResult pagerank_delta_sequential_pull(const CSRGraph& g, const PRDeltaParams& p) {
  if (!g.has_in_csr()) throw std::runtime_error("pull baseline requires incoming CSR");
  const vid_t n = g.num_vertices;
  const double one_over_n = n ? 1.0 / double(n) : 0.0;
  PRDeltaResult r;
  r.rank.assign(n, one_over_n);
  std::vector<double> delta(n, one_over_n), ngh_sum(n, 0.0);
  std::vector<std::uint8_t> active(n, 1), next_active(n, 0);
  std::size_t active_count = n;

  for (int iter = 0; iter < p.max_iterations && active_count > 0; ++iter) {
    r.frontier_sizes.push_back(active_count);
    for (vid_t v = 0; v < n; ++v) {
      double sum = 0.0;
      for (const vid_t* q = g.in_begin(v); q != g.in_end(v); ++q) {
        const vid_t u = *q;
        if (active[u]) sum += delta[u] / double(g.out_degree(u));  // out_degree(u) >= 1 here
      }
      ngh_sum[v] = sum;  // no atomics: v owns its slot
    }
    active_count = 0;
    for (vid_t v = 0; v < n; ++v) {
      const bool a = pr_delta_update_vertex(iter, ngh_sum[v], p, one_over_n, r.rank[v], delta[v]);
      next_active[v] = a ? 1 : 0;
      active_count += a ? 1 : 0;
    }
    active.swap(next_active);
  }
  r.iterations = int(r.frontier_sizes.size());
  return r;
}

}  // namespace pdc
