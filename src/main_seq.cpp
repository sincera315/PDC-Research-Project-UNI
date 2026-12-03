// main_seq.cpp -- runs the sequential CSR baseline and prints timings.
//   ./seq_baseline --graph rmat:16:16 --algo both --trials 5
//   ./seq_baseline --graph /data/soc-LiveJournal1.txt --symmetrize
//   ./seq_baseline --graph /data/USA-road-d.USA.gr --algo bfs
#include "graph_api.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>

using namespace pdc;

int main(int argc, char** argv) {
  std::string graph_arg = "rmat:14:16", algo = "both";
  int trials = 5;
  long long src_arg = -1;
  BuildOptions opt;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--graph") graph_arg = next();
    else if (a == "--algo") algo = next();
    else if (a == "--trials") trials = std::atoi(next().c_str());
    else if (a == "--src") src_arg = std::atoll(next().c_str());
    else if (a == "--symmetrize") opt.symmetrize = true;
    else { std::fprintf(stderr, "unknown arg %s\n", a.c_str()); return 2; }
  }
  try {
    Timer load_timer;
    const CSRGraph g = is_synthetic_spec(graph_arg) ? make_synthetic(graph_arg) : load_graph(graph_arg, opt);
    std::printf("graph: %s\n  %s\n  build/load: %.3f s\n", graph_arg.c_str(), graph_summary(g).c_str(),
                load_timer.elapsed_seconds());

    if (algo == "bfs" || algo == "both") {
      const vid_t src = src_arg >= 0 ? vid_t(src_arg) : pick_default_source(g);
      std::vector<double> t;
      BFSResult r;
      for (int i = 0; i < trials; ++i) {
        Timer tm;
        r = bfs_sequential_csr(g, src);
        t.push_back(tm.elapsed_seconds());
      }
      const TimingSummary s = summarize(t);
      std::printf("BFS  src=%u reached=%u max_level=%d  median=%.6f s min=%.6f s\n", src, r.num_reached,
                  r.max_level, s.median_s, s.min_s);
    }
    if (algo == "prd" || algo == "both") {
      const PRDeltaParams params;
      std::vector<double> t;
      PRDeltaResult r;
      for (int i = 0; i < trials; ++i) {
        Timer tm;
        r = pagerank_delta_sequential_push(g, params);
        t.push_back(tm.elapsed_seconds());
      }
      const TimingSummary s = summarize(t);
      std::printf("PRDelta  iterations=%d  median=%.6f s min=%.6f s\n  frontier sizes:", r.iterations,
                  s.median_s, s.min_s);
      for (std::size_t i = 0; i < r.frontier_sizes.size() && i < 8; ++i) std::printf(" %zu", r.frontier_sizes[i]);
      std::printf("%s\n", r.frontier_sizes.size() > 8 ? " ..." : "");
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
