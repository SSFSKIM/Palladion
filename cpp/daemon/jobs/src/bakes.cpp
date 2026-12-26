#include "bakes.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>

#include "palladion/eval/time.h"
#include "palladion/ir/schema.h"
#include "palladion/sim/cloth.h"

namespace palladion::daemon::jobs::detail {

namespace S = schema;
namespace {

constexpr std::uint32_t kNone = 0xFFFFFFFFu;
using V3 = std::array<double, 3>;
using eval::Mat4;

struct Refused : std::runtime_error {
  Refused(const ir::DiagnosticCode& c, const std::string& what) : std::runtime_error(what), code(c) {}
  const ir::DiagnosticCode& code;
};
[[noreturn]] void refuse(const std::string& what) { throw Refused(ir::code("BAKE_INVALID"), what); }
[[noreturn]] void not_yet(const std::string& what) { throw Refused(ir::code("BAKE_NOT_DONE_YET"), what); }

std::string called(const S::Composition& c, std::uint32_t i) {
  const S::Node& n = *c.nodes()->Get(i);
  return (n.type_name() ? n.type_name()->str() : std::string(S::EnumNameNodeKind(n.kind_type()))) + (n.key() ? "[" + n.key()->str() + "]" : "");
}

// ---- The scene at the moments of a run -----------------------------------------------------------------------------------

Mat4 times(const Mat4& a, const Mat4& b) {
  Mat4 out;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) out[4 * c + r] = a[r] * b[4 * c] + a[4 + r] * b[4 * c + 1] + a[8 + r] * b[4 * c + 2] + a[12 + r] * b[4 * c + 3];
  return out;
}
std::optional<Mat4> back(const Mat4& m) {  // of one whose last row is 0 0 0 1
  const auto at = [&](int r, int c) { return m[4 * c + r]; };
  const auto minor = [&](int r, int c) {
    const int r0 = (r + 1) % 3, r1 = (r + 2) % 3, c0 = (c + 1) % 3, c1 = (c + 2) % 3;
    return at(r0, c0) * at(r1, c1) - at(r0, c1) * at(r1, c0);
  };
  const double det = at(0, 0) * minor(0, 0) + at(0, 1) * minor(0, 1) + at(0, 2) * minor(0, 2);
  if (!(std::abs(det) > 1e-30) || !std::isfinite(det)) return std::nullopt;
  Mat4 out{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) out[4 * c + r] = minor(c, r) / det;
  for (int r = 0; r < 3; ++r) out[12 + r] = -(out[r] * m[12] + out[4 + r] * m[13] + out[8 + r] * m[14]);
  out[15] = 1;
  return out;
}
// Where a space stands and how it is turned, without its scale.
struct Pose {
  std::array<V3, 3> turn{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  // rows
  V3 at{};
};
V3 turned(const std::array<V3, 3>& r, const V3& v) { return {r[0][0] * v[0] + r[0][1] * v[1] + r[0][2] * v[2], r[1][0] * v[0] + r[1][1] * v[1] + r[1][2] * v[2], r[2][0] * v[0] + r[2][1] * v[1] + r[2][2] * v[2]}; }
V3 turned_back(const std::array<V3, 3>& r, const V3& v) { return {r[0][0] * v[0] + r[1][0] * v[1] + r[2][0] * v[2], r[0][1] * v[0] + r[1][1] * v[1] + r[2][1] * v[2], r[0][2] * v[0] + r[1][2] * v[1] + r[2][2] * v[2]}; }
std::array<V3, 3> after(const std::array<V3, 3>& a, const std::array<V3, 3>& b) {  // a after b
  std::array<V3, 3> out;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
  return out;
}
std::array<V3, 3> transposed(const std::array<V3, 3>& a) { return {{{a[0][0], a[1][0], a[2][0]}, {a[0][1], a[1][1], a[2][1]}, {a[0][2], a[1][2], a[2][2]}}}; }
/// The turn, an axis times its angle, that leads from one pose to another, along the axes of either.
V3 turn_between(const std::array<V3, 3>& a, const std::array<V3, 3>& b) {
  const std::array<V3, 3> d = after(transposed(a), b);
  const V3 v{(d[2][1] - d[1][2]) / 2, (d[0][2] - d[2][0]) / 2, (d[1][0] - d[0][1]) / 2};
  const double s = std::hypot(v[0], v[1], v[2]), c = (d[0][0] + d[1][1] + d[2][2] - 1) / 2, k = s > 1e-9 ? std::atan2(s, c) / s : 1;
  return {v[0] * k, v[1] * k, v[2] * k};
}
std::array<V3, 3> turn_of(const V3& v) {
  const double angle = std::hypot(v[0], v[1], v[2]), a = angle > 1e-9 ? std::sin(angle) / angle : 1, b = angle > 1e-9 ? (1 - std::cos(angle)) / (angle * angle) : .5;
  const auto [x, y, z] = v;
  return {{{1 - b * (y * y + z * z), b * x * y - a * z, b * x * z + a * y}, {b * x * y + a * z, 1 - b * (x * x + z * z), b * y * z - a * x}, {b * x * z - a * y, b * y * z + a * x, 1 - b * (x * x + y * y)}}};
}
V3 times(const V3& v, double k) { return {v[0] * k, v[1] * k, v[2] * k}; }
V3 plus(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 less(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double length(const V3& v) { return std::hypot(v[0], v[1], v[2]); }

/// The pose and the scale of a node that turns, shifts and scales alike in all directions; none of any other.
std::optional<std::pair<Pose, double>> pose_of(const Mat4& m) {
  Pose p;
  const double scale = std::hypot(m[0], m[1], m[2]);
  if (!(scale > 1e-9) || !std::isfinite(scale)) return std::nullopt;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) p.turn[r][c] = m[4 * c + r] / scale;
  for (int a = 0; a < 3; ++a)
    for (int b = a; b < 3; ++b)
      if (!(std::abs(p.turn[0][a] * p.turn[0][b] + p.turn[1][a] * p.turn[1][b] + p.turn[2][a] * p.turn[2][b] - (a == b)) < 1e-6)) return std::nullopt;
  if (p.turn[0][0] * (p.turn[1][1] * p.turn[2][2] - p.turn[1][2] * p.turn[2][1]) - p.turn[0][1] * (p.turn[1][0] * p.turn[2][2] - p.turn[1][2] * p.turn[2][0]) + p.turn[0][2] * (p.turn[1][0] * p.turn[2][1] - p.turn[1][1] * p.turn[2][0]) < 0)
    return std::nullopt;  // a mirror
  p.at = {m[12], m[13], m[14]};
  return std::pair{p, scale};
}
bool alike(const Mat4& a, const Mat4& b) {
  for (int k = 0; k < 16; ++k)
    if (!(std::abs(a[k] - b[k]) <= 1e-9)) return false;
  return true;
}
// What two sums of the same things give may differ in their last bits, and a run's name hangs on every bit: so a place counts to
// some 60 millionths of a millimetre, and a speed to as little a second.
double held(double v, double grain) { return std::nearbyint(v / grain) * grain; }
constexpr double kPlace = 1. / (1 << 24), kRate = 1. / (1 << 16);

// What a run asks of the scene at one instant.
struct Seen {
  std::vector<Mat4> world;                    // of each node asked for
  std::vector<std::array<double, 4>> values;  // of each property asked for
  std::vector<double> there;                  // of each node asked after: 0 hidden, 1 there, and between them as it fades
};
class Times {
 public:
  Times(const eval::SceneEvaluator& e, std::vector<std::uint32_t> nodes, std::vector<std::pair<std::uint32_t, S::PropertyId>> values, std::vector<std::uint32_t> there)
      : e_(e), nodes_(std::move(nodes)), values_(std::move(values)), there_(std::move(there)) {}
  void want(std::int64_t t) { at_.try_emplace(t); }
  void look() {  // at the moments that were asked for since the last time
    std::vector<std::pair<const std::int64_t, Seen>*> all;
    for (auto& entry : at_)
      if (entry.second.world.empty() && entry.second.values.empty()) all.push_back(&entry);
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
      for (std::size_t i; (i = next.fetch_add(1)) < all.size();) {
        const eval::EvaluatedScene s = e_.evaluate(all[i]->first);
        for (const std::uint32_t n : nodes_) all[i]->second.world.push_back(s.nodes[n].world);
        for (const auto& [n, p] : values_) all[i]->second.values.push_back(s.nodes[n][p]);
        for (const std::uint32_t n : there_) all[i]->second.there.push_back(s.nodes[n].visible ? std::clamp(s.nodes[n].opacity, 0., 1.) : 0);
      }
    };
    std::vector<std::thread> beside;
    const std::size_t hands = std::min<std::size_t>({std::max(1u, std::thread::hardware_concurrency()), 8, all.size() / 32 + 1});
    for (std::size_t k = 1; k < hands; ++k) beside.emplace_back(work);
    work();
    for (std::thread& t : beside) t.join();
  }
  const Seen& operator[](std::int64_t t) const { return at_.at(t); }
  const std::map<std::int64_t, Seen>& all() const { return at_; }

 private:
  const eval::SceneEvaluator& e_;
  const std::vector<std::uint32_t> nodes_;
  const std::vector<std::pair<std::uint32_t, S::PropertyId>> values_;
  const std::vector<std::uint32_t> there_;
  std::map<std::int64_t, Seen> at_;
};

// ---- A run of cloth ------------------------------------------------------------------------------------------------------

template <class T>
const T* resource(const ir::Container& c, const S::ResourceRef* r) {
  if (!r || r->index() >= c.resources.size()) refuse("names a resource that there is not");
  const auto bytes = c.resource(r->index());
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (!v.VerifyBuffer<T>(nullptr)) refuse("names a resource that is not what it takes it for");
  return flatbuffers::GetRoot<T>(bytes.data());
}
std::span<const float> singles(const ir::Container& c, const S::ResourceRef* r, std::size_t count, const char* what) {
  const auto* v = resource<S::ColumnData>(c, r)->singles();
  if (!v || v->size() != count) refuse(std::string("has ") + std::to_string(v ? v->size() : 0) + " numbers as " + what + ", and it takes " + std::to_string(count));
  for (const float x : *v)
    if (!std::isfinite(x)) refuse(std::string("has a number among ") + what + " that is none");
  return {v->data(), v->size()};
}

struct Setup {
  const S::Composition& comp;
  const ir::Container& container;
  const eval::SceneEvaluator& evaluator;
  const S::Bake& bake;
  std::int64_t moment(std::uint32_t n) const { return bake.begin() + (std::int64_t(n) - bake.settle()) * bake.step(); }
  std::uint32_t last() const { return bake.settle() + bake.steps(); }
};

/// A surface's mesh as something in the way: where it is at the first moment, by `to`, in metres, each place once.
sim::ClothBody body_of(const Setup& u, std::uint32_t node, const Mat4& to) {
  const S::Surface& s = *u.comp.nodes()->Get(node)->kind_as_Surface();
  const S::MeshResource* source = s.source_as_MeshResource();
  if (!source) not_yet("touches " + called(u.comp, node) + ", whose points " + (s.source_as_SampledMesh() ? "are given over time" : "come from a formula") + "; what it touches is a solid or a mesh as yet");
  const S::MeshData& mesh = *resource<S::MeshData>(u.container, source->data());
  const std::uint32_t count = mesh.positions() ? mesh.positions()->size() / 3 : 0, corners = mesh.indices() ? mesh.indices()->size() : 0;
  std::vector<V3> at(count);
  V3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
  for (std::uint32_t v = 0; v < count; ++v)
    for (int k = 0; k < 3; ++k) {
      const auto p = [&](std::uint32_t c) { return mesh.positions()->Get(3 * v + c); };
      at[v][k] = to[k] * p(0) + to[4 + k] * p(1) + to[8 + k] * p(2) + to[12 + k];
      if (!std::isfinite(at[v][k])) refuse("touches " + called(u.comp, node) + ", which has a point that is nowhere");
      low[k] = std::min(low[k], at[v][k]), high[k] = std::max(high[k], at[v][k]);
    }
  if (!corners) refuse("touches " + called(u.comp, node) + ", which has no faces");
  // A corner, a seam of its images: vertices of one place are one point.
  const double near = 1e-6 * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]}), cell = 8 * near;
  sim::ClothBody out;
  std::vector<V3> place;
  std::vector<std::uint32_t> point(count);
  std::map<std::array<std::int64_t, 3>, std::vector<std::uint32_t>> there;
  for (std::uint32_t v = 0; v < count; ++v) {
    const auto of = [&](int k, double off) { return std::int64_t(std::floor((at[v][k] - low[k] + off) / cell)); };
    std::uint32_t found = kNone;
    for (std::int64_t x = of(0, -near); x <= of(0, near); ++x)
      for (std::int64_t y = of(1, -near); y <= of(1, near); ++y)
        for (std::int64_t z = of(2, -near); z <= of(2, near); ++z)
          if (const auto it = there.find({x, y, z}); it != there.end())
            for (const std::uint32_t p : it->second)
              if (length(less(place[p], at[v])) <= near) found = std::min(found, p);
    if (found == kNone) {
      found = std::uint32_t(place.size());
      place.push_back(at[v]), there[{of(0, 0), of(1, 0), of(2, 0)}].push_back(found);
      out.points.push_back({float(held(at[v][0], kPlace)), float(held(at[v][1], kPlace)), float(held(at[v][2], kPlace))});
    }
    point[v] = found;
  }
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> sides;  // each, by how many more faces it is passed one way than the other
  double volume = 0;
  for (std::uint32_t k = 0; k + 2 < corners; k += 3) {
    std::array<std::uint32_t, 3> f{};
    for (std::uint32_t j = 0; j < 3; ++j) {
      const std::uint32_t v = mesh.indices()->Get(k + j);
      if (v >= count) refuse("touches " + called(u.comp, node) + ", a triangle of which names a vertex that there is not");
      f[j] = point[v];
    }
    const V3 a = less(place[f[1]], place[f[0]]), b = less(place[f[2]], place[f[0]]), n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}, o = less(place[f[0]], low);
    if (length(n) <= near * near) continue;
    volume += n[0] * o[0] + n[1] * o[1] + n[2] * o[2];
    for (int j = 0; j < 3; ++j) {
      const std::uint32_t p = f[j], q = f[(j + 1) % 3];
      sides[{std::min(p, q), std::max(p, q)}] += p < q ? 1 : -1;
    }
    out.faces.push_back(f);
  }
  if (out.faces.empty()) refuse("touches " + called(u.comp, node) + ", which has no size when it begins");
  out.open = std::ranges::any_of(sides, [](const auto& s) { return s.second != 0; });
  if (!out.open && volume < 0)
    for (auto& f : out.faces) std::swap(f[1], f[2]);
  return out;
}

