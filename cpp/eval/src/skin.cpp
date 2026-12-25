#include "palladion/eval/skin.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "palladion/eval/divide.h"
#include "palladion/eval/rig.h"

namespace palladion::eval {
namespace S = palladion::schema;
namespace {

using U = std::uint32_t;

struct F3 {
  float x = 0, y = 0, z = 0;
};
F3 operator+(F3 a, F3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
F3 operator-(F3 a, F3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
F3 operator*(F3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(F3 a, F3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
F3 cross(F3 a, F3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
F3 unit(F3 a) {
  const float l = std::sqrt(dot(a, a));
  return l > 0 ? a * (1 / l) : F3{};
}
float angle(F3 a, F3 b) { return float(std::acos(double(std::clamp(dot(a, b), -1.f, 1.f)))); }  // of two of length 1
F3 turned(const float* m, F3 v) { return {m[0] * v.x + m[3] * v.y + m[6] * v.z, m[1] * v.x + m[4] * v.y + m[7] * v.z, m[2] * v.x + m[5] * v.y + m[8] * v.z}; }
F3 moved(const float* m, F3 v) { return turned(m, v) + F3{m[9], m[10], m[11]}; }

using Points = std::vector<F3>;

template <class T>
std::span<const T> all(const flatbuffers::Vector<T>* v) {
  return v ? std::span<const T>(v->data(), v->size()) : std::span<const T>{};
}
F3 three(std::span<const float> v, std::size_t k) { return {v[3 * k], v[3 * k + 1], v[3 * k + 2]}; }

void keys(const S::SkinKeys& s, std::span<const float> numbers, Points& p) {
  const auto begins = all(s.begins()), points = all(s.points());
  const auto moves = all(s.moves());
  for (std::size_t k = 0; k + 1 < begins.size(); ++k) {
    const float by = numbers[s.first() + k];
    if (by == 0) continue;
    for (U i = begins[k]; i < begins[k + 1]; ++i) p[points[i]] = p[points[i]] + three(moves, i) * by;
  }
}

// A joint as what its dual quaternion is made of: what it stretches first, then its turn and its place.
struct Dual {
  std::array<float, 9> stretch;
  std::array<float, 4> q, d;
};
Dual dual(const float* m) {
  double own[9], q[4], stretch[9];
  std::copy_n(m, 9, own);
  turn_and_stretch(own, q, stretch);
  Dual out;
  for (std::size_t i = 0; i < 9; ++i) out.stretch[i] = float(stretch[i]);
  const double a = double(m[9]), b = double(m[10]), c = double(m[11]), w = q[0], x = q[1], y = q[2], z = q[3];
  const double d[4] = {-a * x - b * y - c * z, a * w + b * z - c * y, -a * z + b * w + c * x, a * y - b * x + c * w};
  for (std::size_t i = 0; i < 4; ++i) out.q[i] = float(q[i]), out.d[i] = float(d[i] / 2);
  return out;
}

void joints(const S::SkinJoints& s, std::span<const float> matrices, Points& p) {
  const auto begins = all(s.begins());
  std::vector<Dual> duals;
  if (s.turns())
    for (std::size_t j = 0; j < matrices.size() / 12; ++j) duals.push_back(dual(matrices.data() + 12 * j));
  struct Pull {
    U joint;
    float share;
  };
  std::vector<Pull> pulls;
  for (std::size_t i = 0; i < p.size(); ++i) {
    pulls.clear();
    for (U k = begins[i]; k < begins[i + 1]; ++k) {
      const S::SkinPull& x = *s.pulls()->Get(k);
      if (!(x.of() & kOne)) {
        pulls.push_back({x.of(), x.share()});
        continue;
      }
      const S::SkinBend& b = *s.bends()->Get(x.of() & ~kOne);
      const float at = std::clamp(b.along_x() * p[i].x + b.along_y() * p[i].y + b.along_z() * p[i].z + b.from(), 0.f, 1.f) * float(b.pieces());
      const U piece = std::min(U(at), b.pieces() - 1);
      const float share = at - float(piece);
      pulls.push_back({b.first() + piece, x.share() * (1 - share)});
      if (share > 0) pulls.push_back({b.first() + piece + 1, x.share() * share});
    }
    if (pulls.empty()) continue;
    F3 to;
    if (!s.turns()) {
      for (const Pull& x : pulls) to = to + moved(matrices.data() + 12 * x.joint, p[i]) * x.share;
      p[i] = to;
      continue;
    }
    std::array<float, 4> q{}, d{};
    const auto& first = duals[pulls[0].joint].q;
    for (const Pull& x : pulls) {
      const Dual& of = duals[x.joint];
      const float by = of.q[0] * first[0] + of.q[1] * first[1] + of.q[2] * first[2] + of.q[3] * first[3] < 0 ? -x.share : x.share;
      for (std::size_t k = 0; k < 4; ++k) q[k] += of.q[k] * by, d[k] += of.d[k] * by;
      to = to + turned(of.stretch.data(), p[i]) * x.share;
    }
    const float size = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), back = size > 0 ? 1 / size : 1;
    const float w = q[0] * back, dw = d[0] * back;
    const F3 v = F3{q[1], q[2], q[3]} * back, dv = F3{d[1], d[2], d[3]} * back;
    p[i] = to + cross(v, cross(v, to) + to * w) * 2 + (dv * w - v * dw + cross(v, dv)) * 2;
  }
}

void lattice(const S::SkinLattice& s, std::span<const float> numbers, Points& p) {
  const float* back = numbers.data() + s.first();
  const float* to = back + 12;
  const std::span<const float> moves = numbers.subspan(s.first() + 24, 3 * std::size_t(s.u()) * s.v() * s.w());
  if (std::ranges::all_of(moves, [](float v) { return std::abs(v) < 1e-7f; })) return;
  const std::array<U, 3> n{s.u(), s.v(), s.w()};
  const float low[3] = {float(s.low()->x()), float(s.low()->y()), float(s.low()->z())}, high[3] = {float(s.high()->x()), float(s.high()->y()), float(s.high()->z())};
  for (F3& x : p) {
    const F3 q = moved(back, x);
    const float at[3] = {q.x, q.y, q.z};
    float by[3][4];
    std::size_t of[3][4];
    for (std::size_t a = 0; a < 3; ++a) {
      const float step = n[a] > 1 ? (high[a] - low[a]) / float(n[a] - 1) : 1;
      const float place = std::clamp((at[a] - low[a]) / step, -1e6f, 1e6f), cell = std::floor(place), f = place - cell, g = 1 - f;
      by[a][0] = g * g * g / 6, by[a][1] = .5f * f * f * f - f * f + 2.f / 3, by[a][2] = .5f * g * g * g - g * g + 2.f / 3, by[a][3] = f * f * f / 6;
      for (int k = 0; k < 4; ++k) of[a][k] = std::size_t(std::clamp(int(cell) + k - 1, 0, int(n[a]) - 1));
    }
    F3 sum;
    for (std::size_t c = 0; c < 4; ++c)
      for (std::size_t b = 0; b < 4; ++b)
        for (std::size_t a = 0; a < 4; ++a) sum = sum + three(moves, of[0][a] + n[0] * (of[1][b] + n[1] * of[2][c])) * (by[0][a] * by[1][b] * by[2][c]);
    x = x + turned(to, sum) * s.strength();
  }
}

void smooth(const S::SkinSmooth& s, Points& p) {
  const auto begins = all(s.begins()), near = all(s.near()), corners = all(s.corners()), fan = all(s.fan());
  const auto factor = all(s.factor()), kept = all(s.kept());
  Points other(p.size());
  for (U round = 0; round < s.rounds(); ++round) {
    for (std::size_t i = 0; i < p.size(); ++i) {
      F3 sum;
      for (U k = begins[i]; k < begins[i + 1]; ++k) sum = sum + (p[near[k]] - p[i]);
      const U n = begins[i + 1] - begins[i];
      other[i] = n ? p[i] + sum * (factor[i] / float(n)) : p[i];
    }
    p.swap(other);
  }
  for (std::size_t i = 0; i < p.size(); ++i) {
    F3 sum;
    float all_of = 0;
    for (U c = corners[i]; c < corners[i + 1]; ++c) {
      const F3 a = unit(p[fan[2 * c]] - p[i]), b = unit(p[i] - p[fan[2 * c + 1]]), z = unit(cross(a, b)), x = unit(a + b), y = cross(z, x), k = three(kept, c);
      const float w = angle(a, b);
      sum = sum + (x * k.x + y * k.y + z * k.z) * w, all_of += w;
    }
    other[i] = all_of > 0 ? p[i] + sum * (s.scale() / all_of) : p[i];
  }
  p.swap(other);
}

void thickness(const S::SkinThickness& s, Points& p) {
  const auto sizes = all(s.sizes()), corners = all(s.corners());
  Points normals(p.size());
  U start = 0;
  for (const U size : sizes) {
    F3 flat;
    for (U k = 0; k < size; ++k) flat = flat + cross(p[corners[start + k]] - p[corners[start]], p[corners[start + (k + 1) % size]] - p[corners[start]]);
    flat = unit(flat);
    for (U k = 0; k < size; ++k) {
      const F3 here = p[corners[start + k]];
      const float w = angle(unit(p[corners[start + (k + size - 1) % size]] - here), unit(p[corners[start + (k + 1) % size]] - here));
      normals[corners[start + k]] = normals[corners[start + k]] + flat * w;
    }
    start += size;
  }
  const std::size_t n = p.size();
  p.reserve(2 * n);
  for (std::size_t i = 0; i < n; ++i) p.push_back(p[i] - unit(normals[i]) * s.by()->Get(U(i)));
}

void shares(const S::SkinShares& s, Points& p) {
  const auto begins = all(s.begins()), of = all(s.of());
  const auto share = all(s.share());
  Points out(begins.size() - 1);
  for (std::size_t i = 0; i < out.size(); ++i) {
    F3 sum;
    for (U k = begins[i]; k < begins[i + 1]; ++k) sum = sum + p[of[k]] * share[k];
    out[i] = sum;
  }
  p.swap(out);
}

}  // namespace

std::size_t skin_points(const S::SkinData& skin, std::size_t stages) {
  std::size_t n = skin.rest()->size() / 3;
  for (U k = 0; skin.stages() && k < skin.stages()->size() && k < stages; ++k) {
    const S::SkinStage& s = *skin.stages()->Get(k);
    if (s.thickness()) n *= 2;
    if (s.shares()) n = s.shares()->begins()->size() - 1;
  }
  return n;
}

void pose_skin(const S::SkinData& skin, std::span<const float> bent, std::vector<float>& out, std::size_t stages) {
  const auto rest = all(skin.rest());
  const std::size_t matrices = skin.boxes() ? 2 * std::size_t(skin.boxes()->size()) : 0;  // six numbers a joint's box, twelve its matrix
  const std::span<const float> numbers = bent.subspan(matrices);
  static thread_local Points p;
  p.resize(rest.size() / 3);
  for (std::size_t i = 0; i < p.size(); ++i) p[i] = three(rest, i);
  for (U k = 0; skin.stages() && k < skin.stages()->size() && k < stages; ++k) {
    const S::SkinStage& s = *skin.stages()->Get(k);
    if (s.keys()) keys(*s.keys(), numbers, p);
    if (s.joints()) joints(*s.joints(), bent.first(matrices), p);
    if (s.lattice()) lattice(*s.lattice(), numbers, p);
    if (s.smooth()) smooth(*s.smooth(), p);
    if (s.thickness()) thickness(*s.thickness(), p);
    if (s.shares()) shares(*s.shares(), p);
  }
  out.resize(3 * p.size());
  for (std::size_t i = 0; i < p.size(); ++i) out[3 * i] = p[i].x, out[3 * i + 1] = p[i].y, out[3 * i + 2] = p[i].z;
}

DividedSkin divided_skin(const S::SkinData& from) {
  const U last = from.stages()->size() - 1;
  const S::SkinDivide& d = *from.stages()->Get(last)->divide();
  Faces faces;
  faces.points = U(skin_points(from, last));
  faces.sizes = all(d.sizes()), faces.corners = all(d.corners()), faces.edges = all(d.edges()), faces.sharp = all(d.sharp()), faces.uvs = all(d.uvs());
  const Divided made = divide(faces, d.levels());
  DividedSkin out;
  {
    std::unique_ptr<S::SkinDataT> to(from.UnPack());
    auto stage = std::make_unique<S::SkinStageT>();
    stage->shares = std::make_unique<S::SkinSharesT>();
    stage->shares->begins = made.points.begins, stage->shares->of = made.points.of, stage->shares->share = made.points.share;
    to->stages.back() = std::move(stage);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::SkinData::Pack(b, to.get()));
    out.skin.assign(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
  }
  std::vector<U> slots(all(d.slots()).begin(), all(d.slots()).end());
  if (slots.empty()) slots = {0, U(faces.sizes.size())};
  U corner = 0;
  const bool uvs = !made.uvs.empty();
  constexpr U kNone = 0xFFFFFFFFu;
  std::vector<U> first(made.points.size()), other;  // a point's first vertex, and after each vertex its point's next
  for (std::size_t slot = 0; slot + 1 < slots.size(); ++slot) {
    S::ShapeMeshT mesh;
    mesh.points = U(made.points.size());
    U end = corner;
    for (U f = slots[slot]; f < slots[slot + 1]; ++f) end += faces.sizes[f] << 2 * d.levels();
    std::ranges::fill(first, kNone), other.clear();
    const auto vertex = [&](U c) {
      const U point = made.corners[c];
      for (U v = first[point]; v != kNone; v = other[v])
        if (!uvs || (mesh.uvs[2 * v] == made.uvs[2 * c] && mesh.uvs[2 * v + 1] == made.uvs[2 * c + 1])) return v;
      const U v = U(mesh.vertices.size()), one = first[point];
      if (one == kNone) first[point] = v, other.push_back(kNone);
      else other.push_back(other[one]), other[one] = v;
      mesh.vertices.push_back(point), mesh.shares.push_back(first[point]);  // the sides of a seam share a normal
      if (uvs) mesh.uvs.push_back(made.uvs[2 * c]), mesh.uvs.push_back(made.uvs[2 * c + 1]);
      return v;
    };
    for (; corner < end; corner += 4) {
      const U a = vertex(corner), b = vertex(corner + 1), c = vertex(corner + 2), e = vertex(corner + 3);
      for (const U v : {a, b, c, a, c, e}) mesh.indices.push_back(v);
    }
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::ShapeMesh::Pack(b, &mesh));
    out.meshes.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
  }
  return out;
}

}  // namespace palladion::eval
