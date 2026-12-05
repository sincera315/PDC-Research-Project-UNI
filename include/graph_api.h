// graph_api.h -- Shared header contract (Member 1 owns; Members 2 and 3 include it).
//
// Scope: single-node UMA shared-memory, C++17.  No DSL front-end, no NUMA
// partitioning, no MPI/GPU.  Everything lives in namespace pdc.
//
// Contract summary
//   * CSRGraph            canonical graph container (outgoing + incoming CSR)
//   * BFSResult / PRDeltaResult   what every kernel must return
//   * ScheduleConfig      GraphIt-style schedule description
//   * BFSKernel / PRDeltaKernel   callable signature every schedule implements
//   * verify_* / gate_and_time_*  Correctness Gate: runs BEFORE timing is recorded
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace pdc {

// ---------------------------------------------------------------------------
// Fundamental types
// ---------------------------------------------------------------------------
using vid_t = std::uint32_t;  // vertex id  (Twitter: ~41.6M vertices fits easily)
using eid_t = std::uint64_t;  // edge index (Twitter: ~1.47B edges needs 64-bit offsets)

constexpr std::int32_t kUnreached = -1;  // BFS level/parent sentinel

// ---------------------------------------------------------------------------
// CSRGraph: outgoing CSR (SparsePush) + incoming CSR (DensePull).
// Adjacency lists are sorted ascending, self-loops/duplicates removed by default.
// ---------------------------------------------------------------------------
struct CSRGraph {
  vid_t num_vertices = 0;
  bool symmetric = false;            // true if built with symmetrize (undirected)
  std::vector<eid_t> out_offsets;    // size n+1
  std::vector<vid_t> out_edges;      // size m
  std::vector<eid_t> in_offsets;     // size n+1 (empty if incoming CSR not built)
  std::vector<vid_t> in_edges;       // size m

  eid_t num_edges() const { return out_edges.size(); }
  bool has_in_csr() const { return in_offsets.size() == std::size_t(num_vertices) + 1; }

  eid_t out_degree(vid_t v) const { return out_offsets[v + 1] - out_offsets[v]; }
  eid_t in_degree(vid_t v) const { return in_offsets[v + 1] - in_offsets[v]; }

  const vid_t* out_begin(vid_t v) const { return out_edges.data() + out_offsets[v]; }
  const vid_t* out_end(vid_t v) const { return out_edges.data() + out_offsets[v + 1]; }
  const vid_t* in_begin(vid_t v) const { return in_edges.data() + in_offsets[v]; }
  const vid_t* in_end(vid_t v) const { return in_edges.data() + in_offsets[v + 1]; }

  // Binary search; relies on sorted adjacency (guaranteed by build_csr).
  bool has_out_edge(vid_t u, vid_t v) const {
    return std::binary_search(out_begin(u), out_end(u), v);
  }
};

using EdgeList = std::vector<std::pair<vid_t, vid_t>>;

struct BuildOptions {
  bool symmetrize = false;         // add reverse edge for every edge (undirected graphs)
  bool remove_self_loops = true;
  bool deduplicate = true;
  bool build_incoming = true;      // required for DensePull
};

// ---------------------------------------------------------------------------
// Graph construction / loading
// ---------------------------------------------------------------------------
// Edge list -> CSR (counting sort, per-vertex sort, optional dedup, incoming CSR).
CSRGraph build_csr(vid_t num_vertices, EdgeList edges, const BuildOptions& opt = {});
// Fills in_offsets/in_edges from the outgoing CSR (sorted ascending per vertex).
void build_incoming_csr(CSRGraph& g);

// Real-world formats.
//   Text edge list (SNAP: LiveJournal, Twitter): "src dst" per line, '#'/'%' comments, 0-indexed.
//   DIMACS .gr (USAroad):                        "p sp N M" header, "a u v w" lines, 1-indexed.
//   Matrix Market .mtx:                         coordinate graph matrices, 1-indexed.
//   Binary CSR (.csrbin):                        fast reload of a graph converted once.
CSRGraph load_edge_list_text(const std::string& path, const BuildOptions& opt = {});
CSRGraph load_dimacs_gr(const std::string& path, const BuildOptions& opt = {});
CSRGraph load_matrix_market(const std::string& path, const BuildOptions& opt = {});
CSRGraph load_csr_binary(const std::string& path, bool build_incoming = true);
void save_csr_binary(const CSRGraph& g, const std::string& path);
// Dispatch on extension: ".gr" -> DIMACS, ".mtx" -> Matrix Market, ".csrbin" -> binary,
// anything else -> text edge list.
CSRGraph load_graph(const std::string& path, const BuildOptions& opt = {});

// Synthetic generators (deterministic given the seed).
CSRGraph generate_uniform_random(vid_t n, double avg_degree, std::uint64_t seed,
                                 const BuildOptions& opt = {});
// R-MAT (a=.57, b=.19, c=.19, d=.05), n = 2^scale.  Power-law degrees; hubs sit at LOW ids
// on purpose, which stresses static-vertex-parallel load balance (Twitter/LiveJournal proxy).
CSRGraph generate_rmat(int scale, int edge_factor, std::uint64_t seed,
                       const BuildOptions& opt = {});
// rows x cols 4-neighbour grid, undirected.  High diameter, uniform low degree (USAroad proxy).
CSRGraph generate_grid(vid_t rows, vid_t cols);
// Spec strings: "rmat:SCALE:EDGE_FACTOR", "grid:ROWS:COLS", "uniform:N:AVG_DEG".
CSRGraph make_synthetic(const std::string& spec, std::uint64_t seed = 42);
bool is_synthetic_spec(const std::string& s);

// Highest out-degree vertex (lowest id on ties): reaches the giant component reliably.
vid_t pick_default_source(const CSRGraph& g);
std::string graph_summary(const CSRGraph& g);

// ---------------------------------------------------------------------------
// Schedule description (GraphIt terms)
// ---------------------------------------------------------------------------
enum class Direction { SparsePush, DensePull, DensePullSparsePush };
enum class Parallelization {
  Sequential,
  StaticVertexParallel,             // omp schedule(static)
  DynamicVertexParallel,            // omp schedule(dynamic, grain_size)
  EdgeAwareDynamicVertexParallel    // chunks with ~equal edge counts, dynamic dispatch
};
enum class Layout { CSR, VectorSparse };  // VectorSparse = Member 2's 64-bit packed layout

inline const char* to_string(Direction d) {
  switch (d) {
    case Direction::SparsePush: return "SparsePush";
    case Direction::DensePull: return "DensePull";
    case Direction::DensePullSparsePush: return "DensePull-SparsePush";
  }
  return "?";
}
inline const char* to_string(Parallelization p) {
  switch (p) {
    case Parallelization::Sequential: return "sequential";
    case Parallelization::StaticVertexParallel: return "static-vertex-parallel";
    case Parallelization::DynamicVertexParallel: return "dynamic-vertex-parallel";
    case Parallelization::EdgeAwareDynamicVertexParallel: return "edge-aware-dynamic-vertex-parallel";
  }
  return "?";
}
inline const char* to_string(Layout l) { return l == Layout::CSR ? "CSR" : "VectorSparse"; }

struct ScheduleConfig {
  Direction direction = Direction::SparsePush;
  Parallelization parallelization = Parallelization::Sequential;
  Layout layout = Layout::CSR;
  int num_threads = 1;
  int grain_size = 1024;                  // vertices per chunk (dynamic-vertex-parallel)
  eid_t target_edges_per_chunk = 16384;   // edges per chunk (edge-aware-dynamic-vertex-parallel)
  eid_t serial_cutoff_edges = 2048;       // BFS sparse-push levels below this edge count run serially; 0 disables
  // DensePull-SparsePush: use DensePull when (sum of frontier out-degrees) > threshold * num_edges,
  // otherwise SparsePush.
  double hybrid_threshold = 0.05;

  std::string describe() const {
    return std::string(to_string(direction)) + "/" + to_string(parallelization) + "/" +
           to_string(layout) + "/t" + std::to_string(num_threads);
  }
};

// ---------------------------------------------------------------------------
// Algorithm inputs/outputs (what every kernel must return)
// ---------------------------------------------------------------------------
struct BFSResult {
  std::vector<std::int32_t> level;   // kUnreached for unreachable; level[src] = 0.   REQUIRED
  std::vector<std::int32_t> parent;  // OPTIONAL (may be empty). parent[src] = src; kUnreached otherwise.
  vid_t num_reached = 0;
  std::int32_t max_level = 0;
};

// PageRankDelta (Ligra/GraphIt formulation):
//   init:  rank = 1/n, delta = 1/n, all vertices active.
//   each iteration:  ngh_sum[v] = sum over active in-neighbours u of delta[u]/outdeg(u)
//     iteration 0:   rank[v] = damping*ngh_sum[v] + (1-damping)/n ;  delta[v] = rank[v] - 1/n
//     iteration >0:  delta[v] = damping*ngh_sum[v]                ;  rank[v] += delta[v]
//     v is active next iteration iff |delta[v]| > epsilon * rank[v]
//   stop when frontier is empty or max_iterations reached.
//   Dangling vertices (out-degree 0) do not redistribute mass (same as GraphIt/Ligra).
struct PRDeltaParams {
  double damping = 0.85;
  double epsilon = 1e-7;        // relative activation threshold
  int max_iterations = 100;
};
struct PRDeltaResult {
  std::vector<double> rank;                 // REQUIRED, double precision
  std::vector<std::size_t> frontier_sizes;  // REQUIRED: |active set| at the START of each iteration
  int iterations = 0;                       // == frontier_sizes.size()
};

// Shared PageRankDelta vertex update.  EVERY schedule (sequential, OpenMP, SIMD) must use this
// formula so floating-point semantics are identical.  Returns true if v is active next round.
inline bool pr_delta_update_vertex(int iter, double ngh_sum, const PRDeltaParams& p, double one_over_n,
                                   double& rank, double& delta) {
  if (iter == 0) {
    rank = p.damping * ngh_sum + (1.0 - p.damping) * one_over_n;
    delta = rank - one_over_n;
  } else {
    delta = p.damping * ngh_sum;
    rank += delta;
  }
  return std::fabs(delta) > p.epsilon * rank;
}

// Kernel signatures every schedule implements.  A kernel that needs its own layout
// (e.g. VectorSparse) builds it once and captures it in the closure; the CSRGraph
// argument is always the canonical source.
using BFSKernel = std::function<BFSResult(const CSRGraph&, vid_t src, const ScheduleConfig&)>;
using PRDeltaKernel =
    std::function<PRDeltaResult(const CSRGraph&, const PRDeltaParams&, const ScheduleConfig&)>;

// ---------------------------------------------------------------------------
// Sequential CSR baseline: scalar, single thread, no OpenMP, no SIMD.
// ---------------------------------------------------------------------------
BFSResult bfs_sequential_csr(const CSRGraph& g, vid_t src);
PRDeltaResult pagerank_delta_sequential_push(const CSRGraph& g, const PRDeltaParams& p);  // reference
PRDeltaResult pagerank_delta_sequential_pull(const CSRGraph& g, const PRDeltaParams& p);  // checks incoming CSR

// ---------------------------------------------------------------------------
// Timing helpers
// ---------------------------------------------------------------------------
class Timer {
 public:
  Timer() { start(); }
  void start() { t0_ = clock::now(); }
  double elapsed_seconds() const {
    return std::chrono::duration<double>(clock::now() - t0_).count();
  }
 private:
  using clock = std::chrono::steady_clock;
  clock::time_point t0_;
};

struct TimingSummary {
  int trials = 0;
  double min_s = 0, median_s = 0, mean_s = 0;
};
inline TimingSummary summarize(std::vector<double> t) {
  TimingSummary s;
  if (t.empty()) return s;
  std::sort(t.begin(), t.end());
  s.trials = int(t.size());
  s.min_s = t.front();
  s.median_s = t[t.size() / 2];
  double sum = 0;
  for (double x : t) sum += x;
  s.mean_s = sum / double(t.size());
  return s;
}

// ---------------------------------------------------------------------------
// Correctness Gate
// ---------------------------------------------------------------------------
struct GateTolerances {
  double l1_bound = 1e-6;            // sum_v |rank_test - rank_seq| must be < l1_bound
  int iteration_slack = 0;           // allowed |iterations_test - iterations_seq|
  double frontier_rel_tol = 1e-3;    // per-iteration |frontier diff| <= abs_slack + rel_tol * n
  std::size_t frontier_abs_slack = 2;
  bool check_parent = true;          // validate BFS parent tree when the kernel provides one
};

struct GateReport {
  bool passed = false;
  std::string message;
  double l1_error = 0, max_abs_error = 0;   // PageRankDelta
  std::size_t mismatches = 0;               // BFS level mismatches / bad parents
  long long first_mismatch = -1;
};

// BFS: level[] must match EXACTLY; parent[] (if provided) must be a valid BFS tree
// (parents differ legitimately between schedules, so they are validated structurally).
GateReport verify_bfs(const CSRGraph& g, vid_t src, const BFSResult& ref, const BFSResult& test,
                      const GateTolerances& tol = GateTolerances());
// PageRankDelta: strict L1 bound + iteration count + per-iteration frontier sizes.
GateReport verify_pagerank_delta(const PRDeltaResult& ref, const PRDeltaResult& test,
                                 const GateTolerances& tol = GateTolerances());

// Gate-then-time harness (Member 3's benchmark suite calls these; timing is recorded
// only if the gate passes).  Pass cached_ref to avoid recomputing the baseline.
struct GatedRun {
  bool gate_passed = false;
  GateReport report;
  TimingSummary timing;   // zero-initialised when the gate fails
};
GatedRun gate_and_time_bfs(const CSRGraph& g, vid_t src, const BFSKernel& kernel,
                           const ScheduleConfig& cfg, int trials = 5,
                           const BFSResult* cached_ref = nullptr,
                           const GateTolerances& tol = GateTolerances());
GatedRun gate_and_time_pagerank_delta(const CSRGraph& g, const PRDeltaParams& params,
                                      const PRDeltaKernel& kernel, const ScheduleConfig& cfg,
                                      int trials = 5, const PRDeltaResult* cached_ref = nullptr,
                                      const GateTolerances& tol = GateTolerances());

}  // namespace pdc
