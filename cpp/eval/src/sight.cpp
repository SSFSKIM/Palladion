#include "sight.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>

#include "palladion/eval/reads.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/self_check.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using P = S::PropertyId;

constexpr double kGetsBy = .4;       // a place is seen while more of its light than this gets by what stands before it
constexpr double kNearIt = .02;      // of the thing's size: what of the thing is met so near a place is the skin the place is on
constexpr double kOnIt = .001;       // of its size, and what of another thing touches it there
constexpr double kInSpace = .004;    // of the way to a point that is no thing's: what it lies on, if it lies on something
constexpr std::uint32_t kCopies = 50'000;  // more copies than these hide nothing: they are dust
constexpr std::uint32_t kMoving = 5'000;   // nor do more whose rows change, which are placed anew for each frame
constexpr std::size_t kTrees = std::size_t(128) << 20;  // bytes of trees kept from one build to the next
constexpr Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr double kNowhere = std::numeric_limits<double>::quiet_NaN();

names::Solid of_mesh(const S::MeshData& mesh) {
  std::vector<float> at;
  std::vector<std::uint32_t> triangles;
  if (const auto* p = mesh.positions()) at.assign(p->begin(), p->end());
  if (const auto* i = mesh.indices(); i && i->size()) triangles.assign(i->begin(), i->end());
  else
    for (std::uint32_t k = 0; k < at.size() / 3; ++k) triangles.push_back(k);
  return names::Solid(at, triangles);
}

/// The trees of the meshes that were asked for last, by what the meshes hold: a program that builds one scene after another
/// makes each once.
class Trees {
 public:
  std::shared_ptr<const names::Solid> of(const ir::Hash& hash, const S::MeshData& mesh) {
    {
      const std::lock_guard lock(mutex_);
      if (const auto it = kept_.find(hash); it != kept_.end()) return it->second.used = ++uses_, it->second.tree;
    }
    const auto made = std::make_shared<const names::Solid>(of_mesh(mesh));
    const std::lock_guard lock(mutex_);
    if (made->bytes() > kTrees || !kept_.try_emplace(hash, Kept{made, ++uses_}).second) return made;
    held_ += made->bytes();
    while (held_ > kTrees) {
      const auto oldest = std::ranges::min_element(kept_, {}, [](const auto& k) { return k.second.used; });
      held_ -= oldest->second.tree->bytes();
      kept_.erase(oldest);
    }
    return made;
  }

 private:
  struct Kept {
    std::shared_ptr<const names::Solid> tree;
    std::uint64_t used = 0;
  };
  std::mutex mutex_;
  std::map<ir::Hash, Kept> kept_;
  std::size_t held_ = 0;
  std::uint64_t uses_ = 0;
};
Trees& trees() {
  static Trees& all = *new Trees;  // never destroyed: a scene may be being built at the process's end
  return all;
}

/// A formula's surface, over at most kGrid by kGrid of its samples.
names::Solid of_formula(const SceneEvaluator::Impl& e, std::uint32_t node, const EvaluatedScene& scene) {
  const NodePrep& p = e.nodes[node];
  const auto [time, reads] = e.taken_by(node, scene);
  constexpr std::uint32_t kGrid = 49;
  const KernelInfo& k = p.kernel;
  const std::uint32_t nu = std::clamp(k.u_samples, 2u, kGrid), nv = std::clamp(k.v_samples, 2u, kGrid);
  std::vector<float> at;
  std::vector<std::uint32_t> triangles;
  for (std::uint32_t y = 0; y < nv; ++y)
    for (std::uint32_t x = 0; x < nu; ++x) {
      const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1),
                            k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
      double q[3];
      p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<double>(q, 3));
      for (const double c : q) at.push_back(float(c));
      if (const std::uint32_t i = y * nu + x; x && y)
        for (const std::uint32_t t : {i - nu - 1, i - nu, i, i - nu - 1, i, i - 1}) triangles.push_back(t);
    }
  return names::Solid(at, triangles);
}

bool finite(const Mat4& m) { return std::isfinite(m[0] + m[5] + m[10] + m[12] + m[13] + m[14]); }

/// How much a matrix enlarges, on the whole.
double grown(const Mat4& m) {
  return std::cbrt(std::fabs(m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5])));
}

