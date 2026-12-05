// test_layer1.cpp -- gates every Layer 1 schedule against the sequential CSR baseline, then times it.
//   ./test_layer1 --graph rmat:16:16 --threads 1,2,4 --trials 3
#include <omp.h>

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "graph_api.h"
#include "layer1_omp.h"

using namespace pdc;

static CSRGraph make_path_graph(vid_t n) {
  EdgeList edges;
  edges.reserve(std::size_t(n - 1) * 2);
  for (vid_t v = 0; v + 1 < n; ++v) {
    edges.emplace_back(v, v + 1);
    edges.emplace_back(v + 1, v);
  }
  return build_csr(n, std::move(edges));
}

static bool test_bfs_serial_cutoff() {
  const CSRGraph path = make_path_graph(10000);
  const CSRGraph grid = make_synthetic("grid:64:64");
  const int thread_counts[] = {1, 2, 4, 8};
  const eid_t cutoffs[] = {0, 2048};

  for (const auto& test_graph : {std::pair<const char*, const CSRGraph*>{"path", &path},
                                 {"grid", &grid}}) {
    const BFSResult reference = bfs_sequential_csr(*test_graph.second, 0);
    for (int threads : thread_counts) {
      for (eid_t cutoff : cutoffs) {
        ScheduleConfig cfg;
        cfg.direction = Direction::SparsePush;
        cfg.parallelization = Parallelization::EdgeAwareDynamicVertexParallel;
        cfg.num_threads = threads;
        cfg.serial_cutoff_edges = cutoff;
        const BFSResult actual = bfs_omp(*test_graph.second, 0, cfg);
        if (actual.level != reference.level) {
          std::fprintf(stderr, "BFS cutoff mismatch: %s p=%d cutoff=%llu\n", test_graph.first, threads,
                       static_cast<unsigned long long>(cutoff));
          return false;
        }
      }
    }
  }
  std::printf("BFS serial cutoff: PASS\n");
  return true;
}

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
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--graph") graph_arg = next();
    else if (a == "--trials") trials = std::atoi(next().c_str());
    else if (a == "--threads") {
      threads.clear();
      std::stringstream ss(next());
      for (std::string t; std::getline(ss, t, ',');) threads.push_back(std::atoi(t.c_str()));
    }
  }
  if (!test_bfs_serial_cutoff()) return 1;
  const CSRGraph g = is_synthetic_spec(graph_arg) ? make_synthetic(graph_arg) : load_graph(graph_arg);
  std::printf("graph %s: %s\nhardware threads: %d\n", graph_arg.c_str(), graph_summary(g).c_str(),
              omp_get_num_procs());

  const vid_t src = pick_default_source(g);
  const PRDeltaParams params;
  const BFSResult bfs_ref = bfs_sequential_csr(g, src);
  const PRDeltaResult pr_ref = pagerank_delta_sequential_push(g, params);
  std::vector<double> t;
  for (int i = 0; i < trials; ++i) { Timer tm; bfs_sequential_csr(g, src); t.push_back(tm.elapsed_seconds()); }
  const double bfs_seq = summarize(t).median_s;
  t.clear();
  for (int i = 0; i < trials; ++i) { Timer tm; pagerank_delta_sequential_push(g, params); t.push_back(tm.elapsed_seconds()); }
  const double pr_seq = summarize(t).median_s;
  std::printf("sequential CSR baseline: BFS %.3f ms | PRDelta %.3f ms (%d iterations)\n\n", bfs_seq * 1e3,
              pr_seq * 1e3, pr_ref.iterations);

  const Direction dirs[] = {Direction::SparsePush, Direction::DensePull, Direction::DensePullSparsePush};
  const Parallelization pars[] = {Parallelization::StaticVertexParallel, Parallelization::DynamicVertexParallel,
                                  Parallelization::EdgeAwareDynamicVertexParallel};
  BFSKernel bk = bfs_omp;
  PRDeltaKernel pk = pagerank_delta_omp;
  int failures = 0;
  std::printf("%-58s %-6s %10s %8s | %-6s %10s %8s\n", "schedule", "BFS", "ms", "speedup", "PRD", "ms", "speedup");
  for (Direction d : dirs)
    for (Parallelization par : pars)
      for (int th : threads) {
        ScheduleConfig cfg;
        cfg.direction = d;
        cfg.parallelization = par;
        cfg.num_threads = th;
        GatedRun b = gate_and_time_bfs(g, src, bk, cfg, trials, &bfs_ref);
        GatedRun p = gate_and_time_pagerank_delta(g, params, pk, cfg, trials, &pr_ref);
        failures += !b.gate_passed + !p.gate_passed;
        std::printf("%-58s %-6s %10.3f %8.2f | %-6s %10.3f %8.2f\n", cfg.describe().c_str(),
                    b.gate_passed ? "PASS" : "FAIL", b.timing.median_s * 1e3,
                    b.gate_passed ? bfs_seq / b.timing.median_s : 0.0, p.gate_passed ? "PASS" : "FAIL",
                    p.timing.median_s * 1e3, p.gate_passed ? pr_seq / p.timing.median_s : 0.0);
        if (!b.gate_passed) std::printf("    BFS gate: %s\n", b.report.message.c_str());
        if (!p.gate_passed) std::printf("    PRDelta gate: %s\n", p.report.message.c_str());
      }
  std::printf("\n%s (%d gate failures)\n", failures ? "LAYER 1 FAILED" : "LAYER 1 OK", failures);
  return failures ? 1 : 0;
}
