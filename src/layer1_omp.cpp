// layer1_omp.cpp -- OpenMP schedules for BFS and PageRankDelta.
//
//   SparsePush           frontier vertices scatter to out-neighbours.
//                          PRDelta: `#pragma omp atomic` on ngh_sum[v] (DeltaSum).
//                          BFS:     compare-and-swap on level[v] claims the vertex.
//   DensePull            every destination gathers from in-neighbours into its own slot,
//                          no atomics (PRDelta) / early-exit parent search (BFS).
//   DensePull-SparsePush per iteration: DensePull if (sum of frontier out-degrees) >
//                          hybrid_threshold * m, else SparsePush.
//   edge-aware-dynamic-vertex-parallel   chunks of ~target_edges edges, dispatched dynamically.
#include "layer1_omp.h"

#include <omp.h>

#include <stdexcept>

namespace pdc {

// ------------------------------------------------------------ edge-aware chunking
std::vector<std::size_t> partition_by_edges(const eid_t* offsets, std::size_t n, eid_t target_edges) {
  std::vector<std::size_t> b{0};
  const eid_t step = std::max<eid_t>(target_edges, 1);
  std::size_t start = 0;
  while (start < n) {
    const eid_t goal = offsets[start] + step;
    const eid_t* it = std::lower_bound(offsets + start + 1, offsets + n + 1, goal);
    const std::size_t end = std::min<std::size_t>(std::size_t(it - offsets), n);
    b.push_back(end);
    start = end;
  }
  if (b.size() == 1) b.push_back(0);  // n == 0
  return b;
}

namespace {

int threads_of(const ScheduleConfig& c) {
  return c.parallelization == Parallelization::Sequential ? 1 : std::max(1, c.num_threads);
}

// Runs body(i) for i in [0,n) under the configured vertex-parallel schedule.
// `bounds` (chunk boundaries) is required only for edge-aware-dynamic-vertex-parallel.
template <class F>
void for_range(std::size_t n, const ScheduleConfig& cfg, const std::vector<std::size_t>* bounds, F&& body) {
  const int T = threads_of(cfg);
  const long long N = (long long)n;
  const int grain = std::max(1, cfg.grain_size);
  switch (cfg.parallelization) {
    case Parallelization::Sequential: {
      for (long long i = 0; i < N; ++i) body(std::size_t(i));
      break;
    }
    case Parallelization::StaticVertexParallel: {
#pragma omp parallel for schedule(static) num_threads(T)
      for (long long i = 0; i < N; ++i) body(std::size_t(i));
      break;
    }
    case Parallelization::DynamicVertexParallel: {
#pragma omp parallel for schedule(dynamic, grain) num_threads(T)
      for (long long i = 0; i < N; ++i) body(std::size_t(i));
      break;
    }
    case Parallelization::EdgeAwareDynamicVertexParallel: {
      if (!bounds) throw std::logic_error("edge-aware schedule needs chunk bounds");
      const long long K = (long long)bounds->size() - 1;
#pragma omp parallel for schedule(dynamic, 1) num_threads(T)
      for (long long c = 0; c < K; ++c)
        for (std::size_t i = (*bounds)[c]; i < (*bounds)[c + 1]; ++i) body(i);
      break;
    }
  }
}

// Per-thread output buffer (cache-line aligned to avoid false sharing).
struct alignas(64) Local {
  std::vector<vid_t> list;
  eid_t out_deg = 0;
};

// Concatenate per-thread buffers in thread order; returns total sum of out-degrees.
eid_t gather(std::vector<Local>& local, std::vector<vid_t>& out) {
  out.clear();
  eid_t deg = 0;
  for (auto& l : local) {
    out.insert(out.end(), l.list.begin(), l.list.end());
    deg += l.out_deg;
    l.list.clear();
    l.out_deg = 0;
  }
  return deg;
}

// Edge-aware chunk boundaries over the current frontier: prefix sum of frontier out-degrees.
std::vector<std::size_t> frontier_chunks(const CSRGraph& g, const std::vector<vid_t>& frontier,
                                         eid_t target) {
  std::vector<eid_t> prefix(frontier.size() + 1, 0);
  for (std::size_t i = 0; i < frontier.size(); ++i) prefix[i + 1] = prefix[i] + g.out_degree(frontier[i]);
  return partition_by_edges(prefix.data(), frontier.size(), target);
}

inline std::int32_t load_level(const std::int32_t* p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }

bool use_pull(const ScheduleConfig& cfg, const CSRGraph& g, eid_t frontier_out_edges) {
  switch (cfg.direction) {
    case Direction::SparsePush: return false;
    case Direction::DensePull: return true;
    case Direction::DensePullSparsePush:
      return double(frontier_out_edges) > cfg.hybrid_threshold * double(g.num_edges());
  }
  return false;
}

}  // namespace

// ===================================================================== BFS
BFSResult bfs_omp(const CSRGraph& g, vid_t src, const ScheduleConfig& cfg) {
  const vid_t n = g.num_vertices;
  if (src >= n) throw std::out_of_range("bfs_omp: source out of range");
  if (cfg.direction != Direction::SparsePush && !g.has_in_csr())
    throw std::runtime_error("bfs_omp: DensePull needs incoming CSR");
  const int T = threads_of(cfg);
  const bool edge_aware = cfg.parallelization == Parallelization::EdgeAwareDynamicVertexParallel;

  BFSResult r;
  r.level.assign(n, kUnreached);
  r.parent.assign(n, kUnreached);
  std::int32_t* level = r.level.data();
  std::int32_t* parent = r.parent.data();
  level[src] = 0;
  parent[src] = std::int32_t(src);

  std::vector<std::size_t> in_bounds;  // DensePull chunks (static over the run)
  if (edge_aware && cfg.direction != Direction::SparsePush)
    in_bounds = partition_by_edges(g.in_offsets.data(), n, cfg.target_edges_per_chunk);

  std::vector<vid_t> frontier{src}, next;
  eid_t frontier_out_edges = g.out_degree(src);
  std::vector<Local> local;
  vid_t reached = 1;
  std::int32_t depth = 0;

  while (!frontier.empty()) {
    const std::int32_t next_level = depth + 1;
    if (use_pull(cfg, g, frontier_out_edges)) {
      // DensePull (bottom-up): unreached v looks for any in-neighbour on the current level.
      if (local.empty()) local.resize(T);
      for_range(n, cfg, edge_aware ? &in_bounds : nullptr, [&](std::size_t vi) {
        const vid_t v = vid_t(vi);
        if (load_level(&level[v]) != kUnreached) return;
        for (const vid_t* q = g.in_begin(v); q != g.in_end(v); ++q) {
          if (load_level(&level[*q]) == depth) {
            __atomic_store_n(&level[v], next_level, __ATOMIC_RELAXED);  // v owned by this iteration
            parent[v] = std::int32_t(*q);
            Local& mine = local[omp_get_thread_num()];
            mine.list.push_back(v);
            mine.out_deg += g.out_degree(v);
            break;
          }
        }
      });
      frontier_out_edges = gather(local, next);
    } else if (frontier_out_edges < cfg.serial_cutoff_edges) {
      // Small frontiers are cheaper to push serially; no atomics or per-thread frontier lists needed.
      next.clear();
      eid_t next_out_edges = 0;
      for (const vid_t u : frontier) {
        for (const vid_t* q = g.out_begin(u); q != g.out_end(u); ++q) {
          const vid_t v = *q;
          if (level[v] != kUnreached) continue;
          level[v] = next_level;
          parent[v] = std::int32_t(u);
          next.push_back(v);
          next_out_edges += g.out_degree(v);
        }
      }
      frontier_out_edges = next_out_edges;
    } else {
      // SparsePush (top-down): CAS on level[v] decides the single winner that sets parent[v].
      std::vector<std::size_t> bounds;
      if (edge_aware) bounds = frontier_chunks(g, frontier, cfg.target_edges_per_chunk);
      if (local.empty()) local.resize(T);

      const auto visit = [&](std::size_t i, Local& mine) {
        const vid_t u = frontier[i];
        for (const vid_t* q = g.out_begin(u); q != g.out_end(u); ++q) {
          const vid_t v = *q;
          std::int32_t expected = kUnreached;
          if (load_level(&level[v]) == kUnreached &&
              __atomic_compare_exchange_n(&level[v], &expected, next_level, false, __ATOMIC_RELAXED,
                                          __ATOMIC_RELAXED)) {
            parent[v] = std::int32_t(u);
            mine.list.push_back(v);
            mine.out_deg += g.out_degree(v);
          }
        }
      };
      for_range(frontier.size(), cfg, edge_aware ? &bounds : nullptr, [&](std::size_t i) {
        visit(i, local[omp_get_thread_num()]);
      });
      frontier_out_edges = gather(local, next);
    }
    if (next.empty()) break;
    reached += vid_t(next.size());
    frontier.swap(next);
    depth = next_level;
  }
  r.num_reached = reached;
  r.max_level = depth;
  return r;
}

// ============================================================== PageRankDelta
PRDeltaResult pagerank_delta_omp(const CSRGraph& g, const PRDeltaParams& p, const ScheduleConfig& cfg) {
  const vid_t n = g.num_vertices;
  if (cfg.direction != Direction::SparsePush && !g.has_in_csr())
    throw std::runtime_error("pagerank_delta_omp: DensePull needs incoming CSR");
  const int T = threads_of(cfg);
  const bool edge_aware = cfg.parallelization == Parallelization::EdgeAwareDynamicVertexParallel;
  const double one_over_n = n ? 1.0 / double(n) : 0.0;

  PRDeltaResult r;
  r.rank.assign(n, one_over_n);
  std::vector<double> delta(n, one_over_n), ngh_sum(n, 0.0);
  std::vector<std::uint8_t> active(n, 1), next_active(n, 0);
  std::vector<vid_t> frontier(n), next;
  for (vid_t v = 0; v < n; ++v) frontier[v] = v;
  eid_t frontier_out_edges = g.num_edges();
  std::vector<Local> local(T);

  std::vector<std::size_t> in_bounds;
  if (edge_aware && cfg.direction != Direction::SparsePush)
    in_bounds = partition_by_edges(g.in_offsets.data(), n, cfg.target_edges_per_chunk);

  double* rank = r.rank.data();
  double* dl = delta.data();
  double* sum = ngh_sum.data();

  for (int iter = 0; iter < p.max_iterations && !frontier.empty(); ++iter) {
    r.frontier_sizes.push_back(frontier.size());

    if (use_pull(cfg, g, frontier_out_edges)) {
      // DensePull: each destination owns ngh_sum[v]; no atomics.
      for_range(n, cfg, edge_aware ? &in_bounds : nullptr, [&](std::size_t vi) {
        const vid_t v = vid_t(vi);
        double s = 0.0;
        for (const vid_t* q = g.in_begin(v); q != g.in_end(v); ++q)
          if (active[*q]) s += dl[*q] / double(g.out_degree(*q));
        sum[v] = s;
      });
    } else {
      // SparsePush: zero DeltaSum, then scatter with atomic adds.
#pragma omp parallel for schedule(static) num_threads(T)
      for (long long v = 0; v < (long long)n; ++v) sum[v] = 0.0;
      std::vector<std::size_t> bounds;
      if (edge_aware) bounds = frontier_chunks(g, frontier, cfg.target_edges_per_chunk);
      for_range(frontier.size(), cfg, edge_aware ? &bounds : nullptr, [&](std::size_t i) {
        const vid_t u = frontier[i];
        const eid_t deg = g.out_degree(u);
        if (deg == 0) return;
        const double contrib = dl[u] / double(deg);
        for (const vid_t* q = g.out_begin(u); q != g.out_end(u); ++q) {
#pragma omp atomic
          sum[*q] += contrib;
        }
      });
    }

    // Vertex update (uniform O(1) per vertex -> static schedule); builds frontier list + flags.
#pragma omp parallel num_threads(T)
    {
      Local& mine = local[omp_get_thread_num()];
#pragma omp for schedule(static)
      for (long long vi = 0; vi < (long long)n; ++vi) {
        const vid_t v = vid_t(vi);
        if (pr_delta_update_vertex(iter, sum[v], p, one_over_n, rank[v], dl[v])) {
          next_active[v] = 1;
          mine.list.push_back(v);
          mine.out_deg += g.out_degree(v);
        } else {
          next_active[v] = 0;
        }
      }
    }
    frontier_out_edges = gather(local, next);
    frontier.swap(next);
    active.swap(next_active);
  }
  r.iterations = int(r.frontier_sizes.size());
  return r;
}

}  // namespace pdc