/// How many of the points, evenly taken, lie inside a closed body: a cloth that begins there has no way out.
std::pair<std::size_t, std::size_t> inside(const sim::ClothBody& body, const std::vector<std::array<float, 3>>& points, const std::vector<char>& pinned) {
  std::array<float, 3> low = body.points[0], high = low;
  for (const auto& p : body.points)
    for (std::size_t k = 0; k < 3; ++k) low[k] = std::min(low[k], p[k]), high[k] = std::max(high[k], p[k]);
  const std::size_t every = std::max<std::size_t>(1, points.size() / std::clamp<std::size_t>(20'000'000 / body.faces.size(), 64, 4000));
  std::size_t in = 0, asked = 0;
  for (std::size_t v = 0; v < points.size(); v += every) {
    if (pinned[v]) continue;
    ++asked;
    const auto& p = points[v];
    if (p[0] <= low[0] || p[1] <= low[1] || p[2] <= low[2] || p[0] >= high[0] || p[1] >= high[1] || p[2] >= high[2]) continue;
    double round = 0;  // the angle under which the body is seen, over all its faces
    for (const auto& f : body.faces) {
      V3 q[3];
      for (int j = 0; j < 3; ++j)
        for (std::size_t k = 0; k < 3; ++k) q[j][k] = double(body.points[f[std::size_t(j)]][k]) - p[k];
      const auto dot = [](const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
      const double a = length(q[0]), b = length(q[1]), c = length(q[2]);
      const V3 n{q[1][1] * q[2][2] - q[1][2] * q[2][1], q[1][2] * q[2][0] - q[1][0] * q[2][2], q[1][0] * q[2][1] - q[1][1] * q[2][0]};
      round += 2 * std::atan2(dot(q[0], n), a * b * c + dot(q[0], q[1]) * c + dot(q[1], q[2]) * a + dot(q[2], q[0]) * b);
    }
    in += round > 6.283185307;  // half of all round it
  }
  return {in, asked};
}

std::unique_ptr<sim::Plan> cloth_run(const Setup& u, const S::ClothSolver& solver) {
  const S::Bake& b = u.bake;
  if (solver.parts()->size() != 1) not_yet("works out several cloths that touch each other, which is not done yet; give each a run of its own");
  if (b.moments() != 1) not_yet("reads the scene at more than the ends of its steps, which is not done yet");
  const S::ClothPart& part = *solver.parts()->Get(0);
  const S::SampledMesh& drawn = *u.comp.nodes()->Get(b.gives()->Get(0))->kind_as_Surface()->source_as_SampledMesh();
  const S::ShapeMesh& mesh = *resource<S::ShapeMesh>(u.container, drawn.mesh());

  sim::Cloth cloth;
  const std::uint32_t points = mesh.points(), corners = mesh.indices() ? mesh.indices()->size() : 0;
  const std::uint32_t vertices = mesh.vertices() && mesh.vertices()->size() ? mesh.vertices()->size() : points;
  const std::span<const float> pattern = singles(u.container, part.pattern(), std::size_t(2) * vertices, "the pattern");
  const std::span<const float> start = singles(u.container, part.start(), std::size_t(3) * points, "the start");
  cloth.mesh.points = points;
  cloth.mesh.start.resize(points);
  std::memcpy(cloth.mesh.start.data(), start.data(), start.size_bytes());
  for (std::uint32_t k = 0; k + 2 < corners; k += 3) {
    std::array<std::uint32_t, 3> face{};
    for (std::uint32_t j = 0; j < 3; ++j) {
      const std::uint32_t v = mesh.indices()->Get(k + j);
      if (v >= vertices) refuse("is of a mesh with a triangle that names a vertex there is not");
      face[j] = vertices == points && (!mesh.vertices() || !mesh.vertices()->size()) ? v : mesh.vertices()->Get(v);
      cloth.mesh.pattern.push_back({pattern[2 * v], pattern[2 * v + 1]});
    }
    cloth.mesh.faces.push_back(face);
  }
  if (part.layers()) {
    const std::span<const float> layers = singles(u.container, part.layers(), std::size_t(2) * (corners / 3), "the layers");
    cloth.mesh.layers.resize(corners / 3);
    std::memcpy(cloth.mesh.layers.data(), layers.data(), layers.size_bytes());
    for (const auto& l : cloth.mesh.layers)
      if (!(l[0] > 0) || !(l[1] >= 0)) refuse("has a triangle of no layers, or one that bends as no cloth does");
  }
  const S::Fabric& f = *part.fabric();
  cloth.fabric = {f.weight(), f.stretch_warp(), f.stretch_weft(), f.shear(), f.bend_warp(), f.bend_weft(), f.friction(), f.loss()};
  cloth.step = eval::FrameGrid::seconds(b.step()), cloth.steps = b.steps(), cloth.settle = b.settle(), cloth.calm = solver.calm();

  // What it reads. Node 0 is the space, where it has one; then for each pin what it goes along with.
  std::vector<std::uint32_t> nodes, winds, pins, bodies;
  std::vector<std::pair<std::uint32_t, S::PropertyId>> values;
  const std::int32_t space = b.space() == kNone ? -1 : 0;
  if (space == 0) nodes.push_back(b.space());
  std::vector<std::int32_t> with;  // of each pin, and then of each body, among `nodes`: -1 the space itself
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakeWind* w = r.what_as_BakeWind()) {
      winds.push_back(w->node());
      continue;
    }
    if (const S::BakeBody* q = r.what_as_BakeBody()) {
      bodies.push_back(q->node());
      continue;
    }
    const S::BakePin& p = *r.what_as_BakePin();
    sim::ClothPin pin;
    const auto* rows = resource<S::RowList>(u.container, p.points())->rows();
    for (const std::uint32_t v : rows ? std::vector<std::uint32_t>(rows->begin(), rows->end()) : std::vector<std::uint32_t>{}) {
      if (v >= points) refuse("has a pin that holds point " + std::to_string(v) + " of " + std::to_string(points));
      pin.points.push_back(v), pin.at.push_back(cloth.mesh.start[v]);
    }
    cloth.pins.push_back(std::move(pin));
    pins.push_back(p.node());
    with.push_back(p.with() == kNone || p.with() == b.space() ? -1 : std::int32_t(nodes.size()));
    if (with.back() >= 0) nodes.push_back(p.with());
  }
  for (const std::uint32_t q : bodies) with.push_back(std::int32_t(nodes.size())), nodes.push_back(q);
  if (winds.size() > 4) not_yet("is in " + std::to_string(winds.size()) + " winds at once; there may be four");
  const std::size_t first_pin = 2 * winds.size();
  for (const std::uint32_t w : winds) values.push_back({w, S::PropertyId::Velocity}), values.push_back({w, S::PropertyId::Gusts});
  for (const std::uint32_t p : pins) values.push_back({p, S::PropertyId::Strength}), values.push_back({p, S::PropertyId::Slack});

  Times see(u.evaluator, nodes, values, winds);
  const std::int64_t before = u.moment(0), after_all = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  for (std::uint32_t n = 0; n <= u.last(); ++n) see.want(u.moment(n));
  // How far the air of a wind has gone since the scene began is added up frame by frame, whatever a run's own steps are.
  const eval::FrameGrid& grid = u.evaluator.grid();
  std::vector<std::int64_t> frames{0};
  if (!winds.empty()) {
    for (std::int64_t k = 1; grid.frame_start(k - 1) < after_all; ++k) frames.push_back(grid.frame_start(k));
    for (std::int64_t k = -1; grid.frame_start(k + 1) > before; --k) frames.insert(frames.begin(), grid.frame_start(k));
    for (const std::int64_t t : frames) see.want(t);
  }
  see.look();
  // How fast what moves goes where a step begins and where it ends.
  std::vector<char> goes(nodes.size(), 0);
  for (std::size_t i = 0; i < nodes.size(); ++i)
    for (std::uint32_t n = 1; n <= u.last() && !goes[i]; ++n) goes[i] = !alike(see[u.moment(n)].world[i], see[before].world[i]);
  if (std::ranges::any_of(goes, [](char g) { return g != 0; })) {
    for (std::uint32_t n = 0; n < u.last(); ++n) see.want(u.moment(n) + little), see.want(u.moment(n + 1) - little);
    see.look();
  }

  // The space that the cloth lies in, in metres. What is drawn of it is scaled with it, so its size has to stay.
  const bool sails = space == 0 && goes[0];
  const auto space_at = [&](std::int64_t t) -> std::pair<Pose, double> {
    if (space < 0) return {{}, 1};
    const auto p = pose_of(see[t].world[0]);
    if (!p) not_yet("lies in a space that is stretched, skewed or mirrored at " + std::to_string(eval::FrameGrid::seconds(t)) + " s: say its size by width= and height=, and scale it alike in all directions if at all");
    return *p;
  };
  const double metres = space_at(before).second;
  std::map<std::int64_t, Pose> real;  // where it is; while it stands still, but once
  const auto pose = [&](std::int64_t t) -> const Pose& {
    const std::int64_t at = sails ? t : before;
    const auto it = real.find(at);
    if (it != real.end()) return it->second;
    const auto [p, scale] = space_at(at);
    if (std::abs(scale / metres - 1) > 1e-6) not_yet("grows or shrinks at " + std::to_string(eval::FrameGrid::seconds(t)) + " s, and a fabric stays as thick and heavy as it is");
    return real.emplace(at, p).first->second;
  };
  cloth.unit = metres;
  if (metres != 1) {
    for (auto& p : cloth.mesh.start) for (float& x : p) x = float(x * metres);
    for (auto& p : cloth.mesh.pattern) for (double& x : p) x *= metres;
    for (sim::ClothPin& p : cloth.pins) for (auto& at : p.at) for (float& x : at) x = float(x * metres);
  }

  // How it goes as the cloth feels it: `carry` of its speed and of its turning, along its own axes.
  struct Way { V3 v0{}, v1{}, spin0{}, spin1{}; Pose at; };  // over the step that ends at a moment, and where that leads
  for (std::uint32_t n = 0; sails && n <= u.last(); ++n) pose(u.moment(n));  // that it keeps its size
  std::vector<Way> felt(u.last() + 1);
  felt[0].at = pose(before);
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    Way& w = felt[n];
    w.at = felt[n - 1].at;
    if (!sails || b.carry() == 0) continue;
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    const Pose &a = pose(t0), &c = pose(t1);
    const double k = b.carry() / eval::FrameGrid::seconds(little);
    const auto fast = [&](const Pose& p, const Pose& q, const Pose& axes) { return times(turned_back(axes.turn, less(q.at, p.at)), k); };
    w.v0 = fast(a, pose(t0 + little), a), w.v1 = fast(pose(t1 - little), c, c);
    w.spin0 = times(turn_between(a.turn, pose(t0 + little).turn), k), w.spin1 = times(turn_between(pose(t1 - little).turn, c.turn), k);
    if (b.carry() == 1) {
      w.at = c;
    } else {
      const V3 turn = turn_between(a.turn, c.turn);
      const V3 way = turned_back(after(a.turn, turn_of(times(turn, .5))), less(c.at, a.at));
      w.at.at = plus(w.at.at, turned(after(w.at.turn, turn_of(times(turn, .5 * b.carry()))), times(way, b.carry())));
      w.at.turn = after(w.at.turn, turn_of(times(turn, b.carry())));
    }
  }
  // Speeds are taken from two places a little apart. Where one goes over into the next as smoothly as a curve does, they are one,
  // and else it is a start, a stop or a blow.
  for (std::uint32_t n = 1; n < u.last(); ++n)
    for (const auto& [ends, begins, starts, stops] : {std::tuple{&Way::v1, &Way::v0, &Way::v0, &Way::v1}, std::tuple{&Way::spin1, &Way::spin0, &Way::spin0, &Way::spin1}}) {
      V3 &p = felt[n].*ends, &q = felt[n + 1].*begins;
      const double change = std::max(length(less(p, felt[n].*starts)), length(less(felt[n + 1].*stops, q)));
      if (length(less(p, q)) <= .05 * change + 1e-4) p = q = times(plus(p, q), .5);
    }

  // The winds, as the scene has them. One that is hidden doesn't blow, and one that fades freshens or dies down.
  struct Air { V3 way{}; double stir = 0; };  // since the scene began
  std::vector<std::map<std::int64_t, Air>> gone(winds.size());
  const auto wind = [&](std::size_t w, std::int64_t t) { const auto& v = see[t].values[2 * w]; return times(V3{v[0], v[1], v[2]}, see[t].there[w]); };
  const auto gust = [&](std::size_t w, std::int64_t t) { return std::max(0., see[t].values[2 * w + 1][0]); };
  const auto on = [&](std::size_t w, const Air& a, std::int64_t t0, std::int64_t t1) {
    const double h = eval::FrameGrid::seconds(t1 - t0) / 2;
    const V3 v0 = wind(w, t0), v1 = wind(w, t1);
    return Air{plus(a.way, times(plus(v0, v1), h)), a.stir + h * (length(v0) * gust(w, t0) + length(v1) * gust(w, t1))};
  };
  const auto zero = std::size_t(std::ranges::lower_bound(frames, std::int64_t(0)) - frames.begin());
  for (std::size_t w = 0; w < winds.size(); ++w) {
    gone[w][0] = {};
    for (std::size_t k = zero + 1; k < frames.size(); ++k) gone[w][frames[k]] = on(w, gone[w][frames[k - 1]], frames[k - 1], frames[k]);
    for (std::size_t k = zero; k-- > 0;) gone[w][frames[k]] = on(w, gone[w][frames[k + 1]], frames[k + 1], frames[k]);
  }
  const auto air = [&](std::size_t w, std::int64_t t) {
    auto from = gone[w].upper_bound(t);
    --from;  // the first frame lies at or before the first moment
    return from->first == t ? from->second : on(w, from->second, from->first, t);
  };

  // What holds the pins: how the space of each has gone since the start, as the run's own space sees it.
  std::vector<Mat4> from_start(with.size());
  const auto moves = [&](std::size_t p) { return with[p] >= 0 && (goes[std::size_t(with[p])] || sails); };
  const auto seen_from = [&](std::size_t p, std::int64_t t) {
    const Pose& o = pose(t);
    const V3 back = times(turned_back(o.turn, o.at), -1);
    return times(Mat4{o.turn[0][0], o.turn[0][1], o.turn[0][2], 0, o.turn[1][0], o.turn[1][1], o.turn[1][2], 0, o.turn[2][0], o.turn[2][1], o.turn[2][2], 0, back[0], back[1], back[2], 1}, see[t].world[std::size_t(with[p])]);
  };
  for (std::size_t p = 0; p < with.size(); ++p)
    if (moves(p)) {
      const auto turned = back(seen_from(p, before));
      if (!turned) refuse((p < pins.size() ? "is pinned to " : "touches ") + called(u.comp, nodes[std::size_t(with[p])]) + ", which has no size when it begins");
      from_start[p] = *turned;
    }
  for (std::size_t q = 0; q < bodies.size(); ++q) cloth.bodies.push_back(body_of(u, bodies[q], seen_from(pins.size() + q, before)));
  if (!bodies.empty()) {
    std::vector<char> pinned(points, 0);
    for (const sim::ClothPin& p : cloth.pins)
      for (const std::uint32_t v : p.points) pinned[v] = 1;
    for (std::size_t q = 0; q < bodies.size(); ++q)
      if (!cloth.bodies[q].open)
        if (const auto [in, asked] = inside(cloth.bodies[q], cloth.mesh.start, pinned); in)
          refuse("begins with " + std::to_string(std::max<std::size_t>(1, 100 * in / asked)) + " % of it inside " + called(u.comp, bodies[q]) +
                 ", which it touches and so can't get out of. Begin with it outside, as by cloth.next_to(table, P.OUT, buff=.1)");
  }
  const auto rows = [](const Mat4& m, double grain) {
    std::array<float, 12> out;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c) out[std::size_t(4 * r + c)] = float(held(m[std::size_t(4 * c + r)], grain));
    return out;
  };
  const auto rate = [&](std::size_t p, std::int64_t a, std::int64_t c) {
    const Mat4 m0 = times(seen_from(p, a), from_start[p]), m1 = times(seen_from(p, c), from_start[p]);
    Mat4 out;
    for (std::size_t k = 0; k < 16; ++k) out[k] = (m1[k] - m0[k]) / eval::FrameGrid::seconds(c - a);
    return rows(out, kRate);
  };

  const auto three = [](const V3& v, double grain) { return std::array<float, 3>{float(held(v[0], grain)), float(held(v[1], grain)), float(held(v[2], grain))}; };
  const auto nine = [](const std::array<V3, 3>& r) {
    std::array<float, 9> out;
    for (std::size_t k = 0; k < 9; ++k) out[k] = float(held(r[k / 3][k % 3], kPlace));
    return out;
  };
  std::vector<sim::ClothGiven> given(u.last() + 1);
  const S::Vec3* g = b.gravity();
  std::vector<char> free(with.size(), 0);  // the pins that have let go
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::ClothGiven& now = given[n];
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    const Way& way = felt[n];
    now.space.gravity = g ? three({g->x(), g->y(), g->z()}, kPlace) : std::array<float, 3>{};
    now.space.v0 = three(way.v0, kRate), now.space.v1 = three(way.v1, kRate), now.space.before = n > 1 ? three(felt[n - 1].v1, kRate) : now.space.v0;
    now.space.spin0 = three(way.spin0, kRate), now.space.spin1 = three(way.spin1, kRate), now.space.spun_before = n > 1 ? three(felt[n - 1].spin1, kRate) : now.space.spin0;
    now.space.turn0 = nine(felt[n - 1].at.turn), now.space.turn1 = nine(way.at.turn);
    for (std::size_t w = 0; w < winds.size(); ++w) {
      sim::ClothGust s;
      const Air a0 = air(w, t0), a1 = air(w, t1);
      s.v0 = three(wind(w, t0), kRate), s.v1 = three(wind(w, t1), kRate);
      s.gust0 = float(gust(w, t0)), s.gust1 = float(gust(w, t1));
      if (s.gust0 > 0 || s.gust1 > 0) {  // an even air is the same wherever it comes from
        s.way0 = three(less(a0.way, felt[n - 1].at.at), kRate), s.way1 = three(less(a1.way, way.at.at), kRate);
        s.stir0 = float(held(a0.stir, kRate)), s.stir1 = float(held(a1.stir, kRate));
      }
      s.size = float(u.comp.nodes()->Get(winds[w])->kind_as_Wind()->lumps());
      now.winds.push_back(s);
    }
    for (std::size_t p = 0; p < with.size(); ++p) {
      const auto value = [&](std::int64_t t, std::size_t k) { return see[t].values[first_pin + 2 * p + k][0]; };
      sim::ClothHold h;
      const bool body = p >= pins.size();
      h.strength = body || value(t0, 0) > 0 ? 1.f : 0.f;
      h.at0 = h.at1 = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
      if (h.strength == 0) {  // what has let go doesn't matter to the cloth
        free[p] = 1;
      } else {
        if (free[p]) not_yet("has a pin that let go and takes hold again at " + std::to_string(eval::FrameGrid::seconds(t0)) + " s, which is not done yet");
        if (!body) h.slack0 = float(std::max(0., value(t0, 1))), h.slack1 = float(std::max(0., value(t1, 1)));
        if (moves(p)) {
          h.at0 = rows(times(seen_from(p, t0), from_start[p]), kPlace), h.at1 = rows(times(seen_from(p, t1), from_start[p]), kPlace);
          h.rate0 = rate(p, t0, t0 + little), h.rate1 = rate(p, t1 - little, t1);
        }
      }
      now.holds.push_back(h);
    }
    const auto finite = [](const auto& all) {
      std::array<float, sizeof all / sizeof(float)> v;
      std::memcpy(v.data(), &all, sizeof all);
      return std::ranges::all_of(v, [](float x) { return std::isfinite(x); });
    };
    if (!finite(now.space)) refuse("lies in something that is nowhere at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
    for (const sim::ClothGust& s : now.winds)
      if (!finite(s)) refuse("is in a wind that is no number at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
    for (const sim::ClothHold& h : now.holds)
      if (!finite(h)) refuse("is pinned to something, or touches it, that is nowhere at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
  }
  return sim::cloth_plan(std::move(cloth), [given = std::move(given)](std::uint32_t n) { return given.at(n); });
}

// Every place in a package that names a blob by its number (package.fbs, "an index into ScenePackage.blobs").
template <class F>
void each_blob(S::ScenePackageT& p, F&& f) {
  const auto file = [&](std::unique_ptr<S::ClipFileT>& c) { if (c) f(c->blob); };
  for (auto& n : p.composition->nodes) {
    if (S::SurfaceT* s = n->kind.AsSurface())
      if (S::SampledMeshT* m = s->source.AsSampledMesh())
        for (auto& k : m->samples) f(k->points);
    if (S::FootageT* t = n->kind.AsFootage()) file(t->file);
  }
  for (auto& c : p.composition->narrations) f(c->blob);
  for (auto& c : p.composition->sounds) f(c->blob);
  for (auto& c : p.composition->generated) {
    file(c->file), file(c->interpolated);
    if (c->first != kNone) f(c->first);
    if (c->last != kNone) f(c->last);
  }
}

}  // namespace

