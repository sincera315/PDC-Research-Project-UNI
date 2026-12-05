// graph_io.cpp -- CSR construction, loaders, synthetic generators.
#include "graph_api.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>

namespace pdc {

// ------------------------------------------------------------------ CSR build
void build_incoming_csr(CSRGraph& g) {
  const vid_t n = g.num_vertices;
  g.in_offsets.assign(std::size_t(n) + 1, 0);
  for (vid_t v : g.out_edges) g.in_offsets[std::size_t(v) + 1]++;
  for (vid_t v = 0; v < n; ++v) g.in_offsets[v + 1] += g.in_offsets[v];
  g.in_edges.resize(g.out_edges.size());
  std::vector<eid_t> cursor(g.in_offsets.begin(), g.in_offsets.end() - 1);
  for (vid_t u = 0; u < n; ++u)  // ascending u => incoming lists come out sorted
    for (eid_t e = g.out_offsets[u]; e < g.out_offsets[u + 1]; ++e)
      g.in_edges[cursor[g.out_edges[e]]++] = u;
}

CSRGraph build_csr(vid_t n, EdgeList edges, const BuildOptions& opt) {
  if (opt.symmetrize) {
    const std::size_t m = edges.size();
    edges.reserve(2 * m);
    for (std::size_t i = 0; i < m; ++i) {
      const vid_t a = edges[i].first, b = edges[i].second;
      edges.emplace_back(b, a);
    }
  }
  std::vector<eid_t> off(std::size_t(n) + 1, 0);
  for (const auto& e : edges) {
    if (e.first >= n || e.second >= n) throw std::runtime_error("build_csr: vertex id out of range");
    if (opt.remove_self_loops && e.first == e.second) continue;
    off[std::size_t(e.first) + 1]++;
  }
  for (vid_t v = 0; v < n; ++v) off[v + 1] += off[v];

  std::vector<vid_t> adj(off[n]);
  {
    std::vector<eid_t> cursor(off.begin(), off.end() - 1);
    for (const auto& e : edges) {
      if (opt.remove_self_loops && e.first == e.second) continue;
      adj[cursor[e.first]++] = e.second;
    }
  }
  edges.clear();
  edges.shrink_to_fit();

  // Sort each adjacency list, drop duplicates, compact in place.
  CSRGraph g;
  g.num_vertices = n;
  g.symmetric = opt.symmetrize;
  g.out_offsets.assign(std::size_t(n) + 1, 0);
  eid_t write = 0;
  for (vid_t v = 0; v < n; ++v) {
    const eid_t b = off[v], e = off[v + 1];
    std::sort(adj.begin() + b, adj.begin() + e);
    g.out_offsets[v] = write;
    bool first = true;
    vid_t prev = 0;
    for (eid_t i = b; i < e; ++i) {
      const vid_t x = adj[i];
      if (opt.deduplicate && !first && x == prev) continue;
      adj[write++] = x;
      prev = x;
      first = false;
    }
  }
  g.out_offsets[n] = write;
  adj.resize(write);
  adj.shrink_to_fit();
  g.out_edges = std::move(adj);
  if (opt.build_incoming) build_incoming_csr(g);
  return g;
}

// ------------------------------------------------------------------- loaders
namespace {
struct FileCloser { void operator()(FILE* f) const { if (f) std::fclose(f); } };
using FilePtr = std::unique_ptr<FILE, FileCloser>;

FilePtr open_or_throw(const std::string& path, const char* mode) {
  FilePtr f(std::fopen(path.c_str(), mode));
  if (!f) throw std::runtime_error("cannot open file: " + path);
  return f;
}
vid_t checked_vid(unsigned long long x) {
  if (x >= std::numeric_limits<vid_t>::max()) throw std::runtime_error("vertex id exceeds 32 bits");
  return vid_t(x);
}
bool ends_with(const std::string& s, const std::string& suf) {
  return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}
}  // namespace

CSRGraph load_edge_list_text(const std::string& path, const BuildOptions& opt) {
  FilePtr f = open_or_throw(path, "r");
  EdgeList edges;
  vid_t max_id = 0;
  bool any = false;
  char line[4096];
  while (std::fgets(line, sizeof line, f.get())) {
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '#' || *p == '%' || *p == '\n' || *p == '\0' || *p == '\r') continue;
    char* end = nullptr;
    const unsigned long long a = std::strtoull(p, &end, 10);
    if (end == p) continue;
    p = end;
    const unsigned long long b = std::strtoull(p, &end, 10);
    if (end == p) continue;
    const vid_t u = checked_vid(a), v = checked_vid(b);
    edges.emplace_back(u, v);
    max_id = std::max(max_id, std::max(u, v));
    any = true;
  }
  return build_csr(any ? max_id + 1 : 0, std::move(edges), opt);
}

