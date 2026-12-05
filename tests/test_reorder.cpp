#include "reorder.h"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
  pdc::EdgeList edges{{0, 1}, {0, 2}, {0, 3}, {1, 0}, {1, 2},
                      {2, 3}, {3, 0}, {4, 3}, {5, 4}};
  pdc::CSRGraph original = pdc::build_csr(7, edges);
  auto reordered_result = pdc::reorder_by_degree(original);
  pdc::CSRGraph& reordered = reordered_result.first;
  const std::vector<pdc::vid_t>& old_to_new = reordered_result.second;

  assert(reordered.num_vertices == original.num_vertices);
  assert(reordered.num_edges() == original.num_edges());
  assert(reordered.symmetric == original.symmetric);
  assert(reordered.has_in_csr() == original.has_in_csr());
  assert(old_to_new.size() == original.num_vertices);

  std::vector<bool> seen(original.num_vertices, false);
  std::vector<pdc::vid_t> new_to_old(original.num_vertices);
  for (pdc::vid_t old_id = 0; old_id < original.num_vertices; ++old_id) {
    const pdc::vid_t new_id = old_to_new[old_id];
    assert(new_id < original.num_vertices && !seen[new_id]);
    seen[new_id] = true;
    new_to_old[new_id] = old_id;
  }
  for (std::size_t i = 1; i < new_to_old.size(); ++i) {
    const auto degree = [&original](pdc::vid_t v) {
      return original.out_degree(v) + original.in_degree(v);
    };
    assert(degree(new_to_old[i - 1]) >= degree(new_to_old[i]));
  }

  for (pdc::vid_t old_src = 0; old_src < original.num_vertices; ++old_src)
    for (pdc::eid_t e = original.out_offsets[old_src]; e < original.out_offsets[old_src + 1]; ++e)
      assert(reordered.has_out_edge(old_to_new[old_src], old_to_new[original.out_edges[e]]));

  const pdc::vid_t original_src = pdc::pick_default_source(original);
  const pdc::BFSResult original_bfs = pdc::bfs_sequential_csr(original, original_src);
  const pdc::vid_t reordered_src = old_to_new[original_src];
  const pdc::BFSResult reordered_bfs = pdc::bfs_sequential_csr(reordered, reordered_src);
  for (pdc::vid_t old_id = 0; old_id < original.num_vertices; ++old_id)
    assert(original_bfs.level[old_id] == reordered_bfs.level[old_to_new[old_id]]);

  pdc::PRDeltaParams params;
  const pdc::PRDeltaResult original_pr =
      pdc::pagerank_delta_sequential_push(original, params);
  const pdc::PRDeltaResult reordered_pr =
      pdc::pagerank_delta_sequential_push(reordered, params);
  assert(original_pr.iterations == reordered_pr.iterations);
  assert(original_pr.frontier_sizes == reordered_pr.frontier_sizes);
  double l1_error = 0.0;
  for (pdc::vid_t old_id = 0; old_id < original.num_vertices; ++old_id)
    l1_error += std::fabs(original_pr.rank[old_id] - reordered_pr.rank[old_to_new[old_id]]);
  assert(l1_error < 1e-6);

  pdc::BuildOptions no_incoming;
  no_incoming.build_incoming = false;
  const pdc::CSRGraph without_incoming =
      pdc::build_csr(7, std::move(edges), no_incoming);
  const auto reordered_without_incoming = pdc::reorder_by_degree(without_incoming);
  assert(!reordered_without_incoming.first.has_in_csr());
  assert(reordered_without_incoming.first.num_edges() == without_incoming.num_edges());

  std::cout << "reorder tests passed\n";
}