/// The part of the way from a to b, in a cutter's space, that lies in it.
std::pair<double, double> inside_of(S::CutterShape shape, const Vec3& a, const Vec3& b) {
  double lo = 0, hi = 1;
  const auto above = [&](double p, double q) {  // where p + t (q - p) > 0
    if (p <= 0 && q <= 0) hi = -1;
    else if (p < 0) lo = std::max(lo, p / (p - q));
    else if (q < 0) hi = std::min(hi, p / (p - q));
  };
  const auto round = [&](int axes) {
    double u = 0, v = 0, w = -.25;
    for (int c = 0; c < axes; ++c) u += (b[c] - a[c]) * (b[c] - a[c]), v += a[c] * (b[c] - a[c]), w += a[c] * a[c];
    if (u < 1e-300) {
      if (w >= 0) hi = -1;
      return;
    }
    const double d = v * v - u * w;
    if (d <= 0) hi = -1;
    else lo = std::max(lo, (-v - std::sqrt(d)) / u), hi = std::min(hi, (-v + std::sqrt(d)) / u);
  };
  switch (shape) {
    case S::CutterShape::HalfSpace: above(a[2], b[2]); break;
    case S::CutterShape::Box:
      for (int c = 0; c < 3; ++c) above(.5 - a[c], .5 - b[c]), above(.5 + a[c], .5 + b[c]);
      break;
    case S::CutterShape::Ball: round(3); break;
    case S::CutterShape::Cylinder: round(2), above(.5 - a[2], .5 - b[2]), above(.5 + a[2], .5 + b[2]); break;
  }
  return {lo, hi};
}

struct Span {
  double first, second;
  std::uint32_t cutter;
};
using Spans = std::vector<Span>;
Spans taken_of(const std::vector<Seeing::Cut>& cuts, const Vec3& from, const Vec3& to) {
  Spans out;
  for (const Seeing::Cut& c : cuts)
    if (const auto s = inside_of(c.shape, through(c.inside, from), through(c.inside, to)); s.first < s.second) out.push_back({s.first, s.second, c.node});
  return out;
}
bool lies_in(const Spans& spans, double t, std::size_t but) {
  for (std::size_t i = 0; i < spans.size(); ++i)
    if (i != but && t > spans[i].first && t < spans[i].second) return true;
  return false;
}
bool in_body(const Seeing::Bounds& bounds, const Vec3& at) {
  int times = 0;
  for (const auto& [body, inside] : bounds) times += body->around(through(inside, at));
  return times > 0;
}
/// Whether a body has a face where a cutter's surface passes a point: it lies there, and no smaller one that is cut by it does.
bool has_face(const Seeing::Barrier& b, std::uint32_t cutter, const Vec3& at) {
  if (!in_body(b.bounds, at)) return false;
  for (const auto& i : b.inner)
    if (std::ranges::any_of(i->cuts, [&](const Seeing::Cut& c) { return c.node == cutter; }) && in_body(i->bounds, at)) return false;
  return true;
}

/// Where a segment first meets what cutters leave of a surface: its skin outside of them, or of a body a face that it has
/// where one of them ends.
double first_of_cut(const Seeing::Barrier& b, const Vec3& from, const Vec3& to) {
  const Spans gone = taken_of(b.cuts, from, to);
  const Vec3 p = through(b.inside, from), q = through(b.inside, to);
  if (gone.empty()) return b.body->first(p, q);
  const names::Solid::Counts left = [&](double t) { return !lies_in(gone, t, gone.size()); };
  double found = b.body->first(p, q, &left);
  if (b.bounds.empty()) return found;
  for (std::size_t i = 0; i < gone.size(); ++i)
    for (const double t : {gone[i].first, gone[i].second})
      if (t > 0 && t < found && !lies_in(gone, t, i) && has_face(b, gone[i].cutter, between(from, to, t))) found = t;
  return found;
}

