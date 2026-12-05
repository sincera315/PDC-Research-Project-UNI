#pragma once

#include "graph_api.h"

namespace pdc {

// Reorders vertices by descending total degree (out-degree + in-degree).
// old_to_new maps each original vertex ID to its reordered ID.
std::pair<CSRGraph, std::vector<vid_t>> reorder_by_degree(const CSRGraph& g);

}  // namespace pdc