bool bake_runs(const S::ScenePackage& package, const ir::Container& container, const eval::SceneEvaluator& evaluator, ir::Diagnostics& d, std::vector<BakeRun>& out) {
  const S::Composition& comp = *package.composition();
  bool ok = true;
  for (std::uint32_t i = 0; comp.nodes() && i < comp.nodes()->size(); ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    const S::Bake* b = n.kind_as_Bake();
    if (!b) continue;
    try {
      BakeRun run;
      run.state = {i, called(comp, b->gives()->Get(0)), 0, b->steps() + 1, b->settle(), b->begin(), b->step()};
      run.gives.assign(b->gives()->begin(), b->gives()->end());
      const Setup u{comp, container, evaluator, *b};
      const S::ClothSolver* cloth = b->solver_as_ClothSolver();
      if (!cloth) not_yet("has a solver that there is not");
      run.plan = cloth_run(u, *cloth);
      run.names = std::make_unique<const sim::Names>(*run.plan);
      out.push_back(std::move(run));
    } catch (const std::runtime_error& e) {
      const auto* refused = dynamic_cast<const Refused*>(&e);
      ir::Diagnostic& x = d.add(refused ? refused->code : ir::code("BAKE_INVALID"), called(comp, b->gives()->Get(0)) + (refused ? " " : ": ") + e.what());
      x.node_id = n.id();
      if (const auto* p = n.provenance()) {
        if (p->file()) x.file = p->file()->str();
        x.line = p->line();
      }
      ok = false;
    }
  }
  return ok;
}