CSRGraph load_dimacs_gr(const std::string& path, const BuildOptions& opt) {
  FilePtr f = open_or_throw(path, "r");
  EdgeList edges;
  vid_t n = 0;
  char line[4096];
  while (std::fgets(line, sizeof line, f.get())) {
    if (line[0] == 'p') {
      char tag[16];
      unsigned long long nv = 0, ne = 0;
      if (std::sscanf(line, "p %15s %llu %llu", tag, &nv, &ne) >= 2) {
        n = checked_vid(nv);
        edges.reserve(ne);
      }
    } else if (line[0] == 'a') {
      unsigned long long u = 0, v = 0;
      if (std::sscanf(line, "a %llu %llu", &u, &v) == 2 && u >= 1 && v >= 1)
        edges.emplace_back(checked_vid(u - 1), checked_vid(v - 1));
    }
  }
  return build_csr(n, std::move(edges), opt);
}

CSRGraph load_matrix_market(const std::string& path, const BuildOptions& opt) {
  FilePtr f = open_or_throw(path, "r");
  char line[4096];
  if (!std::fgets(line, sizeof line, f.get()))
    throw std::runtime_error("empty Matrix Market file: " + path);

  char object[16], format[16], field[16], symmetry[16];
  if (std::sscanf(line, "%%%%MatrixMarket %15s %15s %15s %15s", object, format, field,
                  symmetry) != 4)
    throw std::runtime_error("invalid Matrix Market header: " + path);
  auto lowercase = [](char* text) {
    for (; *text; ++text) *text = char(std::tolower(static_cast<unsigned char>(*text)));
  };
  lowercase(object);
  lowercase(format);
  lowercase(field);
  lowercase(symmetry);
  if (std::strcmp(object, "matrix") != 0 || std::strcmp(format, "coordinate") != 0 ||
      (std::strcmp(field, "pattern") != 0 && std::strcmp(field, "integer") != 0 &&
       std::strcmp(field, "real") != 0) ||
      (std::strcmp(symmetry, "general") != 0 && std::strcmp(symmetry, "symmetric") != 0))
    throw std::runtime_error("unsupported Matrix Market graph format: " + path);

  unsigned long long rows = 0, cols = 0, declared_edges = 0;
  bool have_dimensions = false;
  while (std::fgets(line, sizeof line, f.get())) {
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '%' || *p == '\n' || *p == '\0' || *p == '\r') continue;
    if (std::sscanf(p, "%llu %llu %llu", &rows, &cols, &declared_edges) != 3)
      throw std::runtime_error("invalid Matrix Market dimensions: " + path);
    have_dimensions = true;
    break;
  }
  if (!have_dimensions || rows != cols)
    throw std::runtime_error("Matrix Market graph must have square dimensions: " + path);
  const vid_t n = checked_vid(rows);
  if (declared_edges > std::numeric_limits<std::size_t>::max())
    throw std::runtime_error("Matrix Market edge count exceeds addressable memory: " + path);

  EdgeList edges;
  edges.reserve(std::size_t(declared_edges));
  unsigned long long entries = 0;
  while (std::fgets(line, sizeof line, f.get())) {
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '%' || *p == '\n' || *p == '\0' || *p == '\r') continue;
    unsigned long long row = 0, col = 0;
    if (std::sscanf(p, "%llu %llu", &row, &col) != 2 || row == 0 || col == 0 ||
        row > rows || col > cols)
      throw std::runtime_error("invalid Matrix Market coordinate in: " + path);
    edges.emplace_back(checked_vid(row - 1), checked_vid(col - 1));
    if (++entries > declared_edges)
      throw std::runtime_error("Matrix Market contains more entries than declared: " + path);
  }
  if (entries != declared_edges)
    throw std::runtime_error("Matrix Market entry count does not match dimensions: " + path);

  BuildOptions build_options = opt;
  if (std::strcmp(symmetry, "symmetric") == 0) build_options.symmetrize = true;
  return build_csr(n, std::move(edges), build_options);
}

namespace {
struct BinHeader {
  char magic[8];
  std::uint64_t n, m, symmetric;
};
}  // namespace

void save_csr_binary(const CSRGraph& g, const std::string& path) {
  FilePtr f = open_or_throw(path, "wb");
  BinHeader h;
  std::memcpy(h.magic, "PDCCSR01", 8);
  h.n = g.num_vertices;
  h.m = g.num_edges();
  h.symmetric = g.symmetric ? 1 : 0;
  std::fwrite(&h, sizeof h, 1, f.get());
  std::fwrite(g.out_offsets.data(), sizeof(eid_t), g.out_offsets.size(), f.get());
  std::fwrite(g.out_edges.data(), sizeof(vid_t), g.out_edges.size(), f.get());
}

CSRGraph load_csr_binary(const std::string& path, bool build_incoming) {
  FilePtr f = open_or_throw(path, "rb");
  BinHeader h;
  if (std::fread(&h, sizeof h, 1, f.get()) != 1 || std::memcmp(h.magic, "PDCCSR01", 8) != 0)
    throw std::runtime_error("bad .csrbin header: " + path);
  CSRGraph g;
  g.num_vertices = checked_vid(h.n);
  g.symmetric = h.symmetric != 0;
  g.out_offsets.resize(h.n + 1);
  g.out_edges.resize(h.m);
  if (std::fread(g.out_offsets.data(), sizeof(eid_t), g.out_offsets.size(), f.get()) !=
          g.out_offsets.size() ||
      std::fread(g.out_edges.data(), sizeof(vid_t), g.out_edges.size(), f.get()) !=
          g.out_edges.size())
    throw std::runtime_error("truncated .csrbin: " + path);
  if (build_incoming) build_incoming_csr(g);
  return g;
}