/// The share of the way at which a wall is first met; of copies with `only`, the copy of that row.
double first_of(const Seeing::Barrier& b, const Vec3& from, const Vec3& to, std::int32_t only) {
  if (!b.copies) return b.cuts.empty() ? b.body->first(through(b.inside, from), through(b.inside, to)) : first_of_cut(b, from, to);
  const Vec3 p = through(b.inside, from), q = through(b.inside, to);
  double found = 1;
  const auto meets = [&](std::uint32_t row) {
    if (only < 0 || std::uint32_t(only) == row) found = std::min(found, b.body->first(through(b.copies->inside[row], p), through(b.copies->inside[row], q)));
    return false;
  };
  if (only >= 0) meets(std::uint32_t(only));
  else b.copies->crowd.along(p, q, meets);
  return found;
}
/// How much gets by a wall on the way to `to`, and by a copy of the part's own, of row `own`, on the way to `to_own`.
double gets_by(const Seeing::Barrier& b, const Vec3& from, const Vec3& to, std::int32_t own, const Vec3* to_own) {
  if (!b.copies) {
    const bool met = b.cuts.empty() ? b.body->meets(through(b.inside, from), through(b.inside, to)) : first_of_cut(b, from, to) < 1;
    return met ? b.lets_by : 1;
  }
  const Vec3 p = through(b.inside, from), q = through(b.inside, to), r = to_own ? through(b.inside, *to_own) : q;
  double by = 1;
  b.copies->crowd.along(p, q, [&](std::uint32_t row) {
    const bool is_own = own >= 0 && std::uint32_t(own) == row;
    if (is_own && !to_own) return false;
    if (b.body->meets(through(b.copies->inside[row], p), through(b.copies->inside[row], is_own ? r : q))) by *= b.lets_by;
    return by <= kGetsBy;
  });
  return by;
}

}  // namespace

void Takes::take(std::uint32_t node, EvalStep::Kind kind, S::PropertyId property) {
  // Without a clip graph nothing in the package waits for anything: it is evaluated whole.
  if (e_.clip_graph) from_.push_back(e_.clip_graph->steps().position[step_index(node, kind, property)]);
}
void Takes::place(std::uint32_t node) { take(node, EvalStep::Kind::Transform), take(node, EvalStep::Kind::Paint); }
void Takes::value(std::uint32_t node, P property) { take(node, EvalStep::Kind::Property, property); }
void Takes::inputs(std::uint32_t node) { take(node, EvalStep::Kind::Geometry); }
void Takes::ready() {
  if (e_.clip_graph) steps_ = e_.steps_of(from_);
}

std::shared_ptr<const EvaluatedScene> Takes::at(std::int64_t frame) const {
  const std::int64_t t = e_.grid.frame_start(frame);
  if (!e_.clip_graph) return std::make_shared<const EvaluatedScene>(e_.evaluate(t));
  auto out = e_.run_at(t, {}, steps_);
  if (ir::self_check()) {
    // Every step that ran gave what it gives in the whole scene, and every read that was taken is that scene's.
    const EvaluatedScene whole = e_.evaluate(t);
    const auto same = [](const auto& a, const auto& b) { return std::memcmp(&a, &b, sizeof a) == 0; };
    bool ok = true;
    for (const std::uint32_t s : steps_) {
      const EvalStep& step = e_.order[s];
      const EvaluatedNode &a = out->nodes[step.node], &b = whole.nodes[step.node];
      if (step.kind == EvalStep::Kind::Property) ok = ok && same(a[step.property], b[step.property]);
      if (step.kind == EvalStep::Kind::Transform) ok = ok && same(a.local, b.local) && same(a.world, b.world);
      if (step.kind == EvalStep::Kind::Paint) ok = ok && a.visible == b.visible && same(a.opacity, b.opacity);
      if (step.kind == EvalStep::Kind::Geometry) {
        const auto [t0, r0] = e_.taken_by(step.node, *out);
        const auto [t1, r1] = e_.taken_by(step.node, whole);
        ok = ok && t0 == t1;
        for (const std::uint32_t r : step.reads) ok = ok && same(r0[r], r1[r]);
      }
    }
    if (!ok) {
      std::fprintf(stderr, "palladion: a part of frame %lld differs from the whole scene's\n", static_cast<long long>(frame));
      std::abort();
    }
  }
  return out;
}

