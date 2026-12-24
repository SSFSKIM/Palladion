// What one view of a frame draws, as `pld-frame-stages solids` writes it (perf/workloads/debris/stages.cpp), and what the
// study makes of it: each triangle's edges, depth and owner in the picture.
//
// File: 8 words (magic, width, height, records, meshes, draws, cards, look), StepUniforms, the records, the draws (draw,
// mesh, see-through, both sides), then each mesh: vertices, indices, six floats a vertex, the indices.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace edges {
using U = std::uint32_t;

struct Step {
  float camPos[4], camBack[4], env[4], lightDir[8][4], lightE[8][4], background[4];
  U size[4], band[4];
};
static_assert(sizeof(Step) == 352);
struct Record {
  float mvp[16], model[16], normal[12], base[4], emission[4], params[4];
  U meta[4];
};
static_assert(sizeof(Record) == 240);

struct F3 {
  float x = 0, y = 0, z = 0;
  friend F3 operator+(F3 a, F3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
  friend F3 operator-(F3 a, F3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
  friend F3 operator*(F3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
  friend F3 operator*(F3 a, F3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
  F3& operator+=(F3 b) { return *this = *this + b; }
};
inline float dot(F3 a, F3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline F3 cross(F3 a, F3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline F3 unit(F3 a) { return a * (1.f / std::max(std::sqrt(dot(a, a)), 1e-30f)); }

struct Mesh {
  std::vector<float> vertices;
  std::vector<U> indices;
  // Per side of each triangle (from corner k to k + 1): a side of another triangle with the same two corners, round a ring;
  // itself where there is none. By the places of the corners, since flat meshes share no vertices.
  std::vector<U> ring;
  void find_rings() {
    struct Key {
      std::array<std::uint32_t, 6> k;
      bool operator==(const Key&) const = default;
    };
    struct Hash {
      std::size_t operator()(const Key& a) const {
        std::size_t h = 1469598103934665603ull;
        for (auto v : a.k) h = (h ^ v) * 1099511628211ull;
        return h;
      }
    };
    std::unordered_map<Key, U, Hash> last;
    last.reserve(indices.size());
    ring.resize(indices.size());
    for (U s = 0; s < indices.size(); ++s) {
      const U t = s / 3 * 3, a = indices[s], b = indices[t + (s + 1) % 3];
      std::array<std::uint32_t, 3> p, q;
      float v[3], w[3];
      for (int i = 0; i < 3; ++i) v[i] = vertices[6 * a + U(i)] + 0.f, w[i] = vertices[6 * b + U(i)] + 0.f;
      std::memcpy(p.data(), v, 12), std::memcpy(q.data(), w, 12);
      if (q < p) std::swap(p, q);
      const auto [at, fresh] = last.try_emplace(Key{{p[0], p[1], p[2], q[0], q[1], q[2]}}, s);
      ring[s] = s;
      if (!fresh) ring[s] = ring[at->second], ring[at->second] = s;
    }
  }
};
struct Draw {
  U draw, mesh, translucent, both_sides;
};

struct Solids {
  U width, height, cards, look;
  Step step;
  std::vector<Record> records;
  std::vector<Mesh> meshes;
  std::vector<Draw> draws;

  explicit Solids(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const auto get = [&](void* p, std::size_t n) {
      if (!in.read(static_cast<char*>(p), std::streamsize(n))) throw std::runtime_error("short file: " + path);
    };
    U head[8];
    get(head, sizeof head);
    if (head[0] != 0x53444c50) throw std::runtime_error("not a file of solids: " + path);
    width = head[1], height = head[2], cards = head[6], look = head[7];
    records.resize(head[3]), meshes.resize(head[4]), draws.resize(head[5]);
    get(&step, sizeof step), get(records.data(), records.size() * sizeof(Record)), get(draws.data(), draws.size() * sizeof(Draw));
    for (Mesh& m : meshes) {
      U n[2];
      get(n, 8);
      m.vertices.resize(std::size_t(n[0]) * 6), m.indices.resize(n[1]);
      get(m.vertices.data(), m.vertices.size() * 4), get(m.indices.data(), m.indices.size() * 4);
    }
  }
};
}  // namespace edges
