// test_layer2_gate.cpp -- gates every Layer 2 schedule against Member 1's sequential CSR
// baseline via verify_bfs / verify_pagerank_delta, then records timings.
//   ./test_layer2_gate --graph rmat:18:16 --threads 1,2,4,8,12 --trials 3 --all-par
#include <omp.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "graph_api.h"
#include "layer2_bind.h"

using namespace pdc;

static std::vector<int> default_thread_sweep() {
  const int max_threads = std::max(1, omp_get_num_procs());
  std::vector<int> threads;
  for (int t = 1; t <= max_threads; t *= 2) threads.push_back(t);
  if (threads.back() != max_threads) threads.push_back(max_threads);
  return threads;
}

int main(int argc, char** argv) {
  std::string graph_arg = "rmat:15:16";
  std::vector<int> threads = default_thread_sweep();
  int trials = 3;
  bool all_par = false;
  BuildOptions opt;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--graph") graph_arg = next();
    else if (a == "--trials") trials = std::atoi(next().c_str());
    else if (a == "--all-par") all_par = true;
    else if (a == "--symmetrize") opt.symmetrize = true;
    else if (a == "--threads") {
      threads.clear();
      std::stringstream ss(next());
      for (std::string t; std::getline(ss, t, ',');) threads.push_back(std::atoi(t.c_str()));
    }
  }

  const CSRGraph g =
      is_synthetic_spec(graph_arg) ? make_synthetic(graph_arg) : load_graph(graph_arg, opt);
  const vs::Graph vg = make_vs(g);
  std::string err;
  const bool lay_ok =
      vs::verify_layout(vg.vsd, g.num_vertices, g.in_offsets.data(), g.in_edges.data(), &err) &&
      vs::verify_layout(vg.vss, g.num_vertices, g.out_offsets.data(), g.out_edges.data(), &err);
  std::printf("graph %s: %s\nhardware threads: %d\n", graph_arg.c_str(), graph_summary(g).c_str(),
              omp_get_num_procs());
  std::printf("VSS: %zu vectors (pad %.1f%%, cfree %.1f%%) | VSD: %zu vectors (pad %.1f%%)\n",
              vg.vss.num_vectors,
              100.0 * vg.vss.padding / std::max<std::size_t>(1, vg.vss.num_vectors * 4),
              100.0 * vg.vss.cfree_vectors / std::max<std::size_t>(1, vg.vss.num_vectors),
              vg.vsd.num_vectors,
              100.0 * vg.vsd.padding / std::max<std::size_t>(1, vg.vsd.num_vectors * 4));
  std::printf("layout round-trip: %s %s\n", lay_ok ? "OK" : "FAIL", lay_ok ? "" : err.c_str());
  if (!lay_ok) return 1;

  const vid_t src = pick_default_source(g);
  const PRDeltaParams params;
  const BFSResult bfs_ref = bfs_sequential_csr(g, src);
  const PRDeltaResult pr_ref = pagerank_delta_sequential_push(g, params);
  std::vector<double> t;
  for (int i = 0; i < trials; ++i) {
    Timer tm;
    bfs_sequential_csr(g, src);
    t.push_back(tm.elapsed_seconds());
  }
  const double bfs_seq = summarize(t).median_s;
  t.clear();
  for (int i = 0; i < trials; ++i) {
    Timer tm;
    pagerank_delta_sequential_push(g, params);
    t.push_back(tm.elapsed_seconds());
  }
  const double pr_seq = summarize(t).median_s;
  std::printf("sequential CSR baseline: BFS %.3f ms | PRDelta %.3f ms (%d iterations)\n\n",
              bfs_seq * 1e3, pr_seq * 1e3, pr_ref.iterations);

  std::vector<Parallelization> pars{Parallelization::EdgeAwareDynamicVertexParallel};
  if (all_par) {
    pars = {Parallelization::StaticVertexParallel, Parallelization::DynamicVertexParallel,
            Parallelization::EdgeAwareDynamicVertexParallel};
  }
  const Direction dirs[] = {Direction::SparsePush, Direction::DensePull,
                            Direction::DensePullSparsePush};
  const l2::Simd simds[] = {l2::Simd::OmpSimd, l2::Simd::Avx2};

  int failures = 0;
  std::printf("%-66s %-6s %9s %8s | %-6s %9s %8s\n", "schedule", "BFS", "ms", "speedup", "PRD",
              "ms", "speedup");
  for (Direction d : dirs) {
    for (Parallelization par : pars) {
      for (l2::Simd sm : simds) {
        BFSKernel bk = make_l2_bfs(vg, sm, true);
        PRDeltaKernel pk = make_l2_pagerank_delta(vg, sm, true);
        const char* simd_tag = (sm == l2::Simd::Avx2) ? "avx2" : "ompsimd";
        for (int th : threads) {
          ScheduleConfig cfg;
          cfg.direction = d;
          cfg.parallelization = par;
          cfg.layout = Layout::VectorSparse;
          cfg.num_threads = th;
          const std::string label = cfg.describe() + "/" + simd_tag;

          GatedRun b = gate_and_time_bfs(g, src, bk, cfg, trials, &bfs_ref);
          GatedRun p = gate_and_time_pagerank_delta(g, params, pk, cfg, trials, &pr_ref);
          failures += !b.gate_passed + !p.gate_passed;
          std::printf("%-66s %-6s %9.3f %8.2f | %-6s %9.3f %8.2f\n", label.c_str(),
                      b.gate_passed ? "PASS" : "FAIL", b.timing.median_s * 1e3,
                      b.gate_passed ? bfs_seq / b.timing.median_s : 0.0,
                      p.gate_passed ? "PASS" : "FAIL", p.timing.median_s * 1e3,
                      p.gate_passed ? pr_seq / p.timing.median_s : 0.0);
          if (!b.gate_passed) std::printf("    BFS gate: %s\n", b.report.message.c_str());
          if (!p.gate_passed) std::printf("    PRDelta gate: %s\n", p.report.message.c_str());
        }
      }
    }
  }
  std::printf("\nLAYER 2 GATE %s (%d gate failures)\n", failures ? "FAILED" : "OK", failures);
  return failures ? 1 : 0;
}