Seeing::Seeing(const SceneEvaluator& evaluator, Takes takes, const Each& each)
    : evaluator_(evaluator), e_(impl_of(evaluator)), takes_(std::move(takes)) {
  if (e_.camera >= 0) {
    takes_.place(std::uint32_t(e_.camera));
    for (const P p : {P::OrthoHeight, P::VerticalFov, P::LensShift}) takes_.value(std::uint32_t(e_.camera), p);
  }
  std::map<ir::Hash, std::pair<const S::MeshData*, std::shared_ptr<const names::Solid>>> made;
  std::map<std::uint32_t, std::uint32_t> index;
  for (std::uint32_t i = 0; i < e_.nodes.size(); ++i) {
    const NodePrep& p = e_.nodes[i];
    if (p.kind != S::NodeKind::Surface) continue;
    takes_.place(i);
    if (p.surface) takes_.inputs(i);
    if (p.copied >= 0) takes_.inputs(std::uint32_t(p.copied));
    for (const std::uint32_t c : p.cut_by) takes_.place(c);
    if (p.mesh) made.try_emplace(p.geometry.resource, p.mesh, nullptr);
    index[i] = std::uint32_t(things_.size());
    Thing& t = things_.emplace_back();
    t.node = i;
    if (p.body) t.bounds = {index[i]};
    if (const auto first = index.find(p.body_with); p.body_with != kNone && first != index.end()) things_[first->second].bounds.push_back(index[i]);
  }
  std::vector<decltype(made)::value_type*> meshes;
  for (auto& m : made) meshes.push_back(&m);
  each(meshes.size(), [&](std::size_t i) { meshes[i]->second.second = trees().of(meshes[i]->first, *meshes[i]->second.first); });
  const std::int64_t last = std::max<std::int64_t>(evaluator_.duration() - 1, 0);
  takes_.ready();
  const auto start = takes_.at(0);
  std::vector<std::shared_ptr<const EvaluatedScene>> later;
  if (std::ranges::any_of(things_, [&](const Thing& t) { return e_.nodes[t.node].copied >= 0; }))
    for (const std::int64_t f : {last / 2, last}) later.push_back(takes_.at(f));
  each(things_.size(), [&](std::size_t i) {
    Thing& t = things_[i];
    const NodePrep& p = e_.nodes[t.node];
    if (p.mesh) t.still = made.at(p.geometry.resource).second;
    else if (p.surface && !p.surface_varies) t.still = std::make_shared<names::Solid>(of_formula(e_, t.node, *start));
    if (p.copied < 0) return;
    const NodePrep& copies = e_.nodes[std::size_t(p.copied)];
    const std::uint32_t rows = e_.rows->table(copies.copies->table)->rows();
    std::vector<ir::Hash> key = rows_key(std::uint32_t(p.copied), *start);
    const Mat4 at = below_copies(std::uint32_t(i), *start);
    const bool moves = std::ranges::any_of(later, [&](const auto& s) { return rows_key(std::uint32_t(p.copied), *s) != key || below_copies(std::uint32_t(i), *s) != at; });
    t.too_many = rows > (moves ? kMoving : kCopies);
    if (!t.too_many) t.copies = place(std::uint32_t(i), *start, std::move(key));
  });
}

std::vector<std::uint32_t> Seeing::below(std::uint32_t node) const {
  std::vector<std::uint32_t> out;
  for (std::uint32_t k = 0; k < things_.size(); ++k)
    for (std::int32_t i = std::int32_t(things_[k].node); i >= 0; i = e_.nodes[std::size_t(i)].parent)
      if (std::uint32_t(i) == node) {
        out.push_back(k);
        break;
      }
  return out;
}

Eye Seeing::eye(const EvaluatedScene& scene) const {
  Eye out;
  if (e_.camera < 0) return out;
  const EvaluatedNode& c = scene.nodes[std::size_t(e_.camera)];
  out.view = inverse(c.world);
  out.at = {c.world[12], c.world[13], c.world[14]};
  out.flat = e_.nodes[std::size_t(e_.camera)].projection == S::Projection::Orthographic;
  out.lens = out.flat ? e_.frame_size[1] / c[P::OrthoHeight][0] : e_.frame_size[1] / 2 / std::tan(c[P::VerticalFov][0] / 2);
  out.shift = {c[P::LensShift][0], c[P::LensShift][1]};
  return out;
}

/// The solid of a surface at an instant, made anew for one whose points change.
std::shared_ptr<const names::Solid> Seeing::solid(std::uint32_t k, const EvaluatedScene& scene) const {
  if (things_[k].still) return things_[k].still;
  const NodePrep& p = e_.nodes[things_[k].node];
  return p.surface ? std::make_shared<names::Solid>(of_formula(e_, things_[k].node, scene)) : std::make_shared<names::Solid>();
}

