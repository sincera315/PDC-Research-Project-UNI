#include "reorder.h"

#include <numeric>

namespace pdc {

std::pair<CSRGraph, std::vector<vid_t>> reorder_by_degree(const CSRGraph& g) {
  std::vector<vid_t> new_to_old(g.num_vertices);
  std::iota(new_to_old.begin(), new_to_old.end(), vid_t{0});
  const bool has_in_csr = g.has_in_csr();
  std::sort(new_to_old.begin(), new_to_old.end(), [&g, has_in_csr](vid_t a, vid_t b) {
    const eid_t degree_a = g.out_degree(a) + (has_in_csr ? g.in_degree(a) : 0);
    const eid_t degree_b = g.out_degree(b) + (has_in_csr ? g.in_degree(b) : 0);
    return degree_a != degree_b ? degree_a > degree_b : a < b;
  });

  std::vector<vid_t> old_to_new(g.num_vertices);
  for (vid_t new_id = 0; new_id < g.num_vertices; ++new_id)
    old_to_new[new_to_old[new_id]] = new_id;

  CSRGraph reordered;
  reordered.num_vertices = g.num_vertices;
  reordered.symmetric = g.symmetric;
  reordered.out_offsets.assign(std::size_t(g.num_vertices) + 1, 0);
  for (vid_t new_id = 0; new_id < g.num_vertices; ++new_id)
    reordered.out_offsets[new_id + 1] =
        reordered.out_offsets[new_id] + g.out_degree(new_to_old[new_id]);

  reordered.out_edges.resize(g.out_edges.size());
  for (vid_t new_id = 0; new_id < g.num_vertices; ++new_id) {
    const vid_t old_id = new_to_old[new_id];
    const eid_t begin = reordered.out_offsets[new_id];
    const eid_t end = reordered.out_offsets[new_id + 1];
    for (eid_t edge = g.out_offsets[old_id]; edge < g.out_offsets[old_id + 1]; ++edge)
      reordered.out_edges[begin + edge - g.out_offsets[old_id]] = old_to_new[g.out_edges[edge]];
    std::sort(reordered.out_edges.begin() + begin, reordered.out_edges.begin() + end);
  }

  if (has_in_csr) build_incoming_csr(reordered);
  return {std::move(reordered), std::move(old_to_new)};
}

}  // namespace pdc
