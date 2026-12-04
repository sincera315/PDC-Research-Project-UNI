#include "vector_sparse.h"
#include <omp.h>
namespace vs {

Layout build_layout(vid n, const eoff* off, const vid* adj) {
    Layout L;
    L.vec_off.assign((size_t)n + 1, 0);
    for (vid v = 0; v < n; ++v) {
        eoff deg = off[v + 1] - off[v];
        L.vec_off[v + 1] = L.vec_off[v] + (deg + LANES - 1) / LANES;
        L.real_edges += deg;
    }
    L.num_vectors = L.vec_off[n];
    L.padding = L.num_vectors * LANES - L.real_edges;
    L.elems.allocate(L.num_vectors * LANES);
    size_t cf = 0;
    #pragma omp parallel for schedule(dynamic, 4096) reduction(+ : cf)
    for (long v = 0; v < (long)n; ++v) {
        const eoff b = off[v], deg = off[v + 1] - off[v];
        for (eoff j = L.vec_off[v]; j < L.vec_off[v + 1]; ++j) {
            vid t[LANES] = {0, 0, 0, 0}; bool ok[LANES];
            for (int l = 0; l < LANES; ++l) {
                eoff idx = (j - L.vec_off[v]) * LANES + l;
                ok[l] = idx < deg;
                if (ok[l]) t[l] = adj[b + idx];
            }
            bool free = true;                     // valid targets pairwise distinct?
            for (int a = 0; a < LANES; ++a)
                for (int c = a + 1; c < LANES; ++c)
                    if (ok[a] && ok[c] && t[a] == t[c]) free = false;
            if (free) ++cf;
            for (int l = 0; l < LANES; ++l)
                L.elems[j * LANES + l] = pack(t[l], ok[l], free, (vid)v, l);
        }
    }
    L.cfree_vectors = cf;
    return L;
}

Graph build_graph(vid n, const eoff* oo, const vid* oa, const eoff* io, const vid* ia) {
    Graph g; g.n = n; g.m = oo[n];
    g.out_deg.resize(n);
    for (vid v = 0; v < n; ++v) g.out_deg[v] = (uint32_t)(oo[v + 1] - oo[v]);
    g.vsd = build_layout(n, io, ia);
    g.vss = build_layout(n, oo, oa);
    return g;
}

bool verify_layout(const Layout& L, vid n, const eoff* off, const vid* adj, std::string* err) {
    auto fail = [&](const std::string& s) { if (err) *err = s; return false; };
    if (((uintptr_t)L.elems.data() & 63) != 0) return fail("elems not 64-byte aligned");
    for (vid v = 0; v < n; ++v) {
        eoff deg = off[v + 1] - off[v];
        if (L.vec_off[v + 1] - L.vec_off[v] != (deg + 3) / 4) return fail("vector count wrong at v=" + std::to_string(v));
        for (eoff i = 0; i < (L.vec_off[v + 1] - L.vec_off[v]) * 4; ++i) {
            uint64_t x = L.elems[L.vec_off[v] * 4 + i];
            if (i < deg) { if (!is_valid(x) || nbr_of(x) != adj[off[v] + i]) return fail("neighbour mismatch at v=" + std::to_string(v)); }
            else if (is_valid(x)) return fail("padding lane marked valid at v=" + std::to_string(v));
        }
        for (eoff j = L.vec_off[v]; j < L.vec_off[v + 1]; ++j)
            if (owner_of(&L.elems[j * 4]) != v) return fail("owner id mismatch at v=" + std::to_string(v));
    }
    return true;
}
}  // namespace vs