std::vector<Seeing::Cut> Seeing::cuts(std::uint32_t node, const EvaluatedScene& scene) const {
  std::vector<Cut> out;
  for (const std::uint32_t c : e_.nodes[node].cut_by)
    if (const Mat4 inside = inverse(scene.nodes[c].world); scene.nodes[c].visible && finite(inside)) out.push_back({c, e_.nodes[c].cutter, inside});
  return out;
}

std::vector<ir::Hash> Seeing::rows_key(std::uint32_t node, const EvaluatedScene& scene) const {
  const NodePrep& copies = e_.nodes[node];
  const std::uint32_t table = copies.copies->table;
  const auto [time, reads] = e_.taken_by(node, scene);
  const RowTables::Instant at{time, reads};
  std::vector<ir::Hash> out{e_.rows->rows_key(table, at)};
  for (const RowPlan::Value& v : copies.copies->places->plan.values)
    if (v.of == RowPlan::Value::Of::Stored || v.of == RowPlan::Value::Of::Formula) out.push_back(e_.rows->key(v.table, v.column, at));
  return out;
}

/// From a surface's own space to that of the Copies above it, but for its row.
Mat4 Seeing::below_copies(std::uint32_t k, const EvaluatedScene& scene) const {
  Mat4 m = kIdentity;
  for (std::int32_t i = std::int32_t(things_[k].node); i != e_.nodes[things_[k].node].copied; i = e_.nodes[std::size_t(i)].parent)
    m = multiply(scene.nodes[std::size_t(i)].local, m);
  return m;
}

std::shared_ptr<const Seeing::Placed> Seeing::place(std::uint32_t k, const EvaluatedScene& scene, std::vector<ir::Hash> key) const {
  const NodePrep& p = e_.nodes[things_[k].node];
  const S::Copies& c = *e_.pkg->composition()->nodes()->Get(std::uint32_t(p.copied))->kind_as_Copies();
  const auto body = solid(k, scene);
  auto out = std::make_shared<Placed>();
  out->rows = std::move(key), out->below = below_copies(k, scene);
  const std::uint32_t rows = e_.rows->table(c.table())->rows();
  Mat4 nowhere;
  nowhere.fill(kNowhere);
  out->at.assign(rows, nowhere), out->inside.assign(rows, nowhere), out->origin.assign(rows, {kNowhere, kNowhere, kNowhere});
  std::vector<names::Crowd::Ball> balls(rows);
  const auto [time, reads] = e_.taken_by(std::uint32_t(p.copied), scene);
  const RowTables::Instant at{time, reads};
  for (std::uint32_t r = 0; r < rows && !body->empty(); ++r) {
    std::array<double, 4> v{};
    const auto has = [&](std::uint32_t column) { return e_.rows->value(c.table(), column, r, at, {v.data(), e_.rows->width(c.table(), column)}); };
    if (c.shown() != kNone && (!has(c.shown()) || !std::isfinite(v[0]) || v[0] == 0)) continue;
    std::uint32_t which = 0;
    if (c.which() != kNone) {
      if (!has(c.which()) || !(std::floor(v[0] + .5) >= 0)) continue;
      which = std::uint32_t(std::min(std::floor(v[0] + .5), 4e9));
    }
    if (which != p.child) continue;
    Mat4 m = kIdentity;
    if (c.turn() != kNone) {
      if (!has(c.turn())) continue;
      const auto [x, y, z, w] = v;
      m = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0, 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
           2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0, 0, 0, 0, 1};
    }
    if (c.size() != kNone) {
      if (!has(c.size())) continue;
      const bool one = e_.rows->width(c.table(), c.size()) == 1;
      for (std::size_t a = 0; a < 3; ++a)
        for (std::size_t b = 0; b < 3; ++b) m[4 * a + b] *= v[one ? 0 : a];
    }
    v = {};
    if (c.place() != kNone && !has(c.place())) continue;
    for (std::size_t a = 0; a < 3; ++a) m[12 + a] = v[a];
    const Mat4 whole = multiply(m, out->below), inside = inverse(whole);
    if (!finite(inside) || !finite(whole)) continue;
    out->at[r] = whole, out->inside[r] = inside, out->origin[r] = {m[12], m[13], m[14]};
    const Vec3 middle = between(body->low(), body->high(), .5);
    double far = 0;
    for (int n = 0; n < 8; ++n)
      far = std::max(far, span_of(through(whole, middle), through(whole, {(n & 1 ? body->low() : body->high())[0], (n & 2 ? body->low() : body->high())[1], (n & 4 ? body->low() : body->high())[2]})));
    balls[r] = {through(whole, middle), far};
  }
  out->crowd = names::Crowd(std::move(balls));
  return out;
}

