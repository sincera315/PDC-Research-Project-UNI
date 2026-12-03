// correctness_gate.cpp -- validates any schedule against the sequential CSR baseline
// BEFORE a timing is recorded.
#include "graph_api.h"

#include <cmath>
#include <sstream>

namespace pdc {

namespace {
GateReport fail(GateReport r, const std::string& msg) {
  r.passed = false;
  r.message = msg;
  return r;
}
volatile std::uint64_t g_sink = 0;  // keeps timed kernel results observable
}  // namespace

// ------------------------------------------------------------------------ BFS
GateReport verify_bfs(const CSRGraph& g, vid_t src, const BFSResult& ref, const BFSResult& test,
                      const GateTolerances& tol) {
  GateReport r;
  const std::size_t n = g.num_vertices;
  if (ref.level.size() != n) return fail(r, "reference level[] has wrong size");
  if (test.level.size() != n) return fail(r, "test level[] size " + std::to_string(test.level.size()) +
                                                " != n=" + std::to_string(n));
  for (std::size_t v = 0; v < n; ++v)
    if (ref.level[v] != test.level[v]) {
      if (r.mismatches == 0) r.first_mismatch = (long long)v;
      ++r.mismatches;
    }
  if (r.mismatches) {
    std::ostringstream os;
    os << "BFS level mismatch at " << r.mismatches << " vertices; first v=" << r.first_mismatch
       << " ref=" << ref.level[r.first_mismatch] << " test=" << test.level[r.first_mismatch];
    return fail(r, os.str());
  }

  if (tol.check_parent && !test.parent.empty()) {
    if (test.parent.size() != n) return fail(r, "test parent[] has wrong size");
    std::size_t bad = 0;
    long long first_bad = -1;
    for (std::size_t v = 0; v < n; ++v) {
      bool ok;
      const std::int32_t pv = test.parent[v];
      if (ref.level[v] == kUnreached) ok = (pv == kUnreached);
      else if (v == src) ok = (pv == std::int32_t(src));
      else
        ok = pv >= 0 && std::size_t(pv) < n && ref.level[pv] == ref.level[v] - 1 &&
             g.has_out_edge(vid_t(pv), vid_t(v));
      if (!ok) { if (!bad) first_bad = (long long)v; ++bad; }
    }
    if (bad) {
      r.mismatches = bad;
      r.first_mismatch = first_bad;
      return fail(r, "BFS parent tree invalid at " + std::to_string(bad) +
                         " vertices; first v=" + std::to_string(first_bad));
    }
  }
  r.passed = true;
  r.message = "BFS levels match exactly";
  return r;
}

// -------------------------------------------------------------- PageRankDelta
GateReport verify_pagerank_delta(const PRDeltaResult& ref, const PRDeltaResult& test,
                                 const GateTolerances& tol) {
  GateReport r;
  if (ref.rank.size() != test.rank.size())
    return fail(r, "rank[] size mismatch: ref=" + std::to_string(ref.rank.size()) +
                       " test=" + std::to_string(test.rank.size()));
  const std::size_t n = ref.rank.size();
  double l1 = 0.0, linf = 0.0;
  for (std::size_t v = 0; v < n; ++v) {
    const double d = std::fabs(test.rank[v] - ref.rank[v]);
    l1 += d;
    if (d > linf || std::isnan(d)) linf = d;
  }
  r.l1_error = l1;
  r.max_abs_error = linf;
  if (!(l1 < tol.l1_bound)) {  // negated form also rejects NaN
    std::ostringstream os;
    os << "L1 error " << l1 << " >= bound " << tol.l1_bound << " (max abs " << linf << ")";
    return fail(r, os.str());
  }

  if (test.frontier_sizes.size() != std::size_t(test.iterations))
    return fail(r, "test.iterations does not equal frontier_sizes.size()");
  const long long di = (long long)test.iterations - (long long)ref.iterations;
  if (std::llabs(di) > tol.iteration_slack)
    return fail(r, "iteration count differs: ref=" + std::to_string(ref.iterations) +
                       " test=" + std::to_string(test.iterations));
  const std::size_t common = std::min(ref.frontier_sizes.size(), test.frontier_sizes.size());
  const double allowed = double(tol.frontier_abs_slack) + tol.frontier_rel_tol * double(n);
  for (std::size_t i = 0; i < common; ++i) {
    const double diff = std::fabs(double(ref.frontier_sizes[i]) - double(test.frontier_sizes[i]));
    if (diff > allowed) {
      std::ostringstream os;
      os << "frontier size differs at iteration " << i << ": ref=" << ref.frontier_sizes[i]
         << " test=" << test.frontier_sizes[i] << " (allowed " << allowed << ")";
      r.first_mismatch = (long long)i;
      return fail(r, os.str());
    }
  }
  r.passed = true;
  std::ostringstream os;
  os << "L1=" << l1 << " (< " << tol.l1_bound << "), iterations=" << test.iterations
     << ", frontier sizes consistent";
  r.message = os.str();
  return r;
}

// ------------------------------------------------------------ gate-then-time
GatedRun gate_and_time_bfs(const CSRGraph& g, vid_t src, const BFSKernel& kernel,
                           const ScheduleConfig& cfg, int trials, const BFSResult* cached_ref,
                           const GateTolerances& tol) {
  GatedRun run;
  BFSResult local_ref;
  const BFSResult* ref = cached_ref;
  if (!ref) { local_ref = bfs_sequential_csr(g, src); ref = &local_ref; }

  const BFSResult out = kernel(g, src, cfg);  // untimed gate run
  run.report = verify_bfs(g, src, *ref, out, tol);
  run.gate_passed = run.report.passed;
  if (!run.gate_passed) return run;           // no timing recorded for a wrong kernel

  std::vector<double> t;
  for (int i = 0; i < trials; ++i) {
    Timer timer;
    const BFSResult res = kernel(g, src, cfg);
    t.push_back(timer.elapsed_seconds());
    g_sink = g_sink + res.num_reached;
  }
  run.timing = summarize(t);
  return run;
}

GatedRun gate_and_time_pagerank_delta(const CSRGraph& g, const PRDeltaParams& params,
                                      const PRDeltaKernel& kernel, const ScheduleConfig& cfg,
                                      int trials, const PRDeltaResult* cached_ref,
                                      const GateTolerances& tol) {
  GatedRun run;
  PRDeltaResult local_ref;
  const PRDeltaResult* ref = cached_ref;
  if (!ref) { local_ref = pagerank_delta_sequential_push(g, params); ref = &local_ref; }

  const PRDeltaResult out = kernel(g, params, cfg);  // untimed gate run
  run.report = verify_pagerank_delta(*ref, out, tol);
  run.gate_passed = run.report.passed;
  if (!run.gate_passed) return run;

  std::vector<double> t;
  for (int i = 0; i < trials; ++i) {
    Timer timer;
    const PRDeltaResult res = kernel(g, params, cfg);
    t.push_back(timer.elapsed_seconds());
    g_sink = g_sink + std::uint64_t(res.iterations);
  }
  run.timing = summarize(t);
  return run;
}

}  // namespace pdc