CSRGraph load_graph(const std::string& path, const BuildOptions& opt) {
  if (ends_with(path, ".gr")) return load_dimacs_gr(path, opt);
  if (ends_with(path, ".mtx")) return load_matrix_market(path, opt);
  if (ends_with(path, ".csrbin")) return load_csr_binary(path, opt.build_incoming);
  return load_edge_list_text(path, opt);
}

// ---------------------------------------------------------------- generators
CSRGraph generate_uniform_random(vid_t n, double avg_degree, std::uint64_t seed,
                                 const BuildOptions& opt) {
  std::mt19937_64 rng(seed);
  std::uniform_int_distribution<std::uint64_t> pick(0, n - 1);
  const std::size_t m = std::size_t(double(n) * avg_degree);
  EdgeList edges;
  edges.reserve(m);
  for (std::size_t i = 0; i < m; ++i) edges.emplace_back(vid_t(pick(rng)), vid_t(pick(rng)));
  return build_csr(n, std::move(edges), opt);
}

CSRGraph generate_rmat(int scale, int edge_factor, std::uint64_t seed, const BuildOptions& opt) {
  const vid_t n = vid_t(1) << scale;
  const std::size_t m = std::size_t(n) * std::size_t(edge_factor);
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  const double a = 0.57, b = 0.19, c = 0.19;
  EdgeList edges;
  edges.reserve(m);
  for (std::size_t i = 0; i < m; ++i) {
    vid_t u = 0, v = 0;
    for (int bit = 0; bit < scale; ++bit) {
      const double r = uni(rng);
      u <<= 1;
      v <<= 1;
      if (r < a) {}
      else if (r < a + b) v |= 1;
      else if (r < a + b + c) u |= 1;
      else { u |= 1; v |= 1; }
    }
    edges.emplace_back(u, v);
  }
  return build_csr(n, std::move(edges), opt);
}

CSRGraph generate_grid(vid_t rows, vid_t cols) {
  EdgeList edges;
  edges.reserve(std::size_t(rows) * cols * 2);
  for (vid_t r = 0; r < rows; ++r)
    for (vid_t c = 0; c < cols; ++c) {
      const vid_t id = r * cols + c;
      if (c + 1 < cols) edges.emplace_back(id, id + 1);
      if (r + 1 < rows) edges.emplace_back(id, id + cols);
    }
  BuildOptions opt;
  opt.symmetrize = true;
  return build_csr(rows * cols, std::move(edges), opt);
}

bool is_synthetic_spec(const std::string& s) {
  return s.rfind("rmat:", 0) == 0 || s.rfind("grid:", 0) == 0 || s.rfind("uniform:", 0) == 0;
}

CSRGraph make_synthetic(const std::string& spec, std::uint64_t seed) {
  std::vector<std::string> parts;
  std::stringstream ss(spec);
  for (std::string tok; std::getline(ss, tok, ':');) parts.push_back(tok);
  if (parts.size() != 3) throw std::runtime_error("bad synthetic spec: " + spec);
  if (parts[0] == "rmat") return generate_rmat(std::stoi(parts[1]), std::stoi(parts[2]), seed);
  if (parts[0] == "grid") return generate_grid(vid_t(std::stoul(parts[1])), vid_t(std::stoul(parts[2])));
  if (parts[0] == "uniform")
    return generate_uniform_random(vid_t(std::stoul(parts[1])), std::stod(parts[2]), seed);
  throw std::runtime_error("unknown synthetic generator: " + parts[0]);
}

// ------------------------------------------------------------------- queries
vid_t pick_default_source(const CSRGraph& g) {
  vid_t best = 0;
  eid_t best_deg = 0;
  for (vid_t v = 0; v < g.num_vertices; ++v)
    if (g.out_degree(v) > best_deg) { best_deg = g.out_degree(v); best = v; }
  return best;
}

std::string graph_summary(const CSRGraph& g) {
  eid_t max_out = 0, max_in = 0;
  for (vid_t v = 0; v < g.num_vertices; ++v) {
    max_out = std::max(max_out, g.out_degree(v));
    if (g.has_in_csr()) max_in = std::max(max_in, g.in_degree(v));
  }
  std::ostringstream os;
  os << "n=" << g.num_vertices << " m=" << g.num_edges() << " avg_deg="
     << (g.num_vertices ? double(g.num_edges()) / g.num_vertices : 0.0)
     << " max_out_deg=" << max_out << " max_in_deg=" << max_in
     << (g.symmetric ? " (undirected)" : " (directed)");
  return os.str();
}

}  // namespace pdc