std::shared_ptr<const Seeing::Placed> Seeing::placed(std::uint32_t k, const EvaluatedScene& scene) const {
  const Thing& t = things_[k];
  const std::int32_t over = e_.nodes[t.node].copied;
  if (over < 0 || t.too_many) return nullptr;
  std::vector<ir::Hash> key = rows_key(std::uint32_t(over), scene);
  if (t.still && key == t.copies->rows && below_copies(k, scene) == t.copies->below) return t.copies;
  return place(k, scene, std::move(key));
}

Seeing::Now Seeing::now(std::int64_t frame) const {
  Now out{takes_.at(frame), {}, {}, {}};
  const EvaluatedScene& scene = *out.scene;
  out.eye = eye(scene);
  out.copies.resize(things_.size());
  for (std::uint32_t k = 0; k < things_.size(); ++k) {
    const Thing& t = things_[k];
    const std::int32_t over = e_.nodes[t.node].copied;
    if (over >= 0 && !(out.copies[k] = placed(k, scene))) continue;
    const EvaluatedNode& n = scene.nodes[t.node];
    if (!shows(n)) continue;
    Barrier b{k, 1 - std::clamp(n.opacity, 0., 1.), solid(k, scene), inverse(scene.nodes[over >= 0 ? std::size_t(over) : t.node].world), out.copies[k], cuts(t.node, scene), {}, 0, {}};
    if (b.body->empty() || !finite(b.inside)) continue;
    if (!b.cuts.empty())
      for (const std::uint32_t o : t.bounds) {
        const Mat4& world = scene.nodes[things_[o].node].world;
        b.bounds.push_back({solid(o, scene), inverse(world)});
        b.volume += b.bounds.back().first->volume() * std::pow(grown(world), 3);
      }
    out.walls.push_back(std::move(b));
  }
  std::vector<std::shared_ptr<const Inner>> bodies(out.walls.size());
  for (std::size_t i = 0; i < out.walls.size(); ++i)
    if (!out.walls[i].bounds.empty()) bodies[i] = std::make_shared<const Inner>(Inner{out.walls[i].bounds, out.walls[i].cuts});
  for (std::size_t i = 0; i < bodies.size(); ++i)
    for (std::size_t o = 0; o < bodies.size(); ++o)
      if (bodies[i] && bodies[o] && o != i && (out.walls[o].volume < out.walls[i].volume || (out.walls[o].volume == out.walls[i].volume && o > i)))
        out.walls[i].inner.push_back(bodies[o]);
  std::stable_sort(out.walls.begin(), out.walls.end(), [](const Barrier& a, const Barrier& b) { return a.lets_by < b.lets_by; });
  return out;
}

Vec3 Seeing::where(const Now& now, const Spot& s) const {
  if (s.copied < 0) return through(now.scene->nodes[s.node].world, s.at);
  const auto& copies = now.copies[std::size_t(s.copied)];
  if (!copies) return {kNowhere, kNowhere, kNowhere};
  return through(now.scene->nodes[std::size_t(e_.nodes[s.node].copied)].world, through(copies->at[s.row], s.at));
}

double Seeing::grown_by(const Now& now, const Spot& s) const { return grown(now.scene->nodes[std::size_t(e_.nodes[s.node].copied)].world); }

