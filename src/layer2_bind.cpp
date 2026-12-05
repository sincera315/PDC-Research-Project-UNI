// layer2_bind.cpp -- Adapter between Member 1's CSRGraph/ScheduleConfig/Correctness Gate
// and Member 2's Vector-Sparse Layer 2 kernels.
#include "layer2_bind.h"

#include <algorithm>
#include <stdexcept>

namespace pdc {
namespace {

l2::Config to_l2_config(const ScheduleConfig& cfg, l2::Simd simd, bool conflict_free_push) {
  l2::Config lc;
  switch (cfg.direction) {
    case Direction::SparsePush: lc.dir = l2::Dir::SparsePush; break;
    case Direction::DensePull: lc.dir = l2::Dir::DensePull; break;
    case Direction::DensePullSparsePush: lc.dir = l2::Dir::Hybrid; break;
  }
  switch (cfg.parallelization) {
    case Parallelization::Sequential:
      lc.par = l2::Par::StaticVertex;
      lc.threads = 1;
      break;
    case Parallelization::StaticVertexParallel:
      lc.par = l2::Par::StaticVertex;
      lc.threads = std::max(1, cfg.num_threads);
      break;
    case Parallelization::DynamicVertexParallel:
      lc.par = l2::Par::DynamicVertex;
      lc.threads = std::max(1, cfg.num_threads);
      break;
    case Parallelization::EdgeAwareDynamicVertexParallel:
      lc.par = l2::Par::EdgeAwareDynamicVertex;
      lc.threads = std::max(1, cfg.num_threads);
      break;
  }
  lc.simd = simd;
  lc.hybrid_threshold = cfg.hybrid_threshold;
  lc.dynamic_grain = std::size_t(std::max(1, cfg.grain_size));
  lc.serial_cutoff_edges = cfg.serial_cutoff_edges;
  lc.conflict_free_push = conflict_free_push;
  return lc;
}

}  // namespace

vs::Graph make_vs(const CSRGraph& g) {
  if (!g.has_in_csr())
    throw std::runtime_error("make_vs: CSRGraph requires incoming CSR (build_incoming = true)");
  return vs::build_graph(g.num_vertices, g.out_offsets.data(), g.out_edges.data(),
                         g.in_offsets.data(), g.in_edges.data());
}

BFSKernel make_l2_bfs(const vs::Graph& vg, l2::Simd simd, bool conflict_free_push) {
  return [&vg, simd, conflict_free_push](const CSRGraph& g, vid_t src,
                                         const ScheduleConfig& cfg) -> BFSResult {
    if (src >= g.num_vertices) throw std::out_of_range("l2::bfs: source out of range");
    const l2::Config lc = to_l2_config(cfg, simd, conflict_free_push);
    l2::BFSResult r = l2::bfs(vg, src, lc);

    BFSResult out;
    out.level = std::move(r.level);
    out.parent.resize(r.parent.size());
    vid_t reached = 0;
    std::int32_t max_lv = 0;
    for (std::size_t i = 0; i < out.level.size(); ++i) {
      const std::int32_t lv = out.level[i];
      if (lv != kUnreached) {
        ++reached;
        if (lv > max_lv) max_lv = lv;
      }
      if (i < r.parent.size()) {
        out.parent[i] = (r.parent[i] == 0xFFFFFFFFu) ? kUnreached : std::int32_t(r.parent[i]);
      }
    }
    out.num_reached = reached;
    out.max_level = max_lv;
    return out;
  };
}

PRDeltaKernel make_l2_pagerank_delta(const vs::Graph& vg, l2::Simd simd, bool conflict_free_push) {
  return [&vg, simd, conflict_free_push](const CSRGraph& g, const PRDeltaParams& p,
                                         const ScheduleConfig& cfg) -> PRDeltaResult {
    const l2::Config lc = to_l2_config(cfg, simd, conflict_free_push);
    const l2::PRParams lp{p.damping, 0.0, p.epsilon, p.max_iterations};
    l2::PRResult r = l2::pagerank_delta(vg, lp, lc);

    PRDeltaResult out;
    out.rank = std::move(r.rank);
    out.frontier_sizes.resize(r.iterations);
    for (int i = 0; i < r.iterations; ++i)
      out.frontier_sizes[i] = i == 0 ? g.num_vertices : r.frontier_sizes[i - 1];
    out.iterations = r.iterations;
    return out;
  };
}

}  // namespace pdc
