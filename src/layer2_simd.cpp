#include "layer2_simd.h"
#include <immintrin.h>
#include <omp.h>
#include <algorithm>
#include <cmath>

namespace l2 {
using namespace vs;
namespace {

constexpr vid NONE = 0xFFFFFFFFu;
struct alignas(64) LocalList { std::vector<vid> v; };       // 64 B aligned: no false sharing

// ---------- work partitioning (static / dynamic / edge-aware dynamic vertex parallel) ----------
// prefix[i] = cumulative work (in Vector-Sparse vectors) of items [0,i); needed for edge-aware.
template <class Body>
void run_ranges(size_t count, const eoff* prefix, const Config& c, Body&& body) {
    if (count == 0) return;
    const int T = c.threads;
    // Layer 3 option: tiny work lists are not worth chunk setup -> static-vertex-parallel
    const Par par = (c.par != Par::StaticVertex && count < c.static_below) ? Par::StaticVertex : c.par;
    if (par == Par::StaticVertex) {                         // static-vertex-parallel
        #pragma omp parallel num_threads(T)
        {
            size_t t = omp_get_thread_num(), nt = omp_get_num_threads();
            size_t lo = count * t / nt, hi = count * (t + 1) / nt;
            if (lo < hi) body(lo, hi);
        }
        return;
    }
    std::vector<size_t> b;
    if (par == Par::EdgeAwareDynamicVertex && prefix) {     // edge-aware-dynamic-vertex-parallel
        eoff total = prefix[count];
        eoff target = std::max<eoff>(total / ((eoff)T * 16), 32);
        b.push_back(0);
        for (eoff k = 1;; ++k) {
            size_t pos = std::lower_bound(prefix, prefix + count + 1, k * target) - prefix;
            if (pos >= count) break;
            if (pos > b.back()) b.push_back(pos);             // a hub vertex becomes its own chunk
        }
        b.push_back(count);
    } else {                                                  // dynamic-vertex-parallel
        for (size_t p = 0; p < count; p += c.dynamic_grain) b.push_back(p);
        b.push_back(count);
    }
    const long nb = (long)b.size() - 1;
    #pragma omp parallel for schedule(dynamic, 1) num_threads(T)
    for (long i = 0; i < nb; ++i) body(b[i], b[i + 1]);
}

// parallel compaction: out = all i in [0,n) with pred(i)
template <class Pred>
void build_list(size_t n, int T, Pred pred, std::vector<vid>& out) {
    std::vector<size_t> cnt((size_t)T + 1, 0);
    #pragma omp parallel num_threads(T)
    {
        size_t t = omp_get_thread_num(), nt = omp_get_num_threads();
        size_t lo = n * t / nt, hi = n * (t + 1) / nt, k = 0;
        for (size_t i = lo; i < hi; ++i) k += pred(i) ? 1 : 0;
        cnt[t + 1] = k;
        #pragma omp barrier
        #pragma omp single
        { for (size_t i = 0; i < nt; ++i) cnt[i + 1] += cnt[i]; out.resize(cnt[nt]); }
        size_t w = cnt[t];
        for (size_t i = lo; i < hi; ++i) if (pred(i)) out[w++] = (vid)i;
    }
}

inline void atomic_add(double* p, double v) {
    #pragma omp atomic
    *p += v;
}
inline bool cas32(int32_t* p, int32_t expect, int32_t desired) {
    return __atomic_compare_exchange_n(p, &expect, desired, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
}
inline double hsum(__m256d a) {
    __m128d lo = _mm256_castpd256_pd128(a), hi = _mm256_extractf128_pd(a, 1);
    lo = _mm_add_pd(lo, hi);
    lo = _mm_add_sd(lo, _mm_unpackhi_pd(lo, lo));
    return _mm_cvtsd_f64(lo);
}
// 4 x 64-bit lane mask -> 4 x 32-bit lane mask (for the 32-bit level[] gathers)
inline __m128i narrow_mask(__m256i m) {
    return _mm256_castsi256_si128(_mm256_permutevar8x32_epi32(m, _mm256_setr_epi32(0, 2, 4, 6, 0, 0, 0, 0)));
}
inline bool decide_pull(const Config& c, eoff fdeg, eoff m) {
    if (c.dir == Dir::DensePull) return true;
    if (c.dir == Dir::SparsePush) return false;
    return (double)fdeg > c.hybrid_threshold * (double)m;
}

// ================= PageRankDelta edge phase =================
// DensePull: owner (destination) sums contrib[] of its in-neighbours into its own slot. No atomics.
template <Simd S>
void pr_pull_range(const Layout& L, const double* contrib, double* ngh, size_t lo, size_t hi) {
    const uint64_t* e = L.elems.data();
    for (size_t v = lo; v < hi; ++v) {
        const size_t b = L.vec_off[v], f = L.vec_off[v + 1];
        if constexpr (S == Simd::Avx2) {
            const __m256i idmask = _mm256_set1_epi64x((long long)ID_MASK), zero = _mm256_setzero_si256();
            __m256d acc = _mm256_setzero_pd();
            for (size_t k = b; k < f; ++k) {
                __m256i x   = _mm256_load_si256((const __m256i*)(e + 4 * k));
                __m256i vm  = _mm256_cmpgt_epi64(zero, x);                 // bit 63 set -> valid
                __m256d g   = _mm256_mask_i64gather_pd(_mm256_setzero_pd(), contrib,
                                  _mm256_and_si256(x, idmask), _mm256_castsi256_pd(vm), 8);
                acc = _mm256_add_pd(acc, g);
            }
            ngh[v] = hsum(acc);
        } else {
            double s = 0.0; const uint64_t* p = e + 4 * b; const size_t cnt = 4 * (f - b);
            #pragma omp simd reduction(+ : s)
            for (size_t j = 0; j < cnt; ++j) {
                uint64_t x = p[j];
                double c = contrib[x & ID_MASK];                           // dummy id 0 is a safe read
                s += (x >> 63) ? c : 0.0;
            }
            ngh[v] = s;
        }
    }
}

// SparsePush: each frontier source walks its VSS vectors and adds contrib[u] into the targets.
// AVX2 has no scatter and other threads can hit the same target, so the adds stay atomic.
// CFREE vectors (4 distinct targets) issue 4 independent atomics; vectors with duplicate targets
// (multi-edges) merge duplicates into ONE atomic add of c*count.
void pr_push_range(const Layout& L, const vid* F, size_t lo, size_t hi, const double* contrib,
                   double* ngh, bool use_flag) {
    const uint64_t* e = L.elems.data();
    for (size_t i = lo; i < hi; ++i) {
        const vid u = F[i]; const double c = contrib[u];
        if (c == 0.0) continue;
        for (size_t k = L.vec_off[u]; k < L.vec_off[u + 1]; ++k) {
            const uint64_t* x = e + 4 * k;
            if (!use_flag || block_conflict_free(x[0])) {
                for (int l = 0; l < 4; ++l) if (is_valid(x[l])) atomic_add(&ngh[nbr_of(x[l])], c);
            } else {
                for (int l = 0; l < 4; ++l) {
                    if (!is_valid(x[l])) continue;
                    const vid t = nbr_of(x[l]); bool dup = false; int cnt = 1;
                    for (int j = 0; j < l; ++j) if (is_valid(x[j]) && nbr_of(x[j]) == t) dup = true;
                    if (dup) continue;
                    for (int j = l + 1; j < 4; ++j) if (is_valid(x[j]) && nbr_of(x[j]) == t) ++cnt;
                    atomic_add(&ngh[t], c * cnt);
                }
            }
        }
    }
}

// ================= BFS level kernels =================
struct LevelStats { size_t nf = 0; eoff fdeg = 0; };

// DensePull: every unvisited v scans its in-neighbours; stop at first one with level == cur.
template <Simd S>
LevelStats bfs_pull_level(const Graph& g, int32_t* level, vid* parent, int32_t cur, const Config& c) {
    LevelStats st; const Layout& L = g.vsd; const uint64_t* e = L.elems.data();
    run_ranges(g.n, c.par == Par::EdgeAwareDynamicVertex ? L.vec_off.data() : nullptr, c,
        [&](size_t lo, size_t hi) {
            size_t lnf = 0; eoff lfd = 0;
            for (size_t v = lo; v < hi; ++v) {
                if (level[v] != -1) continue;
                const size_t b = L.vec_off[v], f = L.vec_off[v + 1];
                for (size_t k = b; k < f; ++k) {
                    const uint64_t* x = e + 4 * k; unsigned hit;
                    if constexpr (S == Simd::Avx2) {
                        __m256i xv = _mm256_load_si256((const __m256i*)x);
                        __m256i vm = _mm256_cmpgt_epi64(_mm256_setzero_si256(), xv);
                        __m256i ix = _mm256_and_si256(xv, _mm256_set1_epi64x((long long)ID_MASK));
                        __m128i gl = _mm256_mask_i64gather_epi32(_mm_set1_epi32(-2), (const int*)level, ix, narrow_mask(vm), 4);
                        hit = (unsigned)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(gl, _mm_set1_epi32(cur))));
                    } else {
                        unsigned h = 0;
                        #pragma omp simd reduction(| : h)
                        for (int l = 0; l < 4; ++l)
                            h |= (unsigned)(((x[l] >> 63) & 1) & (level[x[l] & ID_MASK] == cur)) << l;
                        hit = h;
                    }
                    if (hit) {
                        level[v] = cur + 1; parent[v] = nbr_of(x[__builtin_ctz(hit)]);
                        ++lnf; lfd += g.out_deg[v]; break;
                    }
                }
            }
            #pragma omp atomic
            st.nf += lnf;
            #pragma omp atomic
            st.fdeg += lfd;
        });
    return st;
}

// SparsePush: gather level[] of the 4 targets, CAS only those still at -1.
template <Simd S>
void bfs_push_level(const Graph& g, const std::vector<vid>& F, int32_t* level, vid* parent,
                    int32_t cur, const Config& c, std::vector<LocalList>& loc) {
    const Layout& L = g.vss; const uint64_t* e = L.elems.data();
    std::vector<eoff> pv;
    if (c.par == Par::EdgeAwareDynamicVertex) {
        pv.resize(F.size() + 1); pv[0] = 0;
        for (size_t i = 0; i < F.size(); ++i) pv[i + 1] = pv[i] + (L.vec_off[F[i] + 1] - L.vec_off[F[i]]);
    }
    run_ranges(F.size(), pv.empty() ? nullptr : pv.data(), c, [&](size_t lo, size_t hi) {
        auto& out = loc[omp_get_thread_num()].v;
        for (size_t i = lo; i < hi; ++i) {
            const vid u = F[i];
            for (size_t k = L.vec_off[u]; k < L.vec_off[u + 1]; ++k) {
                const uint64_t* x = e + 4 * k; unsigned hit;
                if constexpr (S == Simd::Avx2) {
                    __m256i xv = _mm256_load_si256((const __m256i*)x);
                    __m256i vm = _mm256_cmpgt_epi64(_mm256_setzero_si256(), xv);
                    __m256i ix = _mm256_and_si256(xv, _mm256_set1_epi64x((long long)ID_MASK));
                    __m128i gl = _mm256_mask_i64gather_epi32(_mm_set1_epi32(-2), (const int*)level, ix, narrow_mask(vm), 4);
                    hit = (unsigned)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(gl, _mm_set1_epi32(-1))));
                } else {
                    unsigned h = 0;
                    #pragma omp simd reduction(| : h)
                    for (int l = 0; l < 4; ++l)
                        h |= (unsigned)(((x[l] >> 63) & 1) & (level[x[l] & ID_MASK] == -1)) << l;
                    hit = h;
                }
                while (hit) {
                    int l = __builtin_ctz(hit); hit &= hit - 1;
                    vid t = nbr_of(x[l]);
                    if (cas32(&level[t], -1, cur + 1)) { parent[t] = u; out.push_back(t); }
                }
            }
        }
    });
}
}  // namespace