bool Seeing::taken(const Now& now, const Spot& s, const Vec3& at) const {
  if (s.within) return false;
  for (const Cut& c : cuts(s.node, *now.scene)) {
    const Vec3 p = through(c.inside, at);
    // By how much it has to lie within for that to be no rounding, in the cutter's own lengths.
    const auto slack = [&](std::size_t r) { return kOnIt * s.size * std::hypot(c.inside[r], c.inside[4 + r], c.inside[8 + r]); };
    const double x = slack(0), y = slack(1), z = slack(2), r = .5 - std::max(x, y);
    switch (c.shape) {
      case S::CutterShape::HalfSpace:
        if (p[2] > z) return true;
        break;
      case S::CutterShape::Box:
        if (std::fabs(p[0]) < .5 - x && std::fabs(p[1]) < .5 - y && std::fabs(p[2]) < .5 - z) return true;
        break;
      case S::CutterShape::Ball:
        if (std::hypot(p[0], p[1], p[2]) < std::min(r, .5 - z)) return true;
        break;
      case S::CutterShape::Cylinder:
        if (std::hypot(p[0], p[1]) < r && std::fabs(p[2]) < .5 - z) return true;
        break;
    }
  }
  return false;
}

bool Seeing::open(const Now& now, const Part& part, const Spot& s, const Vec3& to) const {
  if (taken(now, s, to)) return false;
  const Vec3 from = now.eye.from(to);
  const double far = span_of(from, to);
  double by = 1;
  if (s.within) {
    // Where the way to it, and on, meets the thing: nothing stands before that. Of a thing that is seen through, nothing in
    // it either, for the leader would end on that.
    const double size = s.size;
    const Vec3 beyond = between(from, to, 1 + size / std::max(far, 1e-9));
    double front = 1, lets_by = 1;
    for (const Barrier& b : now.walls)
      if (part.is_own[b.surface])
        if (const double at = first_of(b, from, beyond, part.copy); at < front) front = at, lets_by = b.lets_by;
    if (front >= 1) return false;
    const Vec3 end = between(from, beyond, lets_by > kGetsBy ? 1 : front - kOnIt * size / std::max(far + size, 1e-9));
    for (const Barrier& b : now.walls)
      if ((!part.is_own[b.surface] || part.copy >= 0) && b.lets_by < 1 && (by *= gets_by(b, from, end, part.is_own[b.surface] ? part.copy : -1, nullptr)) <= kGetsBy)
        return false;
    return true;
  }
  const auto before = [&](double less) { return between(from, to, far > 0 ? std::max(0., 1 - std::max(less, 1e-4 * far) / far) : 0); };
  const Vec3 own = before(kNearIt * s.size), other = before(part.own.empty() ? kInSpace * far : kOnIt * s.size);
  for (const Barrier& b : now.walls) {
    const bool one = part.is_own[b.surface] && part.copy >= 0;
    if (b.lets_by < 1 && (by *= gets_by(b, from, part.is_own[b.surface] && !one ? own : other, one ? part.copy : -1, one ? &own : nullptr)) <= kGetsBy) return false;
  }
  return true;
}

std::pair<Vec3, Vec3> Seeing::box(const Now& now, const std::vector<std::uint32_t>& surfaces, std::int32_t copy) const {
  Vec3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
  for (const std::uint32_t k : surfaces) {
    const auto body = solid(k, *now.scene);
    const bool copied = e_.nodes[things_[k].node].copied >= 0;
    const std::size_t rows = !copied ? 1 : now.copies[k] ? now.copies[k]->at.size() : 0;
    for (std::size_t r = 0; r < rows && !body->empty(); ++r)
      for (int c = 0; c < 8 && (!copied || copy < 0 || std::size_t(copy) == r); ++c) {
        const Vec3 q = where(now, {things_[k].node, {(c & 1 ? body->low() : body->high())[0], (c & 2 ? body->low() : body->high())[1], (c & 4 ? body->low() : body->high())[2]},
                                   0, copied ? std::int32_t(k) : -1, std::uint32_t(r)});
        if (!std::isfinite(q[0] + q[1] + q[2])) continue;
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], q[a]), high[a] = std::max(high[a], q[a]);
      }
  }
  return {low, high};
}

