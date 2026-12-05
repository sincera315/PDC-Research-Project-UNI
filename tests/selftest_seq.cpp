// selftest_seq.cpp -- validates the baseline, the incoming CSR, and the Correctness Gate itself
// (including negative tests: a corrupted result MUST be rejected).
#include "graph_api.h"

#include <cstdio>

using namespace pdc;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (cond) { ++g_pass; }                                                    \
    else { ++g_fail; std::fprintf(stderr, "[FAIL] line %d: %s\n", __LINE__, msg); } \
  } while (0)

// Independent oracle: dense power iteration p <- d*A^T D^-1 p + (1-d)/n (no dangling redistribution).
static std::vector<double> power_iteration(const CSRGraph& g, double d, int iters) {
  const vid_t n = g.num_vertices;
  std::vector<double> p(n, 1.0 / n), q(n);
  for (int it = 0; it < iters; ++it) {
    for (vid_t v = 0; v < n; ++v) {
      double s = 0;
      for (const vid_t* u = g.in_begin(v); u != g.in_end(v); ++u) s += p[*u] / double(g.out_degree(*u));
      q[v] = d * s + (1.0 - d) / n;
    }
    p.swap(q);
  }
  return p;
}

static void test_tiny() {
  const CSRGraph mtx = load_graph("tests/data/symmetric_small.mtx");
  CHECK(mtx.num_vertices == 4 && mtx.num_edges() == 4 && mtx.symmetric,
        "Matrix Market symmetric graph dimensions");
  CHECK(mtx.has_out_edge(0, 1) && mtx.has_out_edge(1, 0) && mtx.has_out_edge(1, 2) &&
            mtx.has_out_edge(2, 1) && !mtx.has_out_edge(2, 2),
        "Matrix Market one-based coordinates and diagonal handling");

  // 0->1, 0->2, 1->3, 2->3, 3->4 ; vertex 5 isolated
  CSRGraph g = build_csr(6, {{0, 1}, {0, 2}, {1, 3}, {2, 3}, {3, 4}});
  BFSResult r = bfs_sequential_csr(g, 0);
  const std::int32_t expect[6] = {0, 1, 1, 2, 3, kUnreached};
  bool ok = true;
  for (int i = 0; i < 6; ++i) ok &= (r.level[i] == expect[i]);
  CHECK(ok, "tiny BFS levels");
  CHECK(r.num_reached == 5 && r.max_level == 3, "tiny BFS counters");

  // Directed 3-cycle: stationary PageRank is exactly uniform; frontier empties after iteration 0.
  CSRGraph c = build_csr(3, {{0, 1}, {1, 2}, {2, 0}});
  PRDeltaResult pr = pagerank_delta_sequential_push(c, PRDeltaParams());
  bool uniform = true;
  for (double x : pr.rank) uniform &= std::fabs(x - 1.0 / 3) < 1e-12;
  CHECK(uniform, "3-cycle PageRank is uniform");
}