// ============================== BFS driver ==============================
BFSResult bfs(const Graph& g, vid src, const Config& c) {
    const vid n = g.n; const int T = c.threads;
    BFSResult r; r.level.assign(n, -1); r.parent.assign(n, NONE);
    if (src >= n) return r;
    r.level[src] = 0; r.parent[src] = src;
    std::vector<vid> F{src}; bool have_list = true;
    eoff fdeg = g.out_deg[src]; int32_t cur = 0;
    std::vector<LocalList> loc;
    std::vector<vid> next;
    for (;;) {
        size_t nf = 0;
        if (decide_pull(c, fdeg, g.m)) {
            LevelStats s = (c.simd == Simd::Avx2)
                ? bfs_pull_level<Simd::Avx2>(g, r.level.data(), r.parent.data(), cur, c)
                : bfs_pull_level<Simd::OmpSimd>(g, r.level.data(), r.parent.data(), cur, c);
            nf = s.nf; fdeg = s.fdeg; have_list = false;
        } else {
            const bool serial_push = fdeg < c.serial_cutoff_edges;
            if (!have_list) {
                if (serial_push) {
                    F.clear();
                    for (size_t i = 0; i < n; ++i)
                        if (r.level[i] == cur) F.push_back((vid)i);
                } else {
                    const int32_t* lv = r.level.data();
                    build_list(n, T, [&](size_t i) { return lv[i] == cur; }, F);
                }
            }
            if (serial_push) {
                next.clear();
                eoff next_fdeg = 0;
                const Layout& L = g.vss;
                const uint64_t* e = L.elems.data();
                for (const vid u : F) {
                    for (size_t k = L.vec_off[u]; k < L.vec_off[u + 1]; ++k) {
                        const uint64_t* x = e + 4 * k;
                        for (int lane = 0; lane < 4; ++lane) {
                            if (!is_valid(x[lane])) continue;
                            const vid v = nbr_of(x[lane]);
                            if (r.level[v] != -1) continue;
                            r.level[v] = cur + 1;
                            r.parent[v] = u;
                            next.push_back(v);
                            next_fdeg += g.out_deg[v];
                        }
                    }
                }
                F.swap(next);
                nf = F.size();
                fdeg = next_fdeg;
                have_list = true;
            } else {
                if (loc.empty()) loc.resize(T);
                if (c.simd == Simd::Avx2)
                    bfs_push_level<Simd::Avx2>(g, F, r.level.data(), r.parent.data(), cur, c, loc);
                else
                    bfs_push_level<Simd::OmpSimd>(g, F, r.level.data(), r.parent.data(), cur, c, loc);
                F.clear();
                for (auto& l : loc) { F.insert(F.end(), l.v.begin(), l.v.end()); l.v.clear(); }
                nf = F.size(); have_list = true;
                eoff fd = 0;
                #pragma omp parallel for reduction(+ : fd) num_threads(T)
                for (long i = 0; i < (long)F.size(); ++i) fd += g.out_deg[F[i]];
                fdeg = fd;
            }
        }
        if (nf == 0) break;
        ++cur;
    }
    return r;
}