bool bakes_stage(ir::PackageBuild& build, const std::filesystem::path& root, ir::Diagnostics& d, std::vector<BakeState>* states) {
  {
    const auto* nodes = build.view().composition()->nodes();
    if (!nodes || std::ranges::none_of(*nodes, [](const S::Node* n) { return n->kind_as_Bake() != nullptr; })) return true;
  }
  {  // a run without a number of steps goes on to the scene's end
    S::ScenePackageT& object = build.object();
    const auto& timing = object.composition->timing;
    const std::int64_t frames = timing && object.baked && timing->root < object.baked->solved.size() ? object.baked->solved[timing->root].end() : 0;
    for (auto& n : object.composition->nodes)
      if (S::BakeT* b = n->kind.AsBake(); b && b->steps == 0) {
        const eval::FrameGrid grid(object.frame_rate->num(), object.frame_rate->den());
        const std::int64_t left = grid.frame_start(frames) - b->begin;
        b->steps = std::uint32_t(std::max<std::int64_t>(left / b->step + (left % b->step > 0), 0));
      }
  }
  const std::optional<ir::BuiltPackage> so_far = build.closed_so_far(d);
  if (!so_far) return false;
  std::optional<ir::Container> container = ir::parse_container(so_far->file, ir::Verify::Structure, d);
  if (!container) return false;
  container->verified = ir::Verify::Full;  // its hashes were computed from these bytes just now
  const std::optional<eval::SceneEvaluator> evaluator = eval::SceneEvaluator::create(*container, d);
  std::vector<BakeRun> runs;
  if (!evaluator || !bake_runs(*container->package(), *container, *evaluator, d, runs)) return false;

  S::ScenePackageT& object = build.object();
  using Key = std::array<std::uint8_t, 32>;
  const auto digest = [](const S::BlobT& b) { Key k{}; std::ranges::copy(*b.digest->bytes(), k.begin()); return k; };
  std::map<Key, std::uint32_t> known;
  for (std::uint32_t i = 0; i < object.blobs.size(); ++i) known[digest(*object.blobs[i])] = i;
  bool grown = false;
  for (BakeRun& run : runs) {
    S::BakeT& bake = *object.composition->nodes[run.state.node]->kind.AsBake();
    const ir::Hash& start = run.names->names[0];
    bake.run = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(start.bytes));
    if (root.empty()) continue;  // the blob stage says what is missing then
    const sim::List list(root, start);
    const std::uint32_t reach = list.reach(*run.names), first = run.plan->settle;
    run.state.before = first - std::min(reach, first);
    if (reach <= first) continue;
    run.state.done = bake.done = reach - first;
    for (std::size_t g = 0; g < run.gives.size(); ++g) {
      S::SampledMeshT& mesh = *object.composition->nodes[run.gives[g]]->kind.AsSurface()->source.AsSampledMesh();
      mesh.samples.clear();
      for (std::uint32_t n = first; n < reach; ++n) {
        const sim::Entry::Sample& s = list.find(run.names->names[n])->samples.at(g);
        const auto [at, fresh] = known.try_emplace(s.digest, std::uint32_t(object.blobs.size()));
        if (fresh) {
          auto blob = std::make_unique<S::BlobT>();
          blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(s.digest));
          blob->size = s.size, blob->role = "shape";
          object.blobs.push_back(std::move(blob)), grown = true;
        }
        auto sample = std::make_unique<S::ShapeSampleT>();
        sample->points = at->second;
        sample->low = std::make_unique<S::Vec3>(s.low[0], s.low[1], s.low[2]), sample->high = std::make_unique<S::Vec3>(s.high[0], s.high[1], s.high[2]);
        sample->fastest = std::make_unique<S::Vec3>(s.fastest[0], s.fastest[1], s.fastest[2]);
        mesh.samples.push_back(std::move(sample));
      }
    }
  }
  if (grown) {  // the table stands in the order of its digests
    std::vector<std::uint32_t> order(object.blobs.size()), place(object.blobs.size());
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::sort(order, [&](std::uint32_t a, std::uint32_t b) { return digest(*object.blobs[a]) < digest(*object.blobs[b]); });
    std::vector<std::unique_ptr<S::BlobT>> sorted;
    for (std::uint32_t k = 0; k < order.size(); ++k) place[order[k]] = k, sorted.push_back(std::move(object.blobs[order[k]]));
    object.blobs = std::move(sorted);
    each_blob(object, [&](std::uint32_t& at) { at = place.at(at); });
  }
  if (states)
    for (const BakeRun& run : runs) states->push_back(run.state);
  return true;
}

}  // namespace palladion::daemon::jobs::detail