static void test_graph(const std::string& spec) {
  std::printf("-- %s\n", spec.c_str());
  const CSRGraph g = make_synthetic(spec);
  std::printf("   %s\n", graph_summary(g).c_str());

  // Incoming CSR must be the exact transpose of outgoing CSR.
  CHECK(g.in_edges.size() == g.out_edges.size(), "in/out edge counts equal");
  bool transpose_ok = true;
  for (vid_t v = 0; v < g.num_vertices && transpose_ok; ++v)
    for (const vid_t* u = g.in_begin(v); u != g.in_end(v); ++u)
      if (!g.has_out_edge(*u, v)) { transpose_ok = false; break; }
  CHECK(transpose_ok, "incoming CSR is the transpose of outgoing CSR");

  // BFS: reference vs itself passes; corrupted copies must fail.
  const vid_t src = pick_default_source(g);
  const BFSResult ref = bfs_sequential_csr(g, src);
  CHECK(verify_bfs(g, src, ref, ref).passed, "BFS gate accepts identical result");
  BFSResult bad = ref;
  vid_t victim = (src + 1) % g.num_vertices;
  for (vid_t v = 0; v < g.num_vertices; ++v) if (ref.level[v] > 0) { victim = v; break; }
  bad.level[victim] += 1;
  CHECK(!verify_bfs(g, src, ref, bad).passed, "BFS gate rejects wrong level");
  BFSResult bad_parent = ref;
  bad_parent.parent[victim] = std::int32_t(victim);  // self-parent is never a valid tree edge
  CHECK(!verify_bfs(g, src, ref, bad_parent).passed, "BFS gate rejects invalid parent");
  BFSResult no_parent = ref;
  no_parent.parent.clear();
  CHECK(verify_bfs(g, src, ref, no_parent).passed, "BFS gate accepts kernel without parent[]");

  // PageRankDelta: push vs pull must satisfy the gate (validates the in-CSR path end to end).
  const PRDeltaParams params;
  const PRDeltaResult push = pagerank_delta_sequential_push(g, params);
  const PRDeltaResult pull = pagerank_delta_sequential_pull(g, params);
  const GateReport rep = verify_pagerank_delta(push, pull);
  std::printf("   PRDelta push iterations=%d, pull-vs-push: %s\n", push.iterations, rep.message.c_str());
  CHECK(rep.passed, "pull baseline passes the gate against push baseline");

  // Oracle check with a tight epsilon: delta formulation == dense power iteration.
  PRDeltaParams tight;
  tight.epsilon = 1e-10;
  tight.max_iterations = 400;
  const PRDeltaResult exact_like = pagerank_delta_sequential_push(g, tight);
  const std::vector<double> oracle = power_iteration(g, tight.damping, 400);
  double l1 = 0;
  for (vid_t v = 0; v < g.num_vertices; ++v) l1 += std::fabs(oracle[v] - exact_like.rank[v]);
  std::printf("   PRDelta vs dense power iteration: L1=%.3e\n", l1);
  CHECK(l1 < 1e-6, "PRDelta matches independent power-iteration oracle");

  // Negative tests.
  PRDeltaResult perturbed = push;
  perturbed.rank[0] += 1e-3;
  CHECK(!verify_pagerank_delta(push, perturbed).passed, "PR gate rejects L1 error 1e-3");
  PRDeltaResult nan_res = push;
  nan_res.rank[0] = std::nan("");
  CHECK(!verify_pagerank_delta(push, nan_res).passed, "PR gate rejects NaN");
  PRDeltaResult wrong_frontier = push;
  wrong_frontier.frontier_sizes[1] += g.num_vertices;  // far outside tolerance
  CHECK(!verify_pagerank_delta(push, wrong_frontier).passed, "PR gate rejects inconsistent frontier");
  PRDeltaResult truncated = push;
  truncated.frontier_sizes.pop_back();
  truncated.iterations -= 1;
  CHECK(!verify_pagerank_delta(push, truncated).passed, "PR gate rejects iteration-count mismatch");

  // Gate-then-time harness: a correct kernel is timed, a broken kernel records NO timing.
  ScheduleConfig cfg;
  BFSKernel good = [](const CSRGraph& gg, vid_t s, const ScheduleConfig&) { return bfs_sequential_csr(gg, s); };
  BFSKernel broken = [](const CSRGraph& gg, vid_t s, const ScheduleConfig&) {
    BFSResult r = bfs_sequential_csr(gg, s);
    for (auto& l : r.level) if (l > 1) { l = 1; break; }
    return r;
  };
  GatedRun ok = gate_and_time_bfs(g, src, good, cfg, 3, &ref);
  GatedRun nope = gate_and_time_bfs(g, src, broken, cfg, 3, &ref);
  CHECK(ok.gate_passed && ok.timing.trials == 3, "gate_and_time_bfs times a correct kernel");
  if (ref.max_level >= 2) CHECK(!nope.gate_passed && nope.timing.trials == 0, "broken BFS kernel is not timed");
  PRDeltaKernel pull_kernel = [](const CSRGraph& gg, const PRDeltaParams& p, const ScheduleConfig&) {
    return pagerank_delta_sequential_pull(gg, p);
  };
  GatedRun pk = gate_and_time_pagerank_delta(g, params, pull_kernel, cfg, 2, &push);
  CHECK(pk.gate_passed && pk.timing.trials == 2, "gate_and_time_pagerank_delta times a correct kernel");
}

int main() {
  test_tiny();
  test_graph("grid:60:60");
  test_graph("rmat:12:8");
  test_graph("uniform:5000:6");
  std::printf("\nselftest: %d checks passed, %d failed\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