// ============================== PageRankDelta driver ==============================
PRResult pagerank_delta(const Graph& g, const PRParams& P, const Config& c) {
    const long n = g.n; const int T = c.threads; const double inv_n = 1.0 / (double)n;
    PRResult res; res.rank.assign(n, 0.0);
    std::vector<double> delta(n, inv_n), ngh(n, 0.0), contrib(n, 0.0);
    std::vector<uint8_t> active(n, 1);
    double* rank = res.rank.data();
    std::vector<vid> F; eoff fdeg = g.m;
    const uint32_t* deg = g.out_deg.data();

    for (int it = 0; it < P.max_iter; ++it) {
        const bool first = (it == 0);
        // contrib[u] = delta[u] / outdeg[u] for frontier vertices, else 0   (vectorised)
        #pragma omp parallel for simd schedule(static) num_threads(T)
        for (long v = 0; v < n; ++v)
            contrib[v] = (active[v] && deg[v]) ? delta[v] / (double)(deg[v] ? deg[v] : 1) : 0.0;

        if (decide_pull(c, fdeg, g.m)) {
            const Layout& L = g.vsd;
            run_ranges((size_t)n, c.par == Par::EdgeAwareDynamicVertex ? L.vec_off.data() : nullptr, c,
                [&](size_t lo, size_t hi) {
                    if (c.simd == Simd::Avx2) pr_pull_range<Simd::Avx2>(L, contrib.data(), ngh.data(), lo, hi);
                    else                      pr_pull_range<Simd::OmpSimd>(L, contrib.data(), ngh.data(), lo, hi);
                });
        } else {
            const Layout& L = g.vss;
            const uint8_t* act = active.data();
            build_list((size_t)n, T, [&](size_t i) { return act[i] != 0; }, F);
            std::vector<eoff> pv;
            if (c.par == Par::EdgeAwareDynamicVertex) {
                pv.resize(F.size() + 1); pv[0] = 0;
                for (size_t i = 0; i < F.size(); ++i) pv[i + 1] = pv[i] + (L.vec_off[F[i] + 1] - L.vec_off[F[i]]);
            }
            run_ranges(F.size(), pv.empty() ? nullptr : pv.data(), c, [&](size_t lo, size_t hi) {
                pr_push_range(L, F.data(), lo, hi, contrib.data(), ngh.data(), c.conflict_free_push);
            });
        }

        // vertex phase (always static: uniform per-vertex work), vectorised with omp simd
        double l1 = 0.0; size_t cnt = 0; uint64_t fd = 0;
        #pragma omp parallel for simd schedule(static) num_threads(T) reduction(+ : l1, cnt, fd)
        for (long v = 0; v < n; ++v) {
            bool act; pr_step(first, ngh[v], rank[v], delta[v], act, P, inv_n);
            active[v] = act; ngh[v] = 0.0;
            l1 += std::fabs(delta[v]); cnt += act; fd += act ? deg[v] : 0u;
        }
        res.frontier_sizes.push_back(cnt); ++res.iterations; fdeg = fd;
        if (pr_should_stop(l1, cnt, P)) break;
    }
    return res;
}
}  // namespace l2