std::vector<Spot> Seeing::strewn(const Now& now, const std::vector<std::uint32_t>& surfaces, std::size_t count, bool ends, double& spacing, std::int32_t copy) const {
  std::vector<Spot> out;
  std::vector<double> areas, sizes;
  std::vector<std::vector<std::uint32_t>> rows;  // of each copied surface, those that are there
  double total = 0;
  for (const std::uint32_t k : surfaces) {
    const auto body = solid(k, *now.scene);
    const std::int32_t over = e_.nodes[things_[k].node].copied;
    double area = 0, by = grown(now.scene->nodes[over >= 0 ? std::size_t(over) : things_[k].node].world);
    rows.emplace_back();
    if (over < 0) area = by * by;
    else if (now.copies[k])
      for (std::uint32_t r = 0; r < now.copies[k]->at.size(); ++r)
        if (const double g = grown(now.copies[k]->at[r]); std::isfinite(g) && (copy < 0 || std::uint32_t(copy) == r)) area += g * g * by * by, rows.back().push_back(r);
    total += areas.emplace_back(area * body->area());
  }
  for (std::size_t i = 0; i < surfaces.size(); ++i) {
    const std::uint32_t k = surfaces[i], node = things_[k].node;
    const bool copied = e_.nodes[node].copied >= 0;
    if (copied && rows[i].empty()) continue;
    const auto body = solid(k, *now.scene);
    const std::size_t n = total > 0 ? std::size_t(std::ceil(double(count) * areas[i] / total)) : 0;
    const auto take = [&](const Vec3& p, std::size_t at) {
      Spot s{node, p, 0};
      if (copied) s.copied = std::int32_t(k), s.row = rows[i][at];
      out.push_back(s);
    };
    // One of a sequence that goes evenly over the rows however far it is taken.
    std::size_t c = 0;
    for (const Vec3& p : body->strewn(n)) take(p, copied ? std::size_t(std::fmod(.6180339887498949 * double(++c), 1.) * double(rows[i].size())) : 0);
    if (!ends) continue;
    const std::vector<Vec3>& farthest = body->farthest();
    for (const Vec3& p : farthest)
      if (!copied) take(p, 0);
    if (copied)  // of the copies that lie farthest that way
      for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
          for (int z = -1; z <= 1; ++z) {
            std::size_t best = 0;
            double most = -std::numeric_limits<double>::infinity();
            for (std::size_t r = 0; r < rows[i].size(); ++r) {
              const names::Crowd::Ball& b = now.copies[k]->crowd.balls()[rows[i][r]];
              if (const double d = x * b.at[0] + y * b.at[1] + z * b.at[2] + b.radius; d > most) most = d, best = r;
            }
            for (const Vec3& p : farthest) take(p, best);
          }
  }
  spacing = std::sqrt(total / double(std::max<std::size_t>(count, 1)));
  return out;
}

Spot Seeing::of_copy(const Now& now, std::uint32_t surface, std::uint32_t row, const Vec3& at) const {
  Spot s{things_[surface].node, {kNowhere, kNowhere, kNowhere}, 0, std::int32_t(surface), row, true};
  if (const auto& copies = now.copies[surface]; copies && row < copies->inside.size())
    s.at = through(copies->inside[row], through(inverse(now.scene->nodes[std::size_t(e_.nodes[s.node].copied)].world), at));
  return s;
}

std::vector<Spot> Seeing::on_faces(const Now& now, const std::vector<std::uint32_t>& surfaces, std::size_t count) const {
  std::vector<Spot> out;
  std::vector<const Barrier*> cut;
  for (const Barrier& b : now.walls)
    if (!b.bounds.empty() && std::ranges::find(surfaces, b.surface) != surfaces.end()) cut.push_back(&b);
  for (const Barrier* b : cut) {
    // Ways through the body from one place on its skin to another: where they come into a cutter or out of it is a face.
    const std::uint32_t node = things_[b->surface].node;
    const std::size_t want = count / cut.size() + 1, until = out.size() + want, ways = 40 * want;
    std::vector<Vec3> skin;
    for (const auto& [body, inside] : b->bounds) {
      const Mat4 out_of = inverse(inside);
      for (const Vec3& p : body->strewn(ways)) skin.push_back(through(out_of, p));
    }
    for (std::size_t w = 0; w < ways && !skin.empty() && out.size() < until; ++w) {
      const Vec3 &p = skin[w * 7919 % skin.size()], &q = skin[(w * 104729 + skin.size() / 2) % skin.size()];
      const Spans gone = taken_of(b->cuts, p, q);
      for (std::size_t i = 0; i < gone.size(); ++i)
        for (const double t : {gone[i].first, gone[i].second})
          if (t > 0 && t < 1 && !lies_in(gone, t, i) && has_face(*b, gone[i].cutter, between(p, q, t)))
            out.push_back({node, through(b->inside, between(p, q, t)), 0, -1, 0, true});
    }
  }
  return out;
}

}  // namespace palladion::eval
