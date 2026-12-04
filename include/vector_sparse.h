// vector_sparse.h  --  Member 2: Grazelle-style 64-bit Vector-Sparse packing (Layer 2)
//
// One packed element = 64 bits:
//   [47:0]   neighbour vertex id
//   [48+8*lane .. ] bits [55:48]  byte <lane> of the 32-bit OWNER vertex id
//                    (4 lanes x 8 bits = the owner id is spread over one 256-bit vector,
//                     like Grazelle spreads the shared vertex id over the vector)
//   [62]     CFREE  (lane 0 only): the valid targets inside this vector are pairwise distinct
//   [63]     VALID  (0 = dummy padding entry, harmless)
// One 256-bit AVX2 vector = 4 elements. Neighbour lists are padded to a multiple of 4.
//   VSD = built from the INCOMING CSR  (owner = destination)  -> DensePull
//   VSS = built from the OUTGOING CSR  (owner = source)       -> SparsePush
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace vs {

using vid  = uint32_t;
using eoff = uint64_t;

constexpr int      LANES       = 4;                       // 4 x 64 bit = 256 bit (AVX2)
constexpr uint64_t ID_MASK     = (1ULL << 48) - 1;
constexpr uint64_t VALID_BIT   = 1ULL << 63;
constexpr uint64_t CFREE_BIT   = 1ULL << 62;
constexpr int      OWNER_SHIFT = 48;

inline uint64_t pack(vid nbr, bool valid, bool cfree, vid owner, int lane) {
    uint64_t x = (uint64_t)nbr & ID_MASK;
    x |= (uint64_t)((owner >> (8 * lane)) & 0xFFu) << OWNER_SHIFT;
    if (valid) x |= VALID_BIT;
    if (lane == 0 && cfree) x |= CFREE_BIT;
    return x;
}
inline bool is_valid(uint64_t x)              { return (x >> 63) != 0; }
inline vid  nbr_of(uint64_t x)                { return (vid)(x & ID_MASK); }
inline bool block_conflict_free(uint64_t l0)  { return ((l0 >> 62) & 1) != 0; }
inline vid  owner_of(const uint64_t* v4) {
    return (vid)(((v4[0] >> 48) & 0xFF) | (((v4[1] >> 48) & 0xFF) << 8) |
                 (((v4[2] >> 48) & 0xFF) << 16) | (((v4[3] >> 48) & 0xFF) << 24));
}

// 64-byte aligned array (one cache line on i5-1235U; every 256-bit vector load is aligned).
template <class T> class AlignedArray {
    T* p_ = nullptr; size_t n_ = 0;
public:
    AlignedArray() = default;
    AlignedArray(const AlignedArray&) = delete;
    AlignedArray& operator=(const AlignedArray&) = delete;
    AlignedArray(AlignedArray&& o) noexcept : p_(o.p_), n_(o.n_) { o.p_ = nullptr; o.n_ = 0; }
    AlignedArray& operator=(AlignedArray&& o) noexcept { std::swap(p_, o.p_); std::swap(n_, o.n_); return *this; }
    ~AlignedArray() { std::free(p_); }
    void allocate(size_t n) {
        std::free(p_); p_ = nullptr; n_ = 0;
        size_t bytes = ((n * sizeof(T) + 63) / 64) * 64; if (!bytes) bytes = 64;
        p_ = static_cast<T*>(std::aligned_alloc(64, bytes));
        if (!p_) throw std::bad_alloc();
        n_ = n;
    }
    T* data() { return p_; }  const T* data() const { return p_; }
    size_t size() const { return n_; }
    T& operator[](size_t i) { return p_[i]; }  const T& operator[](size_t i) const { return p_[i]; }
};

struct Layout {
    AlignedArray<uint64_t> elems;     // 4 * num_vectors packed elements
    std::vector<eoff>      vec_off;   // n+1 : first vector index of each vertex (vector units)
    size_t num_vectors = 0, real_edges = 0, padding = 0, cfree_vectors = 0;
};

struct Graph {                         // everything Layer 2 kernels need
    vid  n = 0;  eoff m = 0;
    std::vector<uint32_t> out_deg;
    Layout vsd;                        // grouped by destination (from incoming CSR)
    Layout vss;                        // grouped by source      (from outgoing CSR)
};

Layout build_layout(vid n, const eoff* off, const vid* adj);
Graph  build_graph(vid n, const eoff* out_off, const vid* out_adj,
                   const eoff* in_off,  const vid* in_adj);
// Round-trip check: decoding the layout must give back exactly the CSR lists.
bool   verify_layout(const Layout& L, vid n, const eoff* off, const vid* adj, std::string* err);

}  // namespace vs
