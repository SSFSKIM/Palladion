#include "bakes.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <functional>
#include <map>
#include <numeric>
#include <optional>
#include <numbers>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>

#include "palladion/eval/bakes.h"
#include "palladion/eval/time.h"
#include "palladion/ir/field_block.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/cloth.h"
#include "palladion/sim/gas.h"
#include "palladion/sim/liquid.h"
#include "palladion/sim/stiff.h"
#include "palladion/sim/afloat.h"
#include "palladion/sim/together.h"
#include "palladion/daemon/jobs/points_text.h"
#include "pieces.h"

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
int line_of(const S::Composition& c, std::uint32_t i) { return c.nodes()->Get(i)->provenance() ? int(c.nodes()->Get(i)->provenance()->line()) : 0; }
bool worked_out(const S::Composition& c, std::uint32_t node) {  // by a run
  return std::ranges::any_of(*c.nodes(), [&](const S::Node* n) {
    const S::Bake* b = n->kind_as_Bake();
    return b && b->gives() && std::ranges::find(*b->gives(), node) != b->gives()->end();
  });
}

/// The node by whose own time this one goes: itself or one above it; -1: by the scene's.
std::int64_t own_clock(const S::Composition& c, std::uint32_t node) {
  std::int64_t a = node;
  while (a >= 0 && !c.nodes()->Get(std::uint32_t(a))->own_time() && !c.nodes()->Get(std::uint32_t(a))->shown_frame()) a = c.nodes()->Get(std::uint32_t(a))->parent();
  return a;
}
/// In whose time a run goes: of what it gives, and of stiff things, whose rows lie anywhere, theirs.
std::uint32_t as_of(const S::Bake& b) { return b.solver_as_StiffSolver() ? b.solver_as_StiffSolver()->things()->Get(0)->within() : b.gives()->Get(0); }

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
double held(double v, double grain) { return std::nearbyint(v / grain) * grain + 0.; }  // one zero, not two
constexpr double kPlace = 1. / (1 << 24), kRate = 1. / (1 << 16);
constexpr double kFollows = 8;  // a second: how a garment is held back while its figure comes from its rest

// What a run asks of the scene at one instant.
struct Seen {
  std::vector<Mat4> world;                    // of each node asked for, in metres
  std::vector<std::array<double, 4>> values;  // of each property asked for
  std::vector<double> there;                  // of each wind: 0 hidden, 1 there, and between them as it fades
  std::vector<char> shown;                    // of each vent, whether it is there, however faint
  std::vector<std::vector<double>> formulas;  // of each surface asked for, that a formula or a rig gives, what its points hang on
  std::vector<ir::Hash> copies;               // of each surface asked for that is copied, what decides where its copies are
};
class Times {
 public:
  Times(const eval::SceneEvaluator& e, std::vector<std::uint32_t> nodes, std::vector<std::pair<std::uint32_t, S::PropertyId>> values, std::vector<std::uint32_t> there,
        std::vector<std::uint32_t> shown, std::vector<std::uint32_t> formulas, const S::Bake& run, std::function<std::pair<std::int64_t, double>(std::int64_t)> told = [](std::int64_t t) { return std::pair{t, 1.}; })
      : told_(std::move(told)), e_(e), as_(as_of(run)), metres_(run.metres()), nodes_(std::move(nodes)), values_(std::move(values)), there_(std::move(there)), shown_(std::move(shown)), formulas_(std::move(formulas)), rests_(run.from_rest()) {}
  /// And of these, that are copied, where the copies are.
  void copied(std::vector<std::uint32_t> of) {
    for (const auto n : of)
      if (e_.places_on_card(*e_.copied_by(n))) not_yet("touches copies placed by a shader's field; their places are the card's alone");
    copied_ = std::move(of);
  }
  void want(std::int64_t t) { at_.try_emplace(t); }
  void look() {  // at the moments that were asked for since the last time
    std::vector<std::pair<const std::int64_t, Seen>*> all;
    for (auto& entry : at_)
      if (entry.second.world.empty() && entry.second.values.empty()) all.push_back(&entry);
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
      for (std::size_t i; (i = next.fetch_add(1)) < all.size();) {
        const auto [when, told] = told_(all[i]->first);
        const eval::EvaluatedScene s = e_.evaluate_as(as_, when, told);  // in the time of the layer it lies in: one that goes slowly moves slowly
        for (const std::uint32_t n : nodes_) {
          Mat4& m = all[i]->second.world.emplace_back(s.nodes[n].world);
          if (metres_ != 1)
            for (std::size_t k = 0; k < 15; ++k) m[k] *= k % 4 == 3 ? 1 : metres_;
        }
        for (const auto& [n, p] : values_) all[i]->second.values.push_back(s.nodes[n][p]);
        for (const std::uint32_t n : there_) all[i]->second.there.push_back(s.nodes[n].visible ? std::clamp(s.nodes[n].opacity, 0., 1.) : 0);
        for (const std::uint32_t n : shown_) all[i]->second.shown.push_back(s.nodes[n].visible);
        for (const std::uint32_t n : copied_) all[i]->second.copies.push_back(e_.copies_key(n, s));
        for (const std::uint32_t n : formulas_) {
          all[i]->second.formulas.push_back(e_.surface_points_inputs(n, s));
          if (const std::vector<float> bent = e_.skin_inputs(n, s); !bent.empty()) all[i]->second.formulas.back().assign(bent.begin(), bent.end());
        }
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
  /// Of node `i` of those asked for, whether until `last` it is ever elsewhere than at `first`: also where it is back at each end of a step.
  bool goes(std::size_t i, std::int64_t first, std::int64_t last) const {
    if (!rests_ && e_.stands_still(nodes_[i])) return false;  // what goes with a figure's bones comes from its rest with it
    const auto from = at_.find(first);
    return std::any_of(from, at_.upper_bound(last), [&](const auto& m) { return !alike(m.second.world[i], from->second.world[i]); });
  }

 private:
  const std::function<std::pair<std::int64_t, double>(std::int64_t)> told_;  // when to look for a moment, and how far figures then are from their rest to what the scene says (Setup)
  const eval::SceneEvaluator& e_;
  const std::uint32_t as_;
  const double metres_;
  const std::vector<std::uint32_t> nodes_;
  const std::vector<std::pair<std::uint32_t, S::PropertyId>> values_;
  const std::vector<std::uint32_t> there_, shown_, formulas_;
  std::vector<std::uint32_t> copied_;
  const bool rests_;
  std::map<std::int64_t, Seen> at_;
};

// How much of some things has come by since the scene began, added up frame by frame whatever a run's own steps are.
using Four = std::array<double, 4>;
class Sums {
 public:
  /// The scene's frames from its beginning, or from `from` if that is before it, until `to`.
  static std::vector<std::int64_t> frames(const eval::FrameGrid& grid, std::int64_t from, std::int64_t to) {
    std::vector<std::int64_t> out{0};
    for (std::int64_t k = 1; grid.frame_start(k - 1) < to; ++k) out.push_back(grid.frame_start(k));
    for (std::int64_t k = -1; grid.frame_start(k + 1) > from; --k) out.insert(out.begin(), grid.frame_start(k));
    return out;
  }
  /// `rate`: what comes by in a second at a time.
  Sums(const std::vector<std::int64_t>& frames, std::function<Four(std::int64_t)> rate) : rate_(std::move(rate)) {
    const auto zero = std::size_t(std::ranges::lower_bound(frames, std::int64_t(0)) - frames.begin());
    at_[0] = {};
    for (std::size_t k = zero + 1; k < frames.size(); ++k) at_[frames[k]] = on(at_[frames[k - 1]], frames[k - 1], frames[k]);
    for (std::size_t k = zero; k-- > 0;) at_[frames[k]] = on(at_[frames[k + 1]], frames[k + 1], frames[k]);
  }
  Four at(std::int64_t t) const {
    auto from = at_.upper_bound(t);
    --from;  // the first frame lies at or before the first moment
    return from->first == t ? from->second : on(from->second, from->first, t);
  }

 private:
  Four on(Four a, std::int64_t t0, std::int64_t t1) const {
    const double h = eval::FrameGrid::seconds(t1 - t0) / 2;
    const Four v0 = rate_(t0), v1 = rate_(t1);
    for (std::size_t k = 0; k < 4; ++k) a[k] += (v0[k] + v1[k]) * h;
    return a;
  }
  std::function<Four(std::int64_t)> rate_;
  std::map<std::int64_t, Four> at_;
};

std::array<float, 3> three(const V3& v, double grain) { return {float(held(v[0], grain)), float(held(v[1], grain)), float(held(v[2], grain))}; }

/// The winds of a run, as the scene has them: of what is asked, the first are their velocities and gusts, one after another, and
/// whether they are there. One that is hidden doesn't blow, and one that fades freshens or dies down.
class Winds {
 public:
  Winds(const S::Composition& comp, const Times& see, const std::vector<std::uint32_t>& winds, const std::vector<std::int64_t>& frames) : comp_(comp), see_(see), winds_(winds) {
    for (std::size_t w = 0; w < winds.size(); ++w)
      gone_.emplace_back(frames, [this, w](std::int64_t t) {
        const V3 v = speed(w, t);
        return Four{v[0], v[1], v[2], length(v) * gust(w, t)};
      });
  }
  std::size_t size() const { return winds_.size(); }
  /// Over a step, seen from a space that stands at p0 and at p1 (its axes the scene's).
  template <class Gust>
  Gust over(std::size_t w, std::int64_t t0, std::int64_t t1, const V3& p0, const V3& p1) const {
    Gust s;
    s.v0 = three(speed(w, t0), kRate), s.v1 = three(speed(w, t1), kRate);
    s.gust0 = float(gust(w, t0)), s.gust1 = float(gust(w, t1));
    if (s.gust0 > 0 || s.gust1 > 0) {  // an even air is the same wherever it comes from
      const Four a0 = gone_[w].at(t0), a1 = gone_[w].at(t1);
      s.way0 = three(less({a0[0], a0[1], a0[2]}, p0), kRate), s.way1 = three(less({a1[0], a1[1], a1[2]}, p1), kRate);
      s.stir0 = float(held(a0[3], kRate)), s.stir1 = float(held(a1[3], kRate));
    }
    s.size = float(comp_.nodes()->Get(winds_[w])->kind_as_Wind()->lumps());
    return s;
  }

 private:
  V3 speed(std::size_t w, std::int64_t t) const { const auto& v = see_[t].values[2 * w]; return times(V3{v[0], v[1], v[2]}, see_[t].there[w]); }
  double gust(std::size_t w, std::int64_t t) const { return std::max(0., see_[t].values[2 * w + 1][0]); }
  const S::Composition& comp_;
  const Times& see_;
  const std::vector<std::uint32_t> winds_;
  std::vector<Sums> gone_;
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
  const ir::Blobs& blobs;
  const S::Bake& bake;
  std::uint32_t node;  // the run's
  std::int64_t moment(std::uint32_t n) const { return bake.begin() + (std::int64_t(n) - bake.settle()) * bake.step(); }
  std::uint32_t last() const { return bake.settle() + bake.steps(); }
  /// When the scene is looked at for a moment of the run: one that brings figures from their rest asks for nothing before it begins.
  std::int64_t seen(std::int64_t t) const { return bake.from_rest() ? std::max(t, bake.begin()) : t; }
  /// How far the figures are from their rest to what they are told: they come to it with time left for the cloth to follow.
  double told(std::int64_t t) const {
    if (!bake.from_rest() || bake.settle() == 0) return 1;
    const double x = std::clamp(double(t - moment(0)) / (.6 * double(moment(bake.settle()) - moment(0))), 0., 1.);
    return x * x * (3 - 2 * x);
  }
};

std::array<float, 12> rows(const Mat4& m, double grain) {
  std::array<float, 12> out;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c) out[std::size_t(4 * r + c)] = float(held(m[std::size_t(4 * c + r)], grain));
  return out;
}

/// The skin of something in the way, in its own units: its triangles, and where its points are at some moments, the run's first
/// before the others.
/// Whether its faces close a space but for slits as thin as a rounding, as a break may have where many meet.
bool shut(const sim::ClothBody& b) {
  V3 open{};
  double skin = 0;
  for (const auto& f : b.faces) {
    std::array<V3, 3> p{};
    for (std::size_t j = 0; j < 3; ++j) p[j] = {b.points[f[j]][0], b.points[f[j]][1], b.points[f[j]][2]};
    for (std::size_t a = 0; a < 3; ++a) p[1][a] -= p[0][a], p[2][a] -= p[0][a];
    const V3 n{p[1][1] * p[2][2] - p[1][2] * p[2][1], p[1][2] * p[2][0] - p[1][0] * p[2][2], p[1][0] * p[2][1] - p[1][1] * p[2][0]};
    for (std::size_t a = 0; a < 3; ++a) open[a] += n[a];
    skin += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  }
  return std::sqrt(open[0] * open[0] + open[1] * open[1] + open[2] * open[2]) < 1e-3 * skin;
}

struct Skin {
  std::vector<std::array<std::uint32_t, 3>> faces;
  std::vector<std::vector<V3>> at;
  double fine = 1e-6;  // of its size: what lies nearer is at one place
};

/// It as something in the way: where it is at the first moment, by `to`, in metres. Points that lie at one place whenever it is
/// looked at (a corner, a seam of its images) are one. `picks`: of each of the body's points, which of the skin's it is.
sim::ClothBody body_of(const std::string& called, const Skin& s, const std::array<float, 12>& to, bool bends, std::vector<std::uint32_t>& picks) {
  const std::size_t count = s.at[0].size();
  std::vector<std::vector<V3>> at(s.at.size(), std::vector<V3>(count));
  double wide = 0;
  V3 first_low{};
  for (std::size_t m = 0; m < at.size(); ++m) {
    V3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
    for (std::size_t v = 0; v < count; ++v)
      for (std::size_t k = 0; k < 3; ++k) {
        const V3& p = s.at[m][v];
        at[m][v][k] = to[4 * k] * p[0] + to[4 * k + 1] * p[1] + to[4 * k + 2] * p[2] + to[4 * k + 3];
        if (!std::isfinite(at[m][v][k])) refuse("touches " + called + ", which has a point that is nowhere");
        low[k] = std::min(low[k], at[m][v][k]), high[k] = std::max(high[k], at[m][v][k]);
      }
    if (m == 0) first_low = low;
    wide = std::max({wide, high[0] - low[0], high[1] - low[1], high[2] - low[2]});
  }
  if (s.faces.empty()) refuse("touches " + called + ", which has no faces");
  if (!(wide > 0)) refuse("touches " + called + ", which has no size when it begins");
  const double near = s.fine * wide, cell = 8 * near;
  sim::ClothBody out;
  out.bends = bends;
  std::vector<std::uint32_t> point(count);
  std::map<std::array<std::int64_t, 3>, std::vector<std::uint32_t>> there;
  for (std::uint32_t v = 0; v < count; ++v) {
    const auto of = [&](std::size_t k, double off) { return std::int64_t(std::floor((at[0][v][k] - first_low[k] + off) / cell)); };
    std::uint32_t found = kNone;
    for (std::int64_t x = of(0, -near); x <= of(0, near); ++x)
      for (std::int64_t y = of(1, -near); y <= of(1, near); ++y)
        for (std::int64_t z = of(2, -near); z <= of(2, near); ++z)
          if (const auto it = there.find({x, y, z}); it != there.end())
            for (const std::uint32_t p : it->second)
              if (std::ranges::all_of(at, [&](const std::vector<V3>& a) { return length(less(a[picks[p]], a[v])) <= near; })) found = std::min(found, p);
    if (found == kNone) {
      found = std::uint32_t(picks.size());
      picks.push_back(v), there[{of(0, 0), of(1, 0), of(2, 0)}].push_back(found);
      out.points.push_back({float(held(at[0][v][0], kPlace)), float(held(at[0][v][1], kPlace)), float(held(at[0][v][2], kPlace))});
    }
    point[v] = found;
  }
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> sides;  // each, by how many more faces it is passed one way than the other
  std::vector<double> volume(at.size(), 0);
  for (const auto& corners : s.faces) {
    std::array<std::uint32_t, 3> f{};
    for (std::size_t j = 0; j < 3; ++j) {
      if (corners[j] >= count) refuse("touches " + called + ", a triangle of which names a vertex that there is not");
      f[j] = point[corners[j]];
    }
    if (f[0] == f[1] || f[1] == f[2] || f[2] == f[0]) continue;
    bool size = bends;
    for (std::size_t m = 0; m < at.size(); ++m) {
      const V3 &o = at[m][picks[f[0]]], a = less(at[m][picks[f[1]]], o), b = less(at[m][picks[f[2]]], o), n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}, q = less(o, first_low);
      size = size || length(n) > near * near;
      volume[m] += n[0] * q[0] + n[1] * q[1] + n[2] * q[2];
    }
    for (std::size_t j = 0; j < 3; ++j) {  // of one as thin as nothing too, or what it closes would have a rim there
      const std::uint32_t p = f[j], q = f[(j + 1) % 3];
      sides[{std::min(p, q), std::max(p, q)}] += p < q ? 1 : -1;
    }
    if (size) out.faces.push_back(f);
  }
  if (out.faces.empty()) refuse("touches " + called + ", which has no size when it begins");
  out.open = std::ranges::any_of(sides, [](const auto& side) { return side.second != 0; });
  if (!out.open && std::ranges::max(volume, {}, [](double v) { return std::abs(v); }) < 0)
    for (auto& f : out.faces) std::swap(f[1], f[2]);
  return out;
}

/// Whether something leaps from one place to another at an end of a step rather than going fast there: `end` is how far it would
/// come in a whole step as fast as it goes there, `other` the same at the other end, `whole` how far it does come. What leaps has no
/// speed.
bool leaps(double end, double whole, double other) { return end > 8 * (whole + other) + 1e-9; }

/// A surface whose points move by themselves, as a run reads it: a mesh whose points are given over time, a formula, or a skin that a
/// rig bends.
struct Bent {
  std::uint32_t node = 0, body = 0;      // which of the cloth's bodies it is, or behind them which of its pins hangs from it
  const S::SampledMesh* mesh = nullptr;  // null: a formula or a skin
  bool skin = false;
  std::size_t asked = 0;                 // among the values asked of the scene, or among the formulas
  std::array<float, 12> to{};
  std::vector<std::uint32_t> picks;      // its points that are asked for; of a pin's places, three for each and
  std::vector<float> shares;             // how much of each
  std::vector<std::uint8_t> about;       // what the names of its points all begin with
};
/// Its points at one moment, and what they need to go on with: of samples how fast they go by, of a formula a moment beside it.
struct Moment {
  std::uint32_t sample = 0;
  double share = 0, rate = 0;       // how far on the way to the next, and how many seconds of samples go by in one
  bool between = false;             // whether the next one counts
  std::int64_t at = 0, beside = 0;  // of a formula; the same: it stands
};
/// `see`: with what it hangs on, at `t` and beside it.
Moment moment_of(const Times& see, const Bent& k, std::int64_t t, std::int64_t beside, bool leaps) {
  Moment m;
  m.at = t, m.beside = leaps ? t : beside;
  if (!k.mesh) {
    if (see[t].formulas[k.asked] == see[beside].formulas[k.asked]) m.beside = t;
    return m;
  }
  const std::int64_t step = k.mesh->sample_step(), last = std::int64_t(k.mesh->samples()->size() - 1);
  const auto along = [&](std::int64_t at) {
    const double f = std::nearbyint(see[at].values[k.asked][0] * double(eval::kFlicksPerSecond));
    return !(f > 0) ? 0 : f / double(step) >= double(last) ? last * step : std::int64_t(f);
  };
  const std::int64_t here = along(t);
  m.sample = std::uint32_t(here / step), m.share = double(here % step) / double(step), m.between = m.share > 0;
  if (m.beside == t) return m;
  const std::int64_t there = along(beside);
  m.rate = held(double(there - here) / double(beside - t), kRate);
  // Points that are mixed go straight from sample to sample, so at one they have two speeds: that of the side where the step is.
  if (!m.between && there != here && k.mesh->between() == S::ShapeBetween::Mixed) {
    m.between = true;
    if (there < here) --m.sample, m.share = 1;
  }
  return m;
}
/// Its points in its own units, and what they change by a second.
void points_of(const Setup& u, const Bent& b, const Moment& m, std::vector<V3>& at, std::vector<V3>* speed) {
  if (!b.mesh) {
    const auto points = [&](std::int64_t t) {
      const eval::EvaluatedScene s = u.evaluator.evaluate_as(as_of(u.bake), u.seen(t), u.told(t));
      if (!b.skin) return u.evaluator.surface_points(b.node, s);
      const std::vector<float> at = u.evaluator.skin_points(b.node, u.evaluator.skin_inputs(b.node, s));
      return std::vector<double>(at.begin(), at.end());
    };
    const std::vector<double> here = points(m.at), there = speed && m.beside != m.at ? points(m.beside) : here;
    at.resize(here.size() / 3);
    if (speed) speed->assign(at.size(), V3{});
    const double over = 1 / (m.beside == m.at ? 1. : eval::FrameGrid::seconds(m.beside - m.at));
    for (std::size_t v = 0; v < at.size(); ++v)
      for (std::size_t k = 0; k < 3; ++k) {
        at[v][k] = here[3 * v + k];
        if (speed) (*speed)[v][k] = (there[3 * v + k] - here[3 * v + k]) * over;
      }
    return;
  }
  const S::ScenePackage& package = *u.container.package();
  const auto block = [&](std::uint32_t k) {
    ir::Hash id;
    std::ranges::copy(*package.blobs()->Get(b.mesh->samples()->Get(k)->points())->digest()->bytes(), id.bytes.begin());
    ir::Blobs::Held file;
    try {
      file = u.blobs.open(id);  // whole, for what is made of it is kept under its name
    } catch (const std::runtime_error& e) {
      throw Refused(ir::code("LOCK_BLOB_MISSING"), "touches " + called(u.comp, b.node) + ", whose points can't be read: " + e.what());
    }
    std::string why;
    const auto head = ir::shape_head(file.bytes, file.bytes.size(), why);
    if (!head) refuse("touches " + called(u.comp, b.node) + ", a sample of which " + why);
    return std::pair{std::move(file), *head};
  };
  const auto [file0, head0] = block(m.sample);
  const bool between = m.between;
  const auto [file1, head1] = block(m.sample + between);
  if (head0.points != head1.points || head0.points <= (b.picks.empty() ? 0 : std::ranges::max(b.picks))) refuse("touches " + called(u.comp, b.node) + ", the samples of which have not as many points as each other");
  at.resize(head0.points);
  if (speed) speed->assign(at.size(), V3{});
  const bool carried = b.mesh->between() == S::ShapeBetween::Carried;
  const double h = eval::FrameGrid::seconds(b.mesh->sample_step()), w = m.share, w2 = w * w, w3 = w2 * w;
  for (std::uint32_t v = 0; v < head0.points; ++v) {  // shapes.slang's way between two samples, and its slope
    const ir::ShapePoint p = ir::shape_point(head0, file0.bytes.data(), v), q = between ? ir::shape_point(head1, file1.bytes.data(), v) : p;
    for (std::size_t k = 0; k < 3; ++k) {
      const double a = p.place[k], d = double(q.place[k]) - a, v0 = p.speed[k], v1 = q.speed[k];
      double x = a + d * w, fast = d / h;
      if (!between && carried) x = a, fast = v0;
      else if (carried) x = a + d * (3 * w2 - 2 * w3) + h * (v0 * (w3 - 2 * w2 + w) + v1 * (w3 - w2)), fast = d * 6 * (w - w2) / h + v0 * (3 * w2 - 4 * w + 1) + v1 * (3 * w2 - 2 * w);
      at[v][k] = x;
      if (speed) (*speed)[v][k] = fast * m.rate;
    }
  }
}
/// Those that a run asks for, in metres where it began. No speeds: none.
sim::ClothPoints picked(const Bent& k, const std::vector<V3>& at, const std::vector<V3>& speed) {
  sim::ClothPoints out;
  const std::size_t wide = k.shares.empty() ? 1 : 3;
  for (std::size_t i = 0; i < k.picks.size() / wide; ++i) {
    V3 x{}, fast{};
    for (std::size_t j = 0; j < wide; ++j) {
      const std::uint32_t v = k.picks[wide * i + j];
      const double share = wide == 1 ? 1 : double(k.shares[3 * i + j]);
      x = wide == 1 ? at[v] : plus(x, times(at[v], share));
      if (!speed.empty()) fast = wide == 1 ? speed[v] : plus(fast, times(speed[v], share));
    }
    auto &to = out.at.emplace_back(), &goes = out.speed.emplace_back();
    for (std::size_t r = 0; r < 3; ++r) {
      to[r] = float(k.to[4 * r] * x[0] + k.to[4 * r + 1] * x[1] + k.to[4 * r + 2] * x[2] + k.to[4 * r + 3]);
      goes[r] = float(k.to[4 * r] * fast[0] + k.to[4 * r + 1] * fast[1] + k.to[4 * r + 2] * fast[2]);
    }
  }
  return out;
}
/// What a run reads of a form is what is drawn of it: a group's bending is in the points of a formula's surface alone yet.
void not_bent(const S::Composition& comp, std::uint32_t node) {
  const S::Surface& s = *comp.nodes()->Get(node)->kind_as_Surface();
  if (s.bend() && !s.source_as_ParametricSurface()) not_yet("meets " + called(comp, node) + ", which a bending of the group that holds it moves point by point, and only a formula's surface is met as it is bent");
}
/// Its triangles, and what its points are at the run's first moments (none yet).
Skin skin_of(const Setup& u, std::uint32_t node) {
  not_bent(u.comp, node);
  const S::Surface& s = *u.comp.nodes()->Get(node)->kind_as_Surface();
  Skin out;
  const auto faces = [&](const flatbuffers::Vector<std::uint32_t>* indices, const flatbuffers::Vector<std::uint32_t>* points) {
    const std::uint32_t corners = indices ? indices->size() : 0;
    for (std::uint32_t k = 0; k + 2 < corners; k += 3) {
      std::array<std::uint32_t, 3> f{};
      for (std::uint32_t j = 0; j < 3; ++j) {
        const std::uint32_t v = indices->Get(k + j);
        f[j] = !points || !points->size() ? v : v < points->size() ? points->Get(v) : kNone;
      }
      out.faces.push_back(f);
    }
  };
  if (const S::MeshResource* m = s.source_as_MeshResource()) {
    const S::MeshData& mesh = *resource<S::MeshData>(u.container, m->data());
    faces(mesh.indices(), nullptr);
    std::vector<V3>& at = out.at.emplace_back(mesh.positions() ? mesh.positions()->size() / 3 : 0);
    for (std::uint32_t v = 0; v < at.size(); ++v)
      for (std::uint32_t k = 0; k < 3; ++k) at[v][k] = mesh.positions()->Get(3 * v + k);
  } else if (const S::SampledMesh* m = s.source_as_SampledMesh()) {
    if (!m->mesh()) not_yet("meets " + called(u.comp, node) + ", which has other faces at each moment, and that is not done yet; a mesh of one shape that is moved is met, P.Mesh(points, faces)");
    const S::ShapeMesh& mesh = *resource<S::ShapeMesh>(u.container, m->mesh());
    faces(mesh.indices(), mesh.vertices());
    out.fine = 3e-5;  // as finely as the samples say it
  } else if (s.source_as_SkinnedMesh()) {
    const auto bytes = u.evaluator.resource(u.evaluator.evaluate(u.moment(0)).nodes[node].geometry.resource);
    if (!bytes) refuse("touches " + called(u.comp, node) + ", whose mesh there is not");
    const S::ShapeMesh& mesh = *flatbuffers::GetRoot<S::ShapeMesh>(bytes->data());
    faces(mesh.indices(), mesh.vertices());
    out.fine = 1e-5;
  } else if (const S::ParametricSurface* p = s.source_as_ParametricSurface()) {
    const std::uint32_t across = p->u_samples();
    for (std::uint32_t j = 0; j + 1 < p->v_samples(); ++j)
      for (std::uint32_t i = 0; i + 1 < across; ++i) {
        const std::uint32_t a = j * across + i;
        out.faces.push_back({a, a + 1, a + across + 1}), out.faces.push_back({a, a + across + 1, a + across});
      }
  }
  return out;
}

/// Of a surface that is copied, all its copies as one skin in its own space, as they are at the run's first moment `t`. They have to stay.
Skin with_copies(const Setup& u, std::uint32_t node, Skin skin, std::int64_t t) {
  if (u.evaluator.places_on_card(*u.evaluator.copied_by(node))) not_yet("meets the copies of " + called(u.comp, node) + ", placed by a shader's field; their places are the card's alone");
  const eval::EvaluatedScene s = u.evaluator.evaluate_as(as_of(u.bake), u.seen(t), u.told(t));
  const auto still = u.evaluator.copies_key(node, s);
  for (std::uint32_t n = 1; n <= u.last(); ++n)
    if (u.evaluator.copies_key(node, u.evaluator.evaluate_as(as_of(u.bake), u.seen(u.moment(n)), u.told(u.moment(n)))) != still)
      not_yet("meets the copies of " + called(u.comp, node) + ", which go their own ways at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s, and that is worked out for loose things alone; copies that stand, or that are moved all as one, are met");
  Mat4 from{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::int64_t a = node; a != std::int64_t(*u.evaluator.copied_by(node)); a = u.comp.nodes()->Get(std::uint32_t(a))->parent()) from = times(s.nodes[std::size_t(a)].local, from);
  const auto turned = back(from);
  if (!turned) refuse("touches " + called(u.comp, node) + ", which has no size when it begins");
  const std::vector<std::array<std::uint32_t, 3>> faces = std::move(skin.faces);
  const std::vector<std::vector<V3>> all = std::move(skin.at);
  skin.faces.clear(), skin.at.assign(all.size(), {});
  for (const eval::SceneEvaluator::Copy& c : u.evaluator.copies_of(node, s)) {
    const Mat4 m = times(*turned, c.at);
    const std::uint32_t first = std::uint32_t(skin.at[0].size());
    const bool mirrored = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]) < 0;  // its faces are turned back, or it would be inside out
    for (const auto& f : faces) skin.faces.push_back({first + f[0], first + f[mirrored ? 2 : 1], first + f[mirrored ? 1 : 2]});
    for (std::size_t k = 0; k < all.size(); ++k)
      for (const V3& p : all[k]) skin.at[k].push_back({m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13], m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]});
  }
  return skin;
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

/// work(i) for each i below `count`, several at once. What the first of them throws is thrown.
void side_by_side(std::size_t count, const std::function<void(std::size_t)>& work) {
  std::atomic<std::size_t> next{0};
  std::vector<std::exception_ptr> wrong(count);
  const auto hand = [&] {
    for (std::size_t i; (i = next.fetch_add(1)) < count;) {
      try { work(i); } catch (...) { wrong[i] = std::current_exception(); }
    }
  };
  std::vector<std::thread> hands;
  for (std::size_t n = std::min<std::size_t>({std::max(1u, std::thread::hardware_concurrency()), 16, count}); n > 1; --n) hands.emplace_back(hand);
  hand();
  for (std::thread& t : hands) t.join();
  for (const std::exception_ptr& e : wrong)
    if (e) std::rethrow_exception(e);
}
/// A surface whose points move by themselves, as the stiff pieces that it goes in (pieces.h), and where each is at every moment that was
/// looked at: `see`, whose node `world` it is. `least`: how large what lies on it is at least, metres, which says how well they have to fit.
struct InPieces {
  std::vector<Piece> all;
  std::map<std::int64_t, std::vector<Motion>> at;  // seen from where it is at the first moment
  double off = 0;
  std::int64_t where = 0;  // and when it is off by so much
};
InPieces in_pieces(const Setup& u, const Bent& k, const Times& see, std::size_t world, const Mat4& into, double least) {
  constexpr std::size_t kLooks = 24, kMostPieces = 256, kRow = 48;
  const std::string name = called(u.comp, k.node);
  std::vector<std::int64_t> when;
  for (const auto& [t, seen] : see.all()) when.push_back(t);
  std::vector<std::size_t> like(when.size());  // the first moment of those in a row at which nothing of it is otherwise
  const auto same = [&](std::int64_t a, std::int64_t b) {
    return see[a].world[world] == see[b].world[world] && (k.mesh ? see[a].values[k.asked] == see[b].values[k.asked] : see[a].formulas[k.asked] == see[b].formulas[k.asked]);
  };
  for (std::size_t i = 1; i < when.size(); ++i) like[i] = same(when[i], when[0]) ? 0 : same(when[i], when[i - 1]) ? like[i - 1] : i;
  const auto points = [&](std::int64_t t, const std::vector<std::uint32_t>& picks) {
    std::vector<V3> at;
    points_of(u, k, moment_of(see, k, t, t, false), at, nullptr);
    const Mat4 m = times(into, see[t].world[world]);
    std::vector<V3> out(picks.size());
    for (std::size_t v = 0; v < picks.size(); ++v) {
      const V3& p = at.at(picks[v]);
      for (std::size_t r = 0; r < 3; ++r) out[v][r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
      if (!std::isfinite(out[v][0] + out[v][1] + out[v][2])) refuse("touches " + name + ", a point of which is nowhere at " + std::to_string(eval::FrameGrid::seconds(t)) + " s");
    }
    return out;
  };
  std::set<std::size_t> looked{0};
  for (std::size_t i = 1; i <= kLooks; ++i) looked.insert(like[(when.size() - 1) * i / kLooks]);
  InPieces out;
  for (int round = 0;; ++round) {
    const std::vector<std::size_t> looks(looked.begin(), looked.end());
    Skin skin = skin_of(u, k.node);
    skin.at.assign(looks.size(), {});
    side_by_side(looks.size(), [&](std::size_t i) {
      points_of(u, k, moment_of(see, k, when[looks[i]], when[looks[i]], false), skin.at[i], nullptr);
    });
    // Its points that are one, and its faces that have a size, by how it is in its own space.
    std::vector<std::uint32_t> picks;
    const sim::ClothBody body = body_of(name, skin, rows(times(into, see[when[0]].world[world]), kPlace), true, picks);
    std::vector<std::vector<V3>> at(looks.size());
    side_by_side(looks.size(), [&](std::size_t i) { at[i] = points(when[looks[i]], picks); });
    double wide = 0;
    for (std::size_t a = 0; a < 3; ++a) {
      const auto [low, high] = std::ranges::minmax(at[0], {}, [&](const V3& p) { return p[a]; });
      wide = std::max(wide, high[a] - low[a]);
    }
    if (!(wide > kPlace)) refuse("touches " + name + ", which has no size when it begins, and what bends is stiff pieces of what it is then: let it have some from the first, or begin the run later");
    Pieces its = pieces_of(at, body.faces, std::clamp(.08 * least, 4e-4 * wide, 3e-3 * wide), kMostPieces);
    // Where each is at every moment: from what it is at the nearest one looked at on, a row of moments after another.
    std::vector<std::vector<Motion>> motions(when.size());
    std::vector<double> off(when.size(), 0);
    side_by_side((when.size() + kRow - 1) / kRow, [&](std::size_t row) {
      const std::size_t from = row * kRow;
      std::vector<Motion> near = its.motions[std::size_t(std::ranges::min_element(looks, {}, [&](std::size_t l) { return std::max(l, from) - std::min(l, from); }) - looks.begin())];
      for (std::size_t i = from; i < std::min(from + kRow, when.size()); ++i) {
        if (like[i] == 0) { motions[i].resize(its.all.size()); continue; }
        if (like[i] != i && like[i] >= from) { motions[i] = motions[like[i]]; continue; }
        const std::vector<V3> now = points(when[like[i]], picks);
        for (std::size_t p = 0; p < its.all.size(); ++p) {
          near[p] = motion_of(at[0], now, its.all[p].by, near[p]);
          for (const std::uint32_t v : its.all[p].of) off[i] = std::max(off[i], length(less(near[p](at[0][v]), now[v])));
        }
        motions[i] = near;
      }
    });
    const std::size_t worst = std::size_t(std::ranges::max_element(off) - off.begin());
    if (off[worst] > 3 * its.off && round < 3 && looked.insert(like[worst]).second) continue;  // something happened between two looks
    if (off[worst] > .06 * wide)
      not_yet("touches " + name + ", which is stretched or bent at " + std::to_string(eval::FrameGrid::seconds(when[worst])) + " s so much that " + std::to_string(kMostPieces) + " stiff pieces miss it by " + std::to_string(int(std::lround(1000 * off[worst]))) + " mm");
    out.all = std::move(its.all), out.off = off[worst], out.where = when[worst];
    for (std::size_t i = 0; i < when.size(); ++i) out.at[when[i]] = std::move(motions[i]);
    return out;
  }
}

/// Stiff bodies as a run has them (stiff_run), and which of them a surface is.
struct StiffRun {
  sim::Stiff run;
  std::function<sim::StiffGiven(std::uint32_t)> given;
  Pose space;                      // that they lie in, which stands
  std::vector<std::string> names;  // of each
  std::map<std::uint32_t, std::vector<std::uint32_t>> of;
  std::map<std::uint32_t, std::uint32_t> thing;  // and which each of the things that are no copies is, by the node that goes with its row
  std::set<std::uint32_t> copies;  // the Copies of those that are
};
/// And a cloth: by itself, or `beside` those, in whose space it then is.
struct ClothRun {
  sim::Cloth cloth;
  std::function<sim::ClothGiven(std::uint32_t)> given;
  std::function<sim::ClothPoints(std::uint32_t, const ir::Hash&)> points;
  std::vector<char> meets;         // of each of those, whether it meets it
};

/// A stiff body as a closed skin where it begins, for whoever asks what lies inside: what is told by its numbers is a box, or a ball or a can of a few faces.
sim::ClothBody solid(const sim::Stiff& run, std::uint32_t body) {
  using Kind = sim::StiffShape::Kind;
  const sim::StiffBody& b = run.bodies[body];
  const sim::StiffShape& s = run.shapes[b.shape];
  sim::ClothBody out{.points = s.points, .faces = s.faces, .open = s.open};
  const auto [x, y, z] = s.size;
  if (s.kind == Kind::Box) {
    for (int k = 0; k < 8; ++k) out.points.push_back({k & 1 ? x : -x, k & 2 ? y : -y, k & 4 ? z : -z});
    out.faces = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
  } else if (s.kind != Kind::Mesh) {
    constexpr std::uint32_t kRound = 24;
    const bool round_ends = s.kind != Kind::Can;  // a ball, or a rod, whose halves lie y to both sides
    const std::uint32_t rings = round_ends ? 12 : 2;
    for (std::uint32_t r = 0; r < rings; ++r)
      for (std::uint32_t k = 0; k < kRound; ++k) {
        const double up = 3.14159265358979 * (r + 1) / (rings + 1), round = 6.28318530717959 * k / kRound, wide = round_ends ? x * std::sin(up) : x, side = 2 * r < rings ? -y : y;
        out.points.push_back({float(wide * std::cos(round)), float(wide * std::sin(round)), float(side - (round_ends ? x * std::cos(up) : 0))});
      }
    const float end = round_ends ? x + y : y;
    out.points.push_back({0, 0, -end}), out.points.push_back({0, 0, end});
    for (std::uint32_t k = 0; k < kRound; ++k) {
      const std::uint32_t l = (k + 1) % kRound, top = kRound * (rings - 1);
      out.faces.push_back({kRound * rings, l, k}), out.faces.push_back({kRound * rings + 1, top + k, top + l});
      for (std::uint32_t r = 0; r + 1 < rings; ++r) out.faces.push_back({kRound * r + k, kRound * r + l, kRound * (r + 1) + l}), out.faces.push_back({kRound * r + k, kRound * (r + 1) + l, kRound * (r + 1) + k});
    }
  }
  const auto& q = b.start.turn;
  for (auto& p : out.points) {
    const V3 v{p[0] * b.size, p[1] * b.size, p[2] * b.size}, t{2 * (q[2] * v[2] - q[3] * v[1]), 2 * (q[3] * v[0] - q[1] * v[2]), 2 * (q[1] * v[1] - q[2] * v[0])};
    const V3 c{q[2] * t[2] - q[3] * t[1], q[3] * t[0] - q[1] * t[2], q[1] * t[1] - q[2] * t[0]};
    for (std::size_t k = 0; k < 3; ++k) p[k] = float(v[k] + q[0] * t[k] + c[k] + b.start.place[k]);
  }
  return out;
}

ClothRun cloth_run(const Setup& u, const S::ClothSolver& solver, const StiffRun* beside) {
  const S::Bake& b = u.bake;
  if (solver.parts()->size() != 1) not_yet("works out several cloths that touch each other, which is not done yet; give each a run of its own");
  if (b.moments() != 1) not_yet("reads the scene at more than the ends of its steps, which is not done yet");
  const S::ClothPart& part = *solver.parts()->Get(0);
  const S::SampledMesh& drawn = *u.comp.nodes()->Get(b.gives()->Get(0))->kind_as_Surface()->source_as_SampledMesh();
  const S::ShapeMesh& mesh = *resource<S::ShapeMesh>(u.container, drawn.mesh());

  ClothRun out;
  sim::Cloth& cloth = out.cloth;
  if (beside) out.meets.assign(beside->run.bodies.size(), 0);
  // Its triangles are the mesh's that is drawn, or its own.
  const auto* own = part.faces() ? resource<S::RowList>(u.container, part.faces())->rows() : nullptr;
  const auto* laid = part.faces() ? resource<S::ColumnData>(u.container, part.start())->singles() : nullptr;
  if (part.faces() && (!own || !own->size() || own->size() % 3 || !laid || laid->size() % 3)) refuse("is of triangles or points that are not three numbers each");
  const std::uint32_t points = own ? laid->size() / 3 : mesh.points(), corners = own ? own->size() : mesh.indices() ? mesh.indices()->size() : 0;
  const std::uint32_t vertices = own ? points : mesh.vertices() && mesh.vertices()->size() ? mesh.vertices()->size() : points;
  const std::span<const float> pattern = singles(u.container, part.pattern(), std::size_t(2) * (part.of_corners() ? corners : vertices), "the pattern");
  const std::span<const float> start = singles(u.container, part.start(), std::size_t(3) * points, "the start");
  cloth.mesh.points = points;
  cloth.mesh.start.resize(points);
  std::memcpy(cloth.mesh.start.data(), start.data(), start.size_bytes());
  for (std::uint32_t k = 0; k + 2 < corners; k += 3) {
    std::array<std::uint32_t, 3> face{};
    for (std::uint32_t j = 0; j < 3; ++j) {
      const std::uint32_t v = own ? own->Get(k + j) : mesh.indices()->Get(k + j);
      if (v >= vertices) refuse("is of a mesh with a triangle that names a vertex there is not");
      face[j] = own || (vertices == points && (!mesh.vertices() || !mesh.vertices()->size())) ? v : mesh.vertices()->Get(v);
      const std::size_t flat = part.of_corners() ? k + j : v;
      cloth.mesh.pattern.push_back({pattern[2 * flat], pattern[2 * flat + 1]});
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
  if (own) {
    const auto* among = resource<S::RowList>(u.container, part.among())->rows();
    const std::span<const float> shares = singles(u.container, part.shares(), std::size_t(3) * mesh.points(), "the places of what is drawn");
    if (!among || among->size() != 3 * mesh.points()) refuse("has something drawn of it whose points don't lie among three of its own each");
    cloth.worn.among.resize(mesh.points()), cloth.worn.shares.resize(mesh.points());
    for (std::uint32_t v = 0; v < mesh.points(); ++v)
      for (std::uint32_t k = 0; k < 3; ++k) cloth.worn.among[v][k] = among->Get(3 * v + k), cloth.worn.shares[v][k] = shares[3 * v + k];
  }
  const S::Fabric& f = *part.fabric();
  cloth.fabric = {f.weight(), f.stretch_warp(), f.stretch_weft(), f.shear(), f.bend_warp(), f.bend_weft(), f.friction(), f.loss()};
  cloth.step = eval::FrameGrid::seconds(b.step()), cloth.steps = b.steps(), cloth.settle = b.settle(), cloth.calm = solver.calm();

  // What it reads. Node 0 is the space, where it has one; then for each pin what it goes along with.
  std::vector<std::uint32_t> nodes, winds, pins, bodies, formulas;
  std::vector<std::pair<std::uint32_t, S::PropertyId>> values;
  const std::int32_t space = b.space() == kNone ? -1 : 0;
  if (space == 0) nodes.push_back(b.space());
  std::vector<std::int32_t> with;  // of each pin, and then of each body, among `nodes`: -1 the space itself
  std::vector<Bent> bent, leads;   // the bodies that move by themselves, and what pins hang from
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakeWind* w = r.what_as_BakeWind()) {
      winds.push_back(w->node());
      continue;
    }
    if (const S::BakeBody* q = r.what_as_BakeBody()) {
      if (!beside || !beside->of.count(q->node())) bodies.push_back(q->node());
      else
        for (const std::uint32_t i : beside->of.at(q->node())) out.meets[i] = 1;
      continue;
    }
    const S::BakePin& p = *r.what_as_BakePin();
    sim::ClothPin pin;
    const auto* rows = resource<S::RowList>(u.container, p.points())->rows();
    for (const std::uint32_t v : rows ? std::vector<std::uint32_t>(rows->begin(), rows->end()) : std::vector<std::uint32_t>{}) {
      if (v >= points) refuse("has a pin that holds point " + std::to_string(v) + " of " + std::to_string(points));
      pin.points.push_back(v), pin.at.push_back(cloth.mesh.start[v]);
    }
    for (std::int64_t a = beside && p.with() != kNone ? std::int64_t(p.with()) : -1; a >= 0; a = u.comp.nodes()->Get(std::uint32_t(a))->parent())
      if (beside->copies.count(std::uint32_t(a))) not_yet("is pinned to " + called(u.comp, p.with()) + ", of which there are many and all loose; pin it to a thing that is loose by itself");
      else if (const auto thing = beside->thing.find(std::uint32_t(a)); thing != beside->thing.end()) pin.stiff = std::int32_t(thing->second);
    if (p.among() && pin.stiff >= 0) not_yet("hangs from points of " + called(u.comp, p.with()) + ", which is loose; pin it to the thing itself");
    if (p.far()) {
      const std::span<const float> far = singles(u.container, p.far(), pin.points.size(), "how far a pin's points may be from their places");
      pin.far.assign(far.begin(), far.end());
    }
    if (p.among()) {
      Bent& k = leads.emplace_back();
      k.node = p.with(), k.body = std::uint32_t(cloth.pins.size());
      const auto* among = resource<S::RowList>(u.container, p.among())->rows();
      if (!among || among->size() != 3 * pin.points.size()) refuse("has a pin with places among other than three points each");
      const std::span<const float> shares = singles(u.container, p.shares(), 3 * pin.points.size(), "the shares of a pin's places");
      k.picks.assign(among->begin(), among->end()), k.shares.assign(shares.begin(), shares.end());
      pin.led = true;
    }
    cloth.pins.push_back(std::move(pin));
    pins.push_back(p.node());
    // What leads it is a place of its own in the run's space, also where it is that space: its points move in there.
    with.push_back(p.with() == kNone || (p.with() == b.space() && !p.among()) || cloth.pins.back().stiff >= 0 ? -1 : std::int32_t(nodes.size()));
    if (with.back() >= 0) nodes.push_back(p.with());
  }
  for (const std::uint32_t q : bodies) with.push_back(std::int32_t(nodes.size())), nodes.push_back(q);
  if (winds.size() > 4) not_yet("is in " + std::to_string(winds.size()) + " winds at once; there may be four");
  const std::size_t first_pin = 2 * winds.size();
  for (const std::uint32_t w : winds) values.push_back({w, S::PropertyId::Velocity}), values.push_back({w, S::PropertyId::Gusts});
  for (const std::uint32_t p : pins) values.push_back({p, S::PropertyId::Strength}), values.push_back({p, S::PropertyId::Slack});

  const auto by_itself = [&](Bent& k, const char* how) {  // whether its points move by themselves
    const S::Surface& s = *u.comp.nodes()->Get(k.node)->kind_as_Surface();
    not_bent(u.comp, k.node);
    k.mesh = s.source_as_SampledMesh(), k.skin = s.source_as_SkinnedMesh() != nullptr;
    if (k.mesh) {
      if (worked_out(u.comp, k.node)) not_yet(how + called(u.comp, k.node) + ", which is worked out itself; two that act on each other are not done yet");
      k.asked = values.size(), values.push_back({k.node, S::PropertyId::SampleTime});
    } else if (k.skin || s.source_as_ParametricSurface()) {
      k.asked = formulas.size(), formulas.push_back(k.node);
    } else {
      return false;
    }
    return true;
  };
  for (std::uint32_t q = 0; q < bodies.size(); ++q)
    if (Bent k{.node = bodies[q], .body = q}; by_itself(k, "touches ")) bent.push_back(std::move(k));
  for (Bent& k : leads) {
    if (!by_itself(k, "hangs from ")) not_yet("hangs from points of " + called(u.comp, k.node) + ", which doesn't bend; pin it to the thing itself");
    k.body += std::uint32_t(bodies.size());
  }

  Times see(u.evaluator, nodes, values, winds, {}, formulas, b, [&u](std::int64_t t) { return std::pair{u.seen(t), u.told(t)}; });
  const std::int64_t before = u.moment(0), after_all = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  for (std::uint32_t n = 0; n <= u.last(); ++n) see.want(u.moment(n));
  const std::vector<std::int64_t> frames = Sums::frames(u.evaluator.grid(), before, after_all);
  if (!winds.empty())
    for (const std::int64_t t : frames) see.want(t);
  // How fast what moves goes where a step begins and where it ends.
  if (!bent.empty() || !leads.empty() || b.from_rest() || std::ranges::any_of(nodes, [&](std::uint32_t n) { return !u.evaluator.stands_still(n); }))
    for (std::uint32_t n = 0; n < u.last(); ++n) see.want(u.moment(n) + little), see.want(u.moment(n + 1) - little);
  see.look();
  std::vector<char> goes(nodes.size(), 0);
  for (std::size_t i = 0; i < nodes.size(); ++i) goes[i] = see.goes(i, before, after_all);

  // The space that the cloth lies in, in metres. What is drawn of it is scaled with it, so its size has to stay.
  const bool sails = space == 0 && goes[0];
  if (beside && sails) not_yet("lies in something that moves, in one run with loose things, which is not done yet: let it lie in the scene itself, as they do, and pin it to what moves it");
  const auto space_at = [&](std::int64_t t) -> std::pair<Pose, double> {
    if (space < 0) return {{}, 1};
    const auto p = pose_of(see[t].world[0]);
    if (!p) not_yet("lies in a space that is stretched, skewed or mirrored at " + std::to_string(eval::FrameGrid::seconds(t)) + " s: say its size by width= and height=, and scale it alike in all directions if at all");
    return *p;
  };
  const double metres = space_at(before).second;
  std::map<std::int64_t, Pose> real;  // where it is; while it stands still, but once
  const auto pose = [&](std::int64_t t) -> const Pose& {
    if (beside) return beside->space;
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
    for (sim::ClothPin& p : cloth.pins) {
      for (auto& at : p.at) for (float& x : at) x = float(x * metres);
      for (float& far : p.far) far = float(far * metres);
    }
  }
  if (beside) {  // it is worked out where they are, and drawn where it is
    const Pose its = space_at(before).first, &there = beside->space;
    const Pose to{after(transposed(there.turn), its.turn), turned_back(there.turn, less(its.at, there.at))};
    const auto moved = [&](std::array<float, 3>& p) { p = three(plus(turned(to.turn, {p[0], p[1], p[2]}), to.at), kPlace); };
    for (auto& p : cloth.mesh.start) moved(p);
    for (sim::ClothPin& p : cloth.pins) {
      std::ranges::for_each(p.at, moved);
      if (p.stiff < 0) continue;
      const sim::StiffBody& body = beside->run.bodies[std::size_t(p.stiff)];  // whose places they are
      const auto& q = body.start.turn;
      const std::array<V3, 3> turn{{{1 - 2 * double(q[2] * q[2] + q[3] * q[3]), 2 * double(q[1] * q[2] - q[0] * q[3]), 2 * double(q[1] * q[3] + q[0] * q[2])},
                                    {2 * double(q[1] * q[2] + q[0] * q[3]), 1 - 2 * double(q[1] * q[1] + q[3] * q[3]), 2 * double(q[2] * q[3] - q[0] * q[1])},
                                    {2 * double(q[1] * q[3] - q[0] * q[2]), 2 * double(q[2] * q[3] + q[0] * q[1]), 1 - 2 * double(q[1] * q[1] + q[2] * q[2])}}};
      for (auto& at : p.at) at = three(times(turned_back(turn, less({at[0], at[1], at[2]}, {body.start.place[0], body.start.place[1], body.start.place[2]})), 1 / double(body.size)), kPlace);
    }
    const V3 home = turned_back(to.turn, to.at);
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t c = 0; c < 3; ++c) cloth.home[4 * r + c] = float(held(to.turn[c][r], kPlace));
      cloth.home[4 * r + 3] = float(held(-home[r], kPlace));
    }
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
    const double h = eval::FrameGrid::seconds(b.step()), way = b.carry() * length(less(c.at, a.at)), turns = b.carry() * length(turn_between(a.turn, c.turn));
    const double v0 = h * length(w.v0), v1 = h * length(w.v1), spin0 = h * length(w.spin0), spin1 = h * length(w.spin1);
    if (leaps(v0, way, v1)) w.v0 = {};
    if (leaps(v1, way, v0)) w.v1 = {};
    if (leaps(spin0, turns, spin1)) w.spin0 = {};
    if (leaps(spin1, turns, spin0)) w.spin1 = {};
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

  const Winds air(u.comp, see, winds, frames);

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
  // What bends is asked for its points by name, a name being made of all that they hang on.
  const auto moment = [&](const Bent& k, std::int64_t t, std::int64_t beside, bool leaps) { return moment_of(see, k, t, beside, leaps); };
  const auto name = [&](const Bent& k, const Moment& m) {
    std::vector<std::uint8_t> all = k.about;
    const auto add = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    if (k.mesh) {
      for (std::uint32_t i = m.sample; i <= m.sample + m.between; ++i) add(u.container.package()->blobs()->Get(k.mesh->samples()->Get(i)->points())->digest()->bytes()->data(), 32);
      add(&m.share, sizeof m.share), add(&m.rate, sizeof m.rate);
    } else {
      const auto &here = see[m.at].formulas[k.asked], &there = see[m.beside].formulas[k.asked];
      const std::int64_t far = m.beside - m.at;
      add(here.data(), here.size() * sizeof(double)), add(there.data(), there.size() * sizeof(double)), add(&far, sizeof far);
    }
    return ir::blake3(all);
  };
  const auto about = [&](Bent& k) {  // what all the names of its points begin with
    const auto add = [&](const void* p, std::size_t n) { k.about.insert(k.about.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    add(kPointsText, sizeof kPointsText), add(k.to.data(), sizeof k.to), add(k.picks.data(), k.picks.size() * 4), add(k.shares.data(), k.shares.size() * 4);
    if (k.mesh) {
      const std::int64_t of[2] = {k.mesh->sample_step(), std::int64_t(k.mesh->between())};
      add(of, sizeof of);
    } else if (k.skin) {
      const auto bytes = u.container.resource(u.comp.nodes()->Get(k.node)->kind_as_Surface()->source_as_SkinnedMesh()->skin()->index());
      const ir::Hash skin = ir::blake3(bytes);
      add(skin.bytes.data(), 32);
    } else {
      const S::ParametricSurface& f = *u.comp.nodes()->Get(k.node)->kind_as_Surface()->source_as_ParametricSurface();
      const double of[6] = {f.u_min(), f.u_max(), f.v_min(), f.v_max(), double(f.u_samples()), double(f.v_samples())};
      add(of, sizeof of), add(u.evaluator.surface_function(k.node).bytes.data(), 32);
    }
  };
  for (std::size_t q = 0, next = 0; q < bodies.size(); ++q) {
    const std::array<float, 12> to = rows(seen_from(pins.size() + q, before), kPlace);
    Skin skin = skin_of(u, bodies[q]);
    std::vector<std::uint32_t> picks;
    if (u.evaluator.copied_by(bodies[q])) {
      if (skin.at.empty()) not_yet("touches " + called(u.comp, bodies[q]) + ", which is copied and no mesh that keeps its shape");
      skin = with_copies(u, bodies[q], std::move(skin), before);
      if (skin.faces.empty()) refuse("touches " + called(u.comp, bodies[q]) + ", of which there is no copy when it begins");
    }
    if (next == bent.size() || bent[next].body != q) {
      cloth.bodies.push_back(body_of(called(u.comp, bodies[q]), skin, to, false, picks));
      continue;
    }
    Bent& k = bent[next++];
    const bool bends = k.mesh ? k.mesh->samples()->size() > 1 : !see[before].formulas[k.asked].empty();
    const std::uint32_t looks = std::min(8u, u.last());
    for (std::uint32_t i = 0; i <= (bends ? looks : 0); ++i) {
      const std::int64_t t = u.moment(std::uint32_t(std::uint64_t(u.last()) * i / std::max(looks, 1u)));
      points_of(u, k, moment(k, t, t, false), skin.at.emplace_back(), nullptr);
    }
    cloth.bodies.push_back(body_of(called(u.comp, bodies[q]), skin, to, bends, picks));
    k.to = to, k.picks = std::move(picks);
    about(k);
  }
  std::erase_if(bent, [&](const Bent& k) { return !cloth.bodies[k.body].bends; });
  // A pin's places, as those of a body: where its points go, seen from where what they lie on was at first.
  for (Bent& k : leads) {
    const std::size_t p = k.body - bodies.size();
    k.to = rows(seen_from(p, before), kPlace);
    about(k);
    std::vector<V3> at;
    points_of(u, k, moment(k, before, before, false), at, nullptr);
    if (std::ranges::any_of(k.picks, [&](std::uint32_t v) { return v >= at.size(); })) refuse("hangs from points of " + called(u.comp, k.node) + " that there are not");
    cloth.pins[p].at = picked(k, at, {}).at;
    bent.push_back(k);
  }
  if (!b.from_rest()) {  // a figure's clothes lie on it as they were made, and come loose
    std::vector<char> pinned(points, 0);
    for (const sim::ClothPin& p : cloth.pins)
      for (const std::uint32_t v : p.points) pinned[v] = 1;
    const auto outside = [&](const sim::ClothBody& body, const std::string& name) {
      if (body.open) return;
      if (const auto [in, asked] = inside(body, cloth.mesh.start, pinned); in)
        refuse("begins with " + std::to_string(std::max<std::size_t>(1, 100 * in / asked)) + " % of it inside " + name + ", which it touches and so can't get out of. Begin with it outside, as by cloth.next_to(table, P.OUT, buff=.1)");
    };
    for (std::size_t q = 0; q < bodies.size(); ++q) outside(cloth.bodies[q], called(u.comp, bodies[q]));
    if (beside && !out.meets.empty()) {  // of thousands only those that lie where it does
      std::array<float, 3> low = cloth.mesh.start[0], high = low;
      for (const auto& p : cloth.mesh.start)
        for (std::size_t k = 0; k < 3; ++k) low[k] = std::min(low[k], p[k]), high[k] = std::max(high[k], p[k]);
      std::vector<char> there(out.meets.begin(), out.meets.end());  // what comes later isn't yet where it was put
      if (b.steps())
        for (const sim::StiffLed& l : beside->given(1).led)
          if (l.how == sim::StiffLed::How::Away) there[l.body] = 0;
      for (std::uint32_t i = 0; i < there.size(); ++i) {
        if (!there[i]) continue;
        const sim::ClothBody body = solid(beside->run, i);
        bool far = false;
        for (std::size_t k = 0; k < 3; ++k) far = far || std::ranges::all_of(body.points, [&](const auto& p) { return p[k] < low[k]; }) || std::ranges::all_of(body.points, [&](const auto& p) { return p[k] > high[k]; });
        if (!far) outside(body, beside->names[i]);
      }
    }
  }
  const auto rate = [&](std::size_t p, std::int64_t a, std::int64_t c) {
    const Mat4 m0 = times(seen_from(p, a), from_start[p]), m1 = times(seen_from(p, c), from_start[p]);
    Mat4 out;
    for (std::size_t k = 0; k < 16; ++k) out[k] = (m1[k] - m0[k]) / eval::FrameGrid::seconds(c - a);
    return rows(out, kRate);
  };

  const auto nine = [](const std::array<V3, 3>& r) {
    std::array<float, 9> out;
    for (std::size_t k = 0; k < 9; ++k) out[k] = float(held(r[k / 3][k % 3], kPlace));
    return out;
  };
  std::vector<sim::ClothGiven> given(u.last() + 1);
  const S::Vec3* g = b.gravity();
  std::vector<char> free(with.size(), 0);  // the pins that have let go
  std::map<std::pair<std::uint32_t, ir::Hash>, Moment> named;
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::ClothGiven& now = given[n];
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    const Way& way = felt[n];
    now.space.gravity = g ? three({g->x(), g->y(), g->z()}, kPlace) : std::array<float, 3>{};
    now.space.v0 = three(way.v0, kRate), now.space.v1 = three(way.v1, kRate), now.space.before = n > 1 ? three(felt[n - 1].v1, kRate) : now.space.v0;
    now.space.spin0 = three(way.spin0, kRate), now.space.spin1 = three(way.spin1, kRate), now.space.spun_before = n > 1 ? three(felt[n - 1].spin1, kRate) : now.space.spin0;
    // While its figure is brought from its rest to where the story begins, in a second and in no way that anybody chose, a garment follows as through water:
    // it hangs when the story begins, and isn't still in flight from that.
    if (b.from_rest() && n <= b.settle()) now.rub = float(kFollows * std::min(1., 4 * double(b.settle() - n) / double(b.settle())));
    now.space.turn0 = nine(felt[n - 1].at.turn), now.space.turn1 = nine(way.at.turn);
    for (std::size_t w = 0; w < air.size(); ++w) now.winds.push_back(air.over<sim::ClothGust>(w, t0, t1, felt[n - 1].at.at, way.at.at));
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
          double whole = 0, first = 0, last = 0;
          for (std::size_t k = 0; k < 12; ++k) whole = std::hypot(whole, h.at1[k] - h.at0[k]), first = std::hypot(first, h.rate0[k] * cloth.step), last = std::hypot(last, h.rate1[k] * cloth.step);
          if (leaps(first, whole, last)) h.rate0 = {};
          if (leaps(last, whole, first)) h.rate1 = {};
        }
      }
      now.holds.push_back(h);
    }
    for (const Bent& k : bent) {
      const auto along = [&](std::int64_t t) { return k.mesh ? std::vector<double>{see[t].values[k.asked][0]} : see[t].formulas[k.asked]; };
      const std::vector<double> a = along(t0), a1 = along(t0 + little), c1 = along(t1 - little), c = along(t1);
      const double times = double(b.step()) / double(little);
      bool leaps0 = false, leaps1 = false;
      for (std::size_t i = 0; i < a.size(); ++i) {
        const double first = times * std::abs(a1[i] - a[i]), last = times * std::abs(c[i] - c1[i]), whole = std::abs(c[i] - a[i]);
        leaps0 = leaps0 || leaps(first, whole, last), leaps1 = leaps1 || leaps(last, whole, first);
      }
      auto& ends = now.bends.emplace_back();
      for (std::size_t end = 0; end < 2; ++end) {
        const Moment m = end ? moment(k, t1, t1 - little, leaps1) : moment(k, t0, t0 + little, leaps0);
        ends[end] = name(k, m), named.try_emplace({k.body, ends[end]}, m);
      }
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
  out.points = [u, bent, named = std::move(named)](std::uint32_t body, const ir::Hash& which) {
    const Bent& k = *std::ranges::find(bent, body, &Bent::body);
    const Moment& m = named.at({body, which});
    std::vector<V3> at, speed;
    points_of(u, k, m, at, &speed);
    sim::ClothPoints out = picked(k, at, speed);
    for (std::size_t v = 0; v < out.at.size(); ++v)
      for (std::size_t r = 0; r < 3; ++r)
        if (!std::isfinite(out.at[v][r]) || !std::isfinite(out.speed[v][r])) throw std::runtime_error("a point of " + called(u.comp, k.node) + ", which it touches or hangs from, is nowhere");
    return out;
  };
  out.given = [given = std::move(given)](std::uint32_t n) { return given.at(n); };
  return out;
}

// ---- A run of smoke ------------------------------------------------------------------------------------------------------

/// Whether it is a floor at the height 0: level there over nearly all that it covers, and nothing of it above.
bool floors(const sim::ClothBody& b, double cell) {
  std::array<float, 3> low = b.points[0], high = low;
  for (const auto& p : b.points)
    for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
  if (std::abs(high[2]) > .05 * cell) return false;
  double top = 0;
  for (const auto& f : b.faces) {
    const auto &p = b.points[f[0]], &q = b.points[f[1]], &r = b.points[f[2]];
    if (std::min({p[2], q[2], r[2]}) >= -.05 * cell) top += std::abs(double(q[0] - p[0]) * (r[1] - p[1]) - double(q[1] - p[1]) * (r[0] - p[0])) / 2;
  }
  return top > .75 * double(high[0] - low[0]) * double(high[1] - low[1]);  // a round one is .785 of its box
}

/// A surface as it is when a run begins, as one mesh in the scene, which its poses then move. `asked`: it is a formula or a skin, and is asked so.
sim::ClothBody stands_as(const Setup& u, const Times& see, std::uint32_t node, const Mat4& first, std::optional<std::size_t> asked, const std::string& does) {
  const std::string name = called(u.comp, node);
  const std::int64_t before = u.moment(0);
  const S::Surface& f = *u.comp.nodes()->Get(node)->kind_as_Surface();
  Skin skin = skin_of(u, node);
  if (skin.at.empty()) {
    const bool bends = f.source_as_SampledMesh() ? f.source_as_SampledMesh()->samples()->size() > 1
                                                : asked && std::ranges::any_of(see.all(), [&](const auto& m) { return m.second.formulas[*asked] != see[before].formulas[*asked]; });
    if (bends) not_yet(does + name + ", whose points move by themselves, which is not done yet; what is moved, turned and scaled whole is");
    points_of(u, Bent{.node = node, .mesh = f.source_as_SampledMesh(), .skin = f.source_as_SkinnedMesh() != nullptr}, Moment{0, 0, 0, false, before, before}, skin.at.emplace_back(), nullptr);
  }
  if (u.evaluator.copied_by(node)) {
    skin = with_copies(u, node, std::move(skin), before);
    if (skin.faces.empty()) refuse(does + name + ", of which there is no copy when it begins");
  }
  std::vector<std::uint32_t> picks;
  return body_of(name, skin, rows(first, kPlace), false, picks);
}
/// Where what stood at `from_start`'s inverse is over a step, and how fast it goes at both ends. What leaps is there at once.
sim::GasPose pose_over(const std::function<Mat4(std::int64_t)>& placed, bool goes, std::int64_t t0, std::int64_t t1, std::int64_t little, double step) {
  sim::GasPose p;
  p.at0 = rows(placed(t0), kPlace), p.at1 = goes ? rows(placed(t1), kPlace) : p.at0;
  if (!goes) return p;
  const auto rate = [&](std::int64_t a, std::int64_t c) {
    const Mat4 m0 = placed(a), m1 = placed(c);
    Mat4 out;
    for (std::size_t j = 0; j < 16; ++j) out[j] = (m1[j] - m0[j]) / eval::FrameGrid::seconds(c - a);
    return rows(out, kRate);
  };
  p.rate0 = rate(t0, t0 + little), p.rate1 = rate(t1 - little, t1);
  double whole = 0, first = 0, last = 0;
  for (std::size_t j = 0; j < 12; ++j) whole = std::hypot(whole, p.at1[j] - p.at0[j]), first = std::hypot(first, p.rate0[j] * step), last = std::hypot(last, p.rate1[j] * step);
  const bool leaps0 = leaps(first, whole, last), leaps1 = leaps(last, whole, first);
  if (leaps0) p.rate0 = {};
  if (leaps1) p.rate1 = {};
  if (leaps0 || leaps1) p.at0 = p.at1;  // and blows nothing away on its way
  return p;
}
bool all_finite(const auto& all) {
  return std::ranges::all_of(all, [](const auto& one) {
    std::array<float, sizeof one / sizeof(float)> v;
    std::memcpy(v.data(), &one, sizeof one);
    return std::ranges::all_of(v, [](float x) { return std::isfinite(x); });
  });
}

/// How thick what a closed skin goes round is in the mean, metres.
double thickness(const sim::GasShape& s) {
  double area = 0, volume = 0;
  for (const auto& f : s.faces) {
    std::array<double, 3> a, b, c;
    for (std::size_t i = 0; i < 3; ++i) a[i] = s.points[f[0]][i], b[i] = s.points[f[1]][i] - a[i], c[i] = s.points[f[2]][i] - a[i], a[i] -= s.points[s.faces[0][0]][i];
    const std::array<double, 3> n{b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0]};
    area += std::hypot(n[0], n[1], n[2]) / 2, volume += (a[0] * n[0] + a[1] * n[1] + a[2] * n[2]) / 6;
  }
  return s.open || !(std::abs(volume) > 0) ? 1e9 : 2 * std::abs(volume) / area;
}

/// Of a thing that is flat above and lies still, as a floor, a slab or a round table, the box or the disc that stands for it, and its middle. They cost
/// nothing however large they are. One with a hole in it or another outline is no such thing.
struct Slab {
  sim::GasShape shape;
  V3 middle{};
};
std::optional<Slab> slab(const sim::ClothBody& b, double cell) {
  std::array<float, 3> low = b.points[0], high = low;
  for (const auto& p : b.points)
    for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
  const double tall = double(high[2]) - low[2], wide = std::min(double(high[0]) - low[0], double(high[1]) - low[1]);
  if (tall > .1 * wide) return std::nullopt;
  double top = 0;
  for (const auto& f : b.faces) {
    const auto &p = b.points[f[0]], &q = b.points[f[1]], &r = b.points[f[2]];
    if (std::min({p[2], q[2], r[2]}) >= high[2] - .05 * cell) top += std::abs(double(q[0] - p[0]) * (r[1] - p[1]) - double(q[1] - p[1]) * (r[0] - p[0])) / 2;
  }
  const double deep = std::max(tall, 8 * cell), a = (double(high[0]) - low[0]) / 2, c = (double(high[1]) - low[1]) / 2;
  Slab out;
  out.middle = {(double(low[0]) + high[0]) / 2, (double(low[1]) + high[1]) / 2, high[2] - deep / 2};
  if (std::abs(top - 4 * a * c) < 1e-3 * 4 * a * c) {
    out.shape.kind = sim::GasShape::Kind::Box, out.shape.size = {float(a), float(c), float(deep / 2)};
    return out;
  }
  if (std::abs(a - c) > .01 * a) return std::nullopt;
  std::set<std::pair<float, float>> rim;  // of a round one: a polygon of so many sides, and all of it
  const double r = std::max(a, c);
  for (const auto& p : b.points)
    if (p[2] >= high[2] - .05 * cell && std::hypot(p[0] - out.middle[0], p[1] - out.middle[1]) > .999 * r) rim.insert({p[0], p[1]});
  const double n = double(rim.size());
  if (n < 24 || std::abs(top / (n / 2 * r * r * std::sin(2 * std::numbers::pi / n)) - 1) > 1e-3) return std::nullopt;
  out.shape.kind = sim::GasShape::Kind::Disc, out.shape.size = {float(r), float(deep / 2), 0};
  return out;
}

/// A liquid: by itself, or `beside` loose things, of which it moves those that it fills or meets.
struct LiquidRun {
  sim::Liquid liquid;
  std::function<sim::LiquidGiven(std::uint32_t)> given;
  std::vector<std::uint32_t> floats;
};
LiquidRun liquid_run(const Setup& u, const S::LiquidSolver& solver, const StiffRun* beside) {
  const S::Bake& b = u.bake;
  if (b.moments() != 1) not_yet("reads the scene at more than the ends of its steps, which is not done yet");
  sim::Liquid liquid;
  liquid.cell = solver.cell(), liquid.weight = solver.weight(), liquid.tension = solver.tension(), liquid.wets = solver.wets(), liquid.thick = solver.thick();
  if (const S::HeapStuff* h = solver.heap()) liquid.heap = {true, h->friction(), h->cohesion(), h->pull(), h->cap(), h->hard(), h->brittle(), h->lump(), h->rough(), h->clings()};
  liquid.step = eval::FrameGrid::seconds(b.step()), liquid.steps = b.steps(), liquid.settle = b.settle();
  const S::Vec3* const g = b.gravity();
  if (g && (g->x() != 0 || g->y() != 0)) not_yet("is pulled sideways, which is not done yet; a liquid falls along z");

  if (const S::LiquidSea* of = solver.sea()) {
    if (b.metres() != 1) not_yet("is a part of a sea in a scene whose units are not metres, which is not done yet");
    if (b.settle()) not_yet("is a part of a sea and has been going for a while when it is first seen, which is not done yet; leave settle= out");
    sim::LiquidSea& to = liquid.sea;
    to.level = of->level(), to.depth = of->depth(), to.high = of->high(), to.wide = {of->wide()->x(), of->wide()->y(), of->wide()->z()};
    std::uint32_t lot = 0, all = 0;
    for (std::uint32_t k = 0; of->lots() && k < of->lots()->size(); ++k) all += of->lots()->Get(k);
    const std::span<const float> waves = all ? singles(u.container, of->waves(), 6ull * all, "the waves of its sea") : std::span<const float>{};
    for (std::uint32_t k = 0, left = all ? of->lots()->Get(0) : 0; k < all; ++k, --left) {
      while (!left) left = of->lots()->Get(++lot);
      const std::span<const float> n = waves.subspan(6ull * k, 6);
      for (std::uint32_t c = 0; c < 6; ++c)
        if (!std::isfinite(n[c])) refuse("is a part of a sea, a wave of which is no number");
      to.waves.push_back({n[0], n[1], n[2], n[3], n[4], n[5], lot});
    }
  }

  std::vector<std::uint32_t> nodes;
  std::vector<char> body, whole;
  std::vector<std::uint32_t> taps;
  std::vector<std::uint32_t> floats;
  constexpr std::size_t kFloats = 1000;  // from here on a number stands for one of these, which lie behind all others
  if (beside) {
    if (const Pose& p = beside->space; p.at != V3{} || p.turn != Pose{}.turn) not_yet("meets loose things that lie in a group which is moved or turned; add P.Loose to the scene itself");
    if (b.settle()) not_yet("has been going for a while when it is first seen, with loose things in it; leave settle= out");
  }
  const auto thing = [&](std::uint32_t node, bool as_body, bool all) {
    if (const auto its = beside ? beside->of.find(node) : std::map<std::uint32_t, std::vector<std::uint32_t>>::const_iterator{}; beside && its != beside->of.end()) {
      std::size_t first = nodes.size();
      bool loose = false;
      for (const std::uint32_t i : its->second) {
        if (!(beside->run.bodies[i].mass > 0)) continue;
        const std::size_t at = std::size_t(std::ranges::find(floats, i) - floats.begin());
        if (at == floats.size()) floats.push_back(i);
        if (!loose) first = kFloats + at;
        loose = true;
      }
      if (loose && all) not_yet("is all of " + called(u.comp, node) + ", which is loose; let it fill another of its shape");
      if (loose) return first;
    }
    for (std::size_t k = 0; k < nodes.size(); ++k)
      if (nodes[k] == node && !all && !whole[k]) return body[k] = body[k] || as_body, k;
    nodes.push_back(node), body.push_back(as_body), whole.push_back(all);
    return nodes.size() - 1;
  };
  for (std::uint32_t i = 0; solver.fills() && i < solver.fills()->size(); ++i) {
    const S::LiquidFill* const f = solver.fills()->Get(i);
    sim::LiquidFill to;
    to.litres = f->litres(), to.level = f->level();
    for (const std::uint32_t node : *f->of()) {
      const std::size_t k = thing(node, !f->whole(), f->whole());
      if (f->whole()) to.shape = std::int32_t(k), liquid.fills.push_back(to);
      else to.vessel.push_back(std::uint32_t(k));
    }
    if (!f->whole()) liquid.fills.push_back(std::move(to));
  }
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakeVent* v = r.what_as_BakeVent()) {
      const S::Vent* tap = u.comp.nodes()->Get(v->node())->kind_as_Vent();
      if (!tap || (v->of() && v->of()->size()) || tap->form() != S::VentForm::Disc) not_yet("comes out of " + called(u.comp, v->node()) + ", which has no round mouth; a liquid comes out of those alone");
      taps.push_back(v->node()), liquid.taps.push_back({tap->size()->x(), tap->unrest()});
      continue;
    }
    const S::BakeBody* q = r.what_as_BakeBody();
    if (!q) refuse("is of a liquid, and reads something that a liquid does not");
    thing(q->node(), true, false);
  }
  for (sim::LiquidFill& f : liquid.fills)
    for (std::uint32_t& k : f.vessel) k = k >= kFloats ? std::uint32_t(k - kFloats + nodes.size()) : k;
  for (sim::LiquidFill& f : liquid.fills) {  // of one that is made of several parts each is named
    std::ranges::sort(f.vessel);
    f.vessel.erase(std::unique(f.vessel.begin(), f.vessel.end()), f.vessel.end());
  }
  if (nodes.size() + floats.size() > 32) not_yet("fills or goes round " + std::to_string(nodes.size() + floats.size()) + " things; there may be 32. Name those that it touches");
  std::vector<std::uint32_t> formulas;
  std::vector<std::optional<std::size_t>> asked(nodes.size());
  for (std::size_t k = 0; k < nodes.size(); ++k) {
    const S::Surface* s = u.comp.nodes()->Get(nodes[k])->kind_as_Surface();
    if (!s) refuse("fills or goes round " + called(u.comp, nodes[k]) + ", which is no surface");
    if (s->source_as_ParametricSurface() || s->source_as_SkinnedMesh()) asked[k] = formulas.size(), formulas.push_back(nodes[k]);
    if (s->source_as_SampledMesh() && worked_out(u.comp, nodes[k])) not_yet("fills or goes round " + called(u.comp, nodes[k]) + ", which is worked out itself; two that act on each other are not done yet");
  }
  std::vector<std::uint32_t> all = nodes;
  all.insert(all.end(), taps.begin(), taps.end());
  std::vector<std::pair<std::uint32_t, S::PropertyId>> values;
  for (const std::uint32_t t : taps)
    for (const S::PropertyId p : {S::PropertyId::Velocity, S::PropertyId::Outward, S::PropertyId::Strength}) values.push_back({t, p});
  const std::size_t of_sea = values.size();
  if (const S::LiquidSea* of = solver.sea())
    for (const std::uint32_t t : *of->of()) values.push_back({t, S::PropertyId::Value});
  Times see(u.evaluator, all, values, {}, taps, formulas, b);
  const std::int64_t before = u.moment(0), after_all = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  for (std::uint32_t n = 0; n <= u.last(); ++n) see.want(u.moment(n));
  if (!formulas.empty() || std::ranges::any_of(all, [&](std::uint32_t n) { return !u.evaluator.stands_still(n); }))
    for (std::uint32_t n = 0; n < u.last(); ++n) see.want(u.moment(n) + little), see.want(u.moment(n + 1) - little);
  see.look();

  std::vector<Mat4> from_start(nodes.size(), Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
  std::vector<char> goes(nodes.size(), 0);
  std::vector<std::optional<V3>> lies(nodes.size());  // where what stands for a slab does
  for (std::size_t k = 0; k < nodes.size(); ++k) {
    goes[k] = see.goes(k, before, after_all);
    const Mat4& first = see[before].world[k];
    sim::GasShape s;
    sim::ClothBody its = stands_as(u, see, nodes[k], first, asked[k], "fills or goes round ");
    if (const auto flat = goes[k] || whole[k] ? std::nullopt : slab(its, liquid.cell)) {
      s = flat->shape, lies[k] = flat->middle;
    } else {
      const auto turned = back(first);
      if (!turned) refuse("fills or goes round " + called(u.comp, nodes[k]) + ", which has no size when it begins");
      from_start[k] = *turned;
      s.kind = sim::GasShape::Kind::Mesh, s.points = std::move(its.points), s.faces = std::move(its.faces), s.open = its.open, s.cell = float(std::min(liquid.cell / 2, thickness(s) / 4));  // so that a thin wall's two skins lie where they are
    }
    liquid.shapes.push_back(std::move(s));
    if (body[k]) liquid.bodies.push_back(std::uint32_t(k));
  }
  std::vector<sim::LiquidGiven> given(u.last() + 1);
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::LiquidGiven& now = given[n];
    now.gravity = g ? -g->z() : 0;
    for (std::size_t k = 0; k < nodes.size(); ++k) {
      if (lies[k]) {
        sim::GasPose p;
        for (std::size_t a = 0; a < 3; ++a) p.at0[4 * a + 3] = p.at1[4 * a + 3] = float((*lies[k])[a]);
        now.poses.push_back(p);
        continue;
      }
      now.poses.push_back(pose_over([&](std::int64_t t) { return times(see[t].world[k], from_start[k]); }, goes[k], u.moment(n - 1), u.moment(n), little, liquid.step));
    }
    for (std::size_t k = 0; k < taps.size(); ++k) {  // along its own axes; nothing out of one that is hidden
      const std::size_t at = nodes.size() + k;
      sim::LiquidFlow f;
      f.pose = pose_over([&](std::int64_t t) { return see[t].world[at]; }, see.goes(at, before, after_all), u.moment(n - 1), u.moment(n), little, liquid.step);
      for (const bool end : {false, true}) {
        const auto& now_ = see[u.moment(end ? n : n - 1)];
        const Mat4& m = now_.world[at];
        const auto& v = now_.values[3 * k];
        V3 out{};
        for (std::size_t c = 0; c < 3; ++c) {
          const double wide = std::hypot(m[4 * c], m[4 * c + 1], m[4 * c + 2]);
          for (std::size_t a = 0; a < 3 && wide > 1e-12; ++a) out[a] += m[4 * c + a] / wide * v[c];
        }
        (end ? f.v1 : f.v0) = three(out, kRate), (end ? f.out1 : f.out0) = float(now_.values[3 * k + 1][0]);
        (end ? f.open1 : f.open0) = now_.shown[k] ? float(std::clamp(now_.values[3 * k + 2][0], 0., 1.)) : 0.f;
      }
      now.flows.push_back(f);
    }
    for (std::size_t end = 0; end < 2 && solver.sea(); ++end) {
      const auto& now_ = see[u.moment(n - 1 + std::uint32_t(end))].values;
      const auto at = [&](std::size_t k) { return now_[of_sea + k][0]; };
      sim::LiquidSeaAt& to = now.sea.emplace_back();
      for (std::size_t a = 0; a < 2; ++a) {
        to.at[a] = at(a), to.drift[a] = at(2 + a);
        to.drift_by[a] = (see[u.moment(n)].values[of_sea + 2 + a][0] - see[u.moment(n - 1)].values[of_sea + 2 + a][0]) / liquid.step;
      }
      for (std::size_t k = 0; 2 * k + 4 < solver.sea()->of()->size(); ++k) to.amount[k] = at(4 + 2 * k), to.seconds[k] = at(5 + 2 * k);
      const auto sound = [](const auto& v) { return std::ranges::all_of(v, [](double x) { return std::isfinite(x); }); };
      if (!sound(to.at) || !sound(to.drift) || !sound(to.amount) || !sound(to.seconds)) refuse("is a part of a sea that is nowhere at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s");
    }
    if (!all_finite(now.flows)) refuse("comes out of a tap that is nowhere at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s");
    if (!all_finite(now.poses)) refuse("goes round something that is nowhere at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s");
  }
  return {std::move(liquid), [given = std::move(given)](std::uint32_t n) { return given.at(std::min<std::size_t>(n, given.size() - 1)); }, std::move(floats)};
}

std::unique_ptr<sim::Plan> gas_run(const Setup& u, const S::GasSolver& solver) {
  const S::Bake& b = u.bake;
  if (b.moments() != 1) not_yet("reads the scene at more than the ends of its steps, which is not done yet");
  sim::Gas gas;
  gas.cell = solver.cell(), gas.dark = solver.dark(), gas.heavy = solver.heavy(), gas.lasts = solver.lasts(), gas.dries = solver.dries(), gas.cools = solver.cools(), gas.rough = solver.rough(), gas.bricks = solver.bricks();
  gas.ground = solver.ground(), gas.warm = solver.warm(), gas.viscosity = solver.viscosity();
  gas.step = eval::FrameGrid::seconds(b.step()), gas.steps = b.steps(), gas.settle = b.settle();

  gas.unit = b.metres();
  const S::Vec3* const g = b.gravity();

  // What it reads: each thing that stands in it, once, a vent whose own form is filled and the surfaces; then the vents.
  struct Thing { std::uint32_t node; bool vent, body; };
  std::vector<Thing> things;
  struct Out { std::uint32_t vent; std::vector<std::size_t> of; std::size_t at; std::int64_t ahead; };  // of which things; where the vent stands among the nodes
  std::vector<Out> outs;
  std::vector<std::uint32_t> winds, nodes;
  const auto thing = [&](std::uint32_t node, bool vent, bool body) {
    for (std::size_t k = 0; k < things.size(); ++k)
      if (things[k].node == node) return things[k].body = things[k].body || body, k;
    things.push_back({node, vent, body});
    return things.size() - 1;
  };
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakeWind* w = r.what_as_BakeWind()) {
      winds.push_back(w->node());
    } else if (const S::BakeBody* q = r.what_as_BakeBody()) {
      thing(q->node(), false, true);
    } else if (const S::BakeVent* v = r.what_as_BakeVent()) {
      Out o{v->node(), {}, 0, std::llround(v->ahead() * double(eval::kFlicksPerSecond))};
      for (std::uint32_t j = 0; v->of() && j < v->of()->size(); ++j) o.of.push_back(thing(v->of()->Get(j), false, false));
      if (o.of.empty()) o.of.push_back(thing(v->node(), true, false));
      outs.push_back(std::move(o));
    } else {
      refuse("is of smoke, and reads something that smoke does not");
    }
  }
  if (winds.size() > 4) not_yet("is in " + std::to_string(winds.size()) + " winds at once; there may be four");
  if (things.size() > 32) not_yet("comes out of or goes round " + std::to_string(things.size()) + " things; there may be 32. Name those that are near it");
  for (const Thing& t : things) nodes.push_back(t.node);
  std::vector<std::pair<std::uint32_t, S::PropertyId>> values;
  std::vector<std::uint32_t> vents;
  for (const std::uint32_t w : winds) values.push_back({w, S::PropertyId::Velocity}), values.push_back({w, S::PropertyId::Gusts});
  const std::size_t first_vent = values.size();
  for (Out& o : outs) {
    for (const S::PropertyId p : {S::PropertyId::Velocity, S::PropertyId::Outward, S::PropertyId::Strength, S::PropertyId::Heat}) values.push_back({o.vent, p});
    vents.push_back(o.vent), o.at = nodes.size(), nodes.push_back(o.vent);
  }
  std::vector<std::uint32_t> formulas;
  std::vector<std::optional<std::size_t>> asked(things.size());
  for (std::size_t k = 0; k < things.size(); ++k) {
    const S::Surface* s = u.comp.nodes()->Get(things[k].node)->kind_as_Surface();
    if (s && (s->source_as_ParametricSurface() || s->source_as_SkinnedMesh())) asked[k] = formulas.size(), formulas.push_back(things[k].node);
    if (s && s->source_as_SampledMesh() && worked_out(u.comp, things[k].node)) not_yet("comes out of or goes round " + called(u.comp, things[k].node) + ", which is worked out itself; two that act on each other are not done yet");
  }

  Times see(u.evaluator, nodes, values, winds, vents, formulas, b);
  const std::int64_t before = u.moment(0), after_all = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  const std::vector<std::int64_t> frames = Sums::frames(u.evaluator.grid(), before, after_all);
  for (std::uint32_t n = 0; n <= u.last(); ++n) see.want(u.moment(n));
  for (const std::int64_t t : frames) see.want(t);
  for (const Out& o : outs)
    for (std::uint32_t n = 0; n <= u.last(); ++n) see.want(u.moment(n) + o.ahead);
  if (!formulas.empty() || std::ranges::any_of(nodes, [&](std::uint32_t n) { return !u.evaluator.stands_still(n); }))
    for (std::uint32_t n = 0; n < u.last(); ++n) see.want(u.moment(n) + little), see.want(u.moment(n + 1) - little);
  see.look();
  std::vector<char> goes(nodes.size(), 0);
  for (std::size_t i = 0; i < nodes.size(); ++i) goes[i] = see.goes(i, before, after_all);

  // The shapes, a surface's as it is when the run begins, which its poses then move.
  std::vector<Mat4> from_start(things.size(), Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
  std::vector<double> size(things.size(), 1);
  std::vector<char> ground(things.size(), 0);
  for (std::size_t k = 0; k < things.size(); ++k) {
    const std::string name = called(u.comp, things[k].node);
    const Mat4& first = see[before].world[k];
    sim::GasShape s;
    if (things[k].vent) {
      const S::Vent& v = *u.comp.nodes()->Get(things[k].node)->kind_as_Vent();
      const auto p = pose_of(first);
      if (!p) not_yet("comes out of " + name + ", which is stretched, skewed or mirrored, or has no size when it begins");
      s.kind = v.form() == S::VentForm::Ball ? sim::GasShape::Kind::Ball : v.form() == S::VentForm::Disc ? sim::GasShape::Kind::Disc : sim::GasShape::Kind::Box;
      s.size = {float(v.size()->x()), float(v.size()->y()), float(v.size()->z())};
      size[k] = v.size()->x() * p->second;
    } else {
      sim::ClothBody body = stands_as(u, see, things[k].node, first, asked[k], "comes out of or goes round ");
      if (!goes[k] && std::ranges::none_of(outs, [k](const Out& o) { return std::ranges::contains(o.of, k); }) && floors(body, gas.cell)) {  // at no cost, and as wide as anybody likes
        gas.ground = true, s.size = {1e-3f, 0, 0}, ground[k] = 1;
        gas.shapes.push_back(std::move(s));
        continue;
      }
      const auto turned = back(first);
      if (!turned) refuse("comes out of or goes round " + name + ", which has no size when it begins");
      from_start[k] = *turned;
      std::array<float, 3> low = body.points[0], high = low;
      for (const auto& p : body.points)
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
      std::array<double, 3> wide{high[0] - low[0], high[1] - low[1], high[2] - low[2]};
      std::ranges::sort(wide);
      size[k] = std::max(wide[1] / 2, gas.cell);
      s.kind = sim::GasShape::Kind::Mesh, s.points = std::move(body.points), s.faces = std::move(body.faces), s.open = body.open, s.cell = float(gas.cell);
    }
    gas.shapes.push_back(std::move(s));
    if (things[k].body) gas.bodies.push_back(std::uint32_t(k));
  }
  for (const Out& o : outs)
    for (const std::size_t k : o.of) {
      const auto* vent = u.comp.nodes()->Get(o.vent)->kind_as_Vent();
      gas.sources.push_back({std::uint32_t(k), things[k].vent ? 0.f : float(2 * gas.cell), float(size[k]), float(vent->unrest()), float(vent->patches())});
    }

  // What comes out: along the vent's own axes, and nothing of a vent that is hidden.
  const auto value = [&](std::size_t o, std::size_t k, std::int64_t t) -> const std::array<double, 4>& { return see[t].values[first_vent + 4 * o + k]; };
  const auto blows = [&](std::size_t o, std::int64_t t) {
    const Mat4& m = see[t].world[outs[o].at];
    const auto& v = value(o, 0, t);
    V3 out{};
    for (std::size_t c = 0; c < 3; ++c) {
      const double wide = std::hypot(m[4 * c], m[4 * c + 1], m[4 * c + 2]);
      for (std::size_t r = 0; r < 3 && wide > 1e-12; ++r) out[r] += m[4 * c + r] / wide * v[c];
    }
    return out;
  };
  std::vector<Sums> out_so_far;
  for (std::size_t o = 0; o < outs.size(); ++o) {
    const double least = .3 * std::sqrt(9.81 * size[outs[o].of[0]]);  // what smoulders is not still either
    out_so_far.emplace_back(frames, [&, o, least](std::int64_t t) { return Four{std::max(least, length(blows(o, t)) + std::abs(value(o, 1, t)[0])), 0, 0, 0}; });
  }
  const Winds air(u.comp, see, winds, frames);
  // Of each vent, from when to when it is on before it is there: up to where it first is, without a break.
  std::vector<std::pair<std::int64_t, std::int64_t>> early;
  for (std::size_t o = 0; o < outs.size(); ++o) {
    std::int64_t first = before;
    for (auto m = see.all().lower_bound(before); m != see.all().end(); ++m)
      if (m->second.shown[o]) {
        first = m->first;
        break;
      }
    early.push_back({first - outs[o].ahead, first});
  }

  std::vector<sim::GasGiven> given(u.last() + 1);
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::GasGiven& now = given[n];
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    now.gravity = g ? three({g->x(), g->y(), g->z()}, kPlace) : std::array<float, 3>{};
    for (std::size_t w = 0; w < air.size(); ++w) now.winds.push_back(air.over<sim::GasWind>(w, t0, t1, {}, {}));
    for (std::size_t k = 0; k < things.size(); ++k) {
      const auto placed = [&](std::int64_t t) { return times(see[t].world[k], from_start[k]); };
      sim::GasPose p;
      if (ground[k]) {
        now.poses.push_back(p);
        continue;
      }
      now.poses.push_back(pose_over(placed, goes[k], t0, t1, little, gas.step));
    }
    for (std::size_t o = 0; o < outs.size(); ++o) {
      sim::GasFlow f;
      const auto on = [&](std::int64_t t) { return see[t].shown[o] || (early[o].first <= t && t < early[o].second); };  // what fades from sight goes on
      const auto amount = [&](std::int64_t t) { return on(t) ? float(std::max(0., value(o, 2, t)[0])) : 0.f; };
      f.v0 = three(blows(o, t0), kRate), f.v1 = three(blows(o, t1), kRate), f.out0 = float(value(o, 1, t0)[0]), f.out1 = float(value(o, 1, t1)[0]);
      f.amount0 = amount(t0), f.amount1 = amount(t1), f.heat0 = float(value(o, 3, t0)[0]), f.heat1 = float(value(o, 3, t1)[0]);
      f.way0 = float(held(out_so_far[o].at(t0)[0], kRate)), f.way1 = float(held(out_so_far[o].at(t1)[0], kRate));
      now.flows.insert(now.flows.end(), outs[o].of.size(), f);
    }
    if (!all_finite(now.winds) || !all_finite(now.poses) || !all_finite(now.flows)) refuse("is in a wind, comes out of something or goes round something that is nowhere or no number at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
  }
  return sim::gas_plan(std::move(gas), [given = std::move(given)](std::uint32_t n) { return given.at(n); });
}

// ---- A run of stiff bodies ------------------------------------------------------------------------------------------------

constexpr std::size_t kNumbers = 13;  // of a body in a sample: place, turn (x y z w), speed, spin

/// A quaternion w x y z of a turn, by whichever of its numbers is the largest.
std::array<float, 4> quaternion(const std::array<V3, 3>& r) {
  const double all[4]{r[0][0] + r[1][1] + r[2][2], r[0][0] - r[1][1] - r[2][2], r[1][1] - r[0][0] - r[2][2], r[2][2] - r[0][0] - r[1][1]};
  const std::size_t most = std::size_t(std::max_element(all, all + 4) - all);
  const double s = 2 * std::sqrt(std::max(1 + all[most], 0.)), x = r[2][1] - r[1][2], y = r[0][2] - r[2][0], z = r[1][0] - r[0][1], xy = r[0][1] + r[1][0], xz = r[0][2] + r[2][0], yz = r[1][2] + r[2][1];
  const std::array<double, 4> q = most == 0 ? std::array{s / 4, x / s, y / s, z / s} : most == 1 ? std::array{x / s, s / 4, xy / s, xz / s} : most == 2 ? std::array{y / s, xy / s, s / 4, yz / s} : std::array{z / s, xz / s, yz / s, s / 4};
  std::array<float, 4> out;
  for (std::size_t k = 0; k < 4; ++k) out[k] = float(held(q[k], kPlace));
  return out;
}
sim::StiffPose stiff(const Pose& p) { return {three(p.at, kPlace), quaternion(p.turn)}; }
/// How it goes from one pose to another in so many seconds.
sim::StiffSpeed stiff_speed(const Pose& a, const Pose& b, double seconds) {
  return {three(times(less(b.at, a.at), 1 / seconds), kRate), three(times(turned(a.turn, turn_between(a.turn, b.turn)), 1 / seconds), kRate)};
}

/// The same shape told by its numbers, where its points are those of a ball, or of a box or a can along its axes; else as it is.
/// These touch as what they are and not as the faces that they are drawn with.
void told_by_numbers(sim::StiffShape& s) {
  using Kind = sim::StiffShape::Kind;
  std::array<float, 3> low = s.points[0], high = low;
  for (const auto& p : s.points)
    for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
  std::array<float, 3> half;
  for (std::size_t a = 0; a < 3; ++a) half[a] = (high[a] - low[a]) / 2;
  const float size = std::max({half[0], half[1], half[2]}), near = 2e-4f * size;
  for (std::size_t a = 0; a < 3; ++a)
    if (std::abs(high[a] + low[a]) > near) return;  // its middle is elsewhere than its origin
  // How far each face is from the middle, for a solid whose corners are right may lack one.
  double volume = 0;
  for (const auto& f : s.faces) {
    const auto &a = s.points[f[0]], &b = s.points[f[1]], &c = s.points[f[2]];
    volume += (a[0] * (double(b[1]) * c[2] - double(b[2]) * c[1]) + a[1] * (double(b[2]) * c[0] - double(b[0]) * c[2]) + a[2] * (double(b[0]) * c[1] - double(b[1]) * c[0])) / 6;
  }
  const auto all = [&](auto&& holds) { return std::ranges::all_of(s.points, holds); };
  // Every face lies on the outside: on none that goes round a hole through the middle do all three corners.
  const auto outside = [&](auto&& sides) {
    return std::ranges::all_of(s.faces, [&](const auto& f) { return (sides(s.points[f[0]]) & sides(s.points[f[1]]) & sides(s.points[f[2]])) != 0; });
  };
  const auto off = [](float x, float to) { return std::abs(std::abs(x) - to); };
  const auto is = [&](Kind kind, std::array<float, 3> by) { s.kind = kind, s.size = by, s.points.clear(), s.faces.clear(); };
  if (volume > .999 * 8 * half[0] * half[1] * half[2] && all([&](const auto& p) { return off(p[0], half[0]) < near || off(p[1], half[1]) < near || off(p[2], half[2]) < near; }) && outside([&](const auto& p) {
        unsigned on = 0;
        for (std::size_t a = 0; a < 3; ++a) on |= (std::abs(p[a] - half[a]) < near ? 1u : 0) << (2 * a) | (std::abs(p[a] + half[a]) < near ? 2u : 0) << (2 * a);
        return on;
      }))
    return is(Kind::Box, half);
  if (std::abs(half[0] - half[1]) > .01f * size) return;
  if (s.points.size() >= 40 && std::abs(half[0] - half[2]) < .01f * size && volume > .96 * 4.18879 * std::pow(size, 3) && all([&](const auto& p) { return std::abs(std::hypot(p[0], p[1], p[2]) - size) < .002f * size; }))
    return is(Kind::Ball, {size, 0, 0});
  const float r = std::max(half[0], half[1]);
  if (const float straight = half[2] - r; s.points.size() >= 40 && straight > .01f * size && volume > .96 * 3.14159 * r * r * (2 * straight + 4 / 3. * r) &&
                                          all([&](const auto& p) { return std::abs(std::hypot(p[0], p[1], std::max(std::abs(p[2]) - straight, 0.f)) - r) < .002f * size; }))
    return is(Kind::Rod, {r, straight, 0});
  if (s.points.size() >= 32 && volume > .97 * 6.28318 * r * r * half[2] && all([&](const auto& p) { return std::hypot(p[0], p[1]) < 1.002f * r && (off(p[2], half[2]) < near || std::abs(std::hypot(p[0], p[1]) - r) < .002f * r); }) &&
      outside([&](const auto& p) { return (std::abs(std::hypot(p[0], p[1]) - r) < .002f * r ? 1u : 0) | (std::abs(p[2] - half[2]) < near ? 2u : 0) | (std::abs(p[2] + half[2]) < near ? 4u : 0); }))
    return is(Kind::Can, {r, half[2], 0});
}

StiffRun stiff_run(const Setup& u, const S::StiffSolver& solver, BakeRows& told) {
  const S::Bake& b = u.bake;
  if (b.moments() != 1) not_yet("reads the scene at more than the ends of its steps, which is not done yet");
  if (b.settle()) refuse("has things that fall before the scene begins");
  const std::int64_t first = u.moment(0), last = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  const eval::EvaluatedScene begins = u.evaluator.evaluate_as(as_of(b), first);
  const auto in_metres = [&](Mat4 m) {
    for (std::size_t k = 0; k < 15; ++k) m[k] *= k % 4 == 3 ? 1 : b.metres();
    return m;
  };
  // The space that they lie in stands: its turn and its size are not theirs.
  StiffRun out;
  Pose& space = out.space;
  told.unit = b.metres();
  if (b.space() != kNone) {
    const auto p = pose_of(in_metres(begins.nodes[b.space()].world));
    if (!p) not_yet("lies in a space that is stretched, skewed or mirrored");
    space = p->first, told.unit = p->second;
  }
  const auto placed = [&](const Mat4& world) -> std::optional<std::pair<Pose, double>> {  // in that space, in metres
    auto p = pose_of(world);
    if (p) p->first = {after(transposed(space.turn), p->first.turn), turned_back(space.turn, less(p->first.at, space.at))};
    return p;
  };
  const Mat4 into = [&] {
    Mat4 m{};
    const V3 at = turned_back(space.turn, space.at);
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t c = 0; c < 3; ++c) m[4 * c + r] = space.turn[c][r];
      m[12 + r] = -at[r];
    }
    m[15] = 1;
    return m;
  }();

  sim::Stiff& run = out.run;
  run.step = eval::FrameGrid::seconds(b.step()), run.steps = b.steps();
  told.body.resize(b.gives()->size());
  for (std::size_t g = 0; g < told.body.size(); ++g) told.body[g].resize(u.comp.nodes()->Get(b.gives()->Get(std::uint32_t(g)))->kind_as_Table()->rows());

  // The skin of a surface as it is when the run begins.
  const auto skin_at_first = [&](std::uint32_t node) {
    Skin skin = skin_of(u, node);
    const S::Surface& f = *u.comp.nodes()->Get(node)->kind_as_Surface();
    if (skin.at.empty()) points_of(u, Bent{.node = node, .mesh = f.source_as_SampledMesh(), .skin = f.source_as_SkinnedMesh() != nullptr}, Moment{0, 0, 0, false, first, first}, skin.at.emplace_back(), nullptr);
    return skin;
  };
  std::map<std::vector<std::uint8_t>, std::uint32_t> known;  // things that look alike are of one shape
  const auto shape_of = [&](sim::StiffShape s) {
    std::vector<std::uint8_t> key(1, std::uint8_t(s.kind));
    const auto put = [&](const void* p, std::size_t bytes) { key.insert(key.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + bytes); };
    const std::uint64_t many[2]{s.points.size(), s.faces.size()};
    put(&s.cells, sizeof s.cells), put(&s.open, sizeof s.open), put(&s.back, sizeof s.back), put(&s.size, sizeof s.size), put(many, sizeof many), put(s.points.data(), s.points.size() * sizeof s.points[0]), put(s.faces.data(), s.faces.size() * sizeof s.faces[0]);
    const auto [at, fresh] = known.try_emplace(std::move(key), std::uint32_t(run.shapes.size()));
    if (fresh) run.shapes.push_back(std::move(s));
    return at->second;
  };

  // The things that are loose, or will be.
  struct Lead { std::uint32_t body, node, within, thing; Pose at; const float* goes; V3 middle; bool moves = false; };
  std::vector<Lead> leads;
  // Copies: no node leads one of them, and those that are held stay where they begin.
  struct Many { std::vector<std::uint32_t> bodies; std::uint32_t within; bool goes; std::uint32_t until = 0; std::vector<char> there{}; };
  std::vector<Many> many;
  std::set<std::uint32_t> glued;  // pieces that something breaks into: there are many, all unlike, and none is looked at for long
  for (std::uint32_t k = 0; solver.joints() && k < solver.joints()->size(); ++k)
    if (const S::StiffJoint& q = *solver.joints()->Get(k); q.knock() > 0) glued.insert({q.a(), q.b()});
  std::map<std::uint32_t, double> weighs;  // of a shape, how much there is of it
  std::vector<Mat4> own;                   // of each thing, what takes its own space to its body's
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, std::uint32_t>> among;  // of a thing, and of copies the row, which body it is and which thing of the solver's
  for (std::uint32_t k = 0; k < solver.things()->size(); ++k) {
    const S::StiffThing& t = *solver.things()->Get(k);
    const std::string name = called(u.comp, t.within());
    const bool copies = u.comp.nodes()->Get(t.within())->kind_as_Copies() != nullptr;
    const V3 middle = t.middle() ? V3{t.middle()->x(), t.middle()->y(), t.middle()->z()} : V3{};
    sim::StiffShape shape;
    shape.kind = sim::StiffShape::Kind::Mesh;
    std::string open;
    const auto sized = [&](const Mat4& what) {  // as its node sizes and skews it, about its middle, in metres
      const auto &skew = begins.nodes[t.within()][S::PropertyId::Skew], &scale = begins.nodes[t.within()][S::PropertyId::Scale];
      const S::Vec3* size = t.size();
      const V3 by = copies ? size ? V3{size->x(), size->y(), size->z()} : V3{1, 1, 1} : V3{scale[0], scale[1], scale[2]};
      const auto lean = copies ? std::array<double, 4>{} : skew;
      Mat4 m = times({by[0], 0, 0, 0, lean[0] * by[1], by[1], 0, 0, lean[1] * by[2], lean[2] * by[2], by[2], 0, -middle[0], -middle[1], -middle[2], 1}, what);
      for (std::size_t j = 0; j < 15; ++j) m[j] *= j % 4 == 3 ? 1 : told.unit;
      return m;
    };
    Skin rest;  // of all looks that have a rim
    rest.at.emplace_back(), rest.fine = 0;
    int rims = 0;
    const auto add = [&](const sim::ClothBody& q) {
      const std::uint32_t from = std::uint32_t(shape.points.size());
      shape.points.insert(shape.points.end(), q.points.begin(), q.points.end());
      for (const auto& f : q.faces) shape.faces.push_back({from + f[0], from + f[1], from + f[2]});
    };
    own.push_back(sized({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}));
    if (own_clock(u.comp, t.within()) != own_clock(u.comp, as_of(b))) not_yet("has " + name + " among its things, which has a time of its own");
    for (const std::uint32_t look : *t.of()) {
      if (worked_out(u.comp, look)) not_yet("has " + called(u.comp, look) + " as a stiff thing, and that is worked out itself");
      Mat4 m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      for (std::int64_t a = look; a != t.within(); a = u.comp.nodes()->Get(std::uint32_t(a))->parent()) m = times(begins.nodes[std::size_t(a)].local, m);
      m = sized(m);
      std::vector<std::uint32_t> picks;
      const Skin skin = skin_at_first(look);
      const std::array<float, 12> to = rows(m, kPlace);
      const sim::ClothBody q = body_of(called(u.comp, look), skin, to, false, picks);
      if (!q.open) {
        add(q);
        continue;
      }
      open = called(u.comp, look), ++rims;
      const std::uint32_t from = std::uint32_t(rest.at[0].size());
      for (const V3& p : skin.at[0]) rest.at[0].push_back({to[0] * p[0] + to[1] * p[1] + to[2] * p[2] + to[3], to[4] * p[0] + to[5] * p[1] + to[6] * p[2] + to[7], to[8] * p[0] + to[9] * p[1] + to[10] * p[2] + to[11]});
      for (const auto& f : skin.faces) rest.faces.push_back({from + f[0], from + f[1], from + f[2]});
      rest.fine = std::max(rest.fine, skin.fine);
    }
    if (rims > 1 || (rims && glued.contains(t.within()))) {  // sides of one thing, which are closed together
      std::vector<std::uint32_t> picks;
      if (const sim::ClothBody q = body_of(name, rest, rows({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, kPlace), false, picks); !q.open || (glued.contains(t.within()) && shut(q))) add(q);
    }
    if (shape.faces.empty()) refuse("has " + name + " among its things, whose surface (" + open + ") has a rim and no inside, and so no weight: a sheet is cloth or something that others touch; give it a thickness");
    told_by_numbers(shape);
    if (glued.contains(t.within()) && shape.kind == sim::StiffShape::Kind::Mesh) shape.cells = 32;
    const std::uint32_t looks = shape_of(std::move(shape));
    if (!t.masses() && !weighs.count(looks)) {
      try {
        weighs[looks] = sim::stiff_weight(run.shapes[looks]).volume;
      } catch (const std::runtime_error& e) {
        refuse("has " + name + " among its things, which can't be weighed: " + e.what());
      }
    }
    const std::uint32_t count = t.rows()->size();
    const auto numbers = [&](const S::ResourceRef* r, std::size_t each, const char* what) { return r ? singles(u.container, r, each * count, what).data() : nullptr; };
    const float *starts = numbers(t.starts(), 7, "where its things begin"), *goes = numbers(t.goes(), 6, "how fast its things go"), *masses = numbers(t.masses(), 1, "what its things weigh"), *sizes = numbers(t.sizes(), 1, "how large its things are");
    if (starts) many.push_back({.bodies = {}, .within = t.within(), .goes = goes != nullptr});
    for (std::uint32_t j = 0; j < count; ++j) {
      sim::StiffBody one;
      if (sizes) one.size = sizes[j];
      if (!(one.size > 0) || !std::isfinite(one.size)) refuse("has " + name + " among its things, of which copy " + std::to_string(t.rows()->Get(j)) + " has no size");
      one.shape = looks, one.mass = masses ? masses[j] : t.density() * weighs.at(looks) * std::pow(double(one.size), 3);
      if (!(one.mass > 0)) refuse("has " + name + " among its things, which weighs nothing");
      one.friction = float(t.friction()), one.bounce = float(t.bounce()), one.roll = float(t.roll());
      if (goes) one.going = {{goes[6 * j], goes[6 * j + 1], goes[6 * j + 2]}, {goes[6 * j + 3], goes[6 * j + 4], goes[6 * j + 5]}};
      const std::uint32_t body = std::uint32_t(run.bodies.size());
      if (starts) {
        const float* s = starts + 7 * j;
        for (std::size_t a = 0; a < 3; ++a) one.start.place[a] = float(s[a] * told.unit);
        one.start.turn = {s[6], s[3], s[4], s[5]};
        many.back().bodies.push_back(body);
      } else {
        const auto p = placed(in_metres(begins.nodes[t.lead()].world));
        if (!p) not_yet("has " + name + " among its things, which is stretched, skewed or mirrored by what it lies in");
        Lead& l = leads.emplace_back(Lead{body, t.lead(), t.within(), k, p->first, goes ? goes + 6 * j : nullptr, times(middle, told.unit)});
        l.at.at = plus(l.at.at, turned(l.at.turn, l.middle));
        one.start = stiff(l.at);
      }
      told.body[t.to()][t.rows()->Get(j)] = body, among[{t.within(), starts ? t.rows()->Get(j) : kNone}] = {body, k};
      for (const std::uint32_t look : *t.of()) out.of[look].push_back(body);
      if (!starts) out.thing[t.within()] = body;
      else out.copies.insert(t.within());
      for (const float v : one.start.place) told.start.push_back(v);
      for (const std::size_t a : {1, 2, 3, 0}) told.start.push_back(one.start.turn[a]);
      for (const float v : one.going.speed) told.start.push_back(v);
      for (const float v : one.going.spin) told.start.push_back(v);
      run.bodies.push_back(one);
    }
  }
  const std::size_t loose = run.bodies.size();

  // What the scene holds or moves: when the pins hold, then where what they hold is, and what is touched.
  struct Pinned { std::vector<std::uint32_t> bodies; };
  std::vector<Pinned> pins;
  std::vector<std::pair<std::uint32_t, S::PropertyId>> strengths;
  std::vector<const S::BakeBody*> touched;
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakePin* p = r.what_as_BakePin()) {
      Pinned& to = pins.emplace_back();
      strengths.push_back({p->node(), S::PropertyId::Strength});
      const auto& of = told.body[r.to() == kNone ? 0 : r.to()];
      const auto* held = resource<S::RowList>(u.container, p->points())->rows();
      for (std::uint32_t j = 0; held && j < held->size(); ++j) {
        if (held->Get(j) >= of.size()) refuse("has a pin that holds row " + std::to_string(held->Get(j)) + " of " + std::to_string(of.size()));
        to.bodies.push_back(of[held->Get(j)]);
      }
    } else if (const S::BakeBody* q = r.what_as_BakeBody()) {
      touched.push_back(q);
    } else {
      not_yet("reads something that stiff bodies don't: they are pushed by each other, by what they touch and by their weight");
    }
  }
  // Of each body the last step in which it is held; 0: it never is. One that is held just before a step's end goes with it to there.
  // One that isn't seen then, as it isn't on yet or is off again, isn't there. And when it is let go, which may be within the next step.
  std::vector<std::uint32_t> until(loose, 0);
  std::vector<std::int64_t> let_go(loose, first);
  std::vector<std::vector<char>> there(leads.size());
  {
    std::vector<std::uint32_t> withins;
    const std::size_t sizes = strengths.size();
    for (const Lead& l : leads) withins.push_back(l.within), strengths.push_back({l.within, S::PropertyId::Scale});
    for (const Many& m : many) withins.push_back(m.within);
    // What of a thing may move beside it or change its shape, which it was weighed with: these keep their values.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> kept;  // of each of the other values, the part and the thing
    std::vector<std::pair<std::uint32_t, std::uint32_t>> shapes;
    std::vector<std::uint32_t> formulas;
    for (const S::StiffThing* t : *solver.things()) {
      kept.push_back({t->within(), t->within()}), strengths.push_back({t->within(), S::PropertyId::Skew});
      for (const std::uint32_t look : *t->of()) {
        const S::Surface& s = *u.comp.nodes()->Get(look)->kind_as_Surface();
        if (s.bend()) not_yet("has " + called(u.comp, look) + " in " + called(u.comp, t->within()) + ", which a bending of the group that holds it moves point by point, and what is stiff keeps its shape");
        const bool rig = s.source_as_SkinnedMesh() != nullptr;
        if (rig || (s.source_as_ParametricSurface() && !u.evaluator.surface_points_inputs(look, begins).empty())) shapes.push_back({look, t->within()}), formulas.push_back(look);
        if (const S::SampledMesh* m = s.source_as_SampledMesh(); m && m->samples()->size() > 1) not_yet("has " + called(u.comp, look) + " in " + called(u.comp, t->within()) + ", whose points move by themselves, and what is stiff keeps its shape");
        if (look == t->within() || u.evaluator.stands_still(look, std::int32_t(t->within()))) continue;
        for (std::uint32_t a = look; a != t->within(); a = std::uint32_t(u.comp.nodes()->Get(a)->parent()))
          for (const auto id : {S::PropertyId::Translation, S::PropertyId::Rotation, S::PropertyId::Angle, S::PropertyId::Skew, S::PropertyId::Scale}) kept.push_back({a, t->within()}), strengths.push_back({a, id});
      }
    }
    Times when(u.evaluator, {}, strengths, {}, withins, formulas, b);
    when.want(first);
    for (std::uint32_t n = 1; n <= u.last(); ++n) when.want(u.moment(n) - little);
    when.look();
    for (std::uint32_t n = 1; n <= u.last(); ++n) {
      const Seen &s = when[u.moment(n) - little], &at_first = when[first];
      const auto keeps = [&](std::pair<std::uint32_t, std::uint32_t> part, const char* what) {
        not_yet("has " + called(u.comp, part.first) + (part.first == part.second ? "" : " in " + called(u.comp, part.second)) + ", which " + what + " at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s, and what is stiff keeps its shape");
      };
      for (std::size_t k = 0; k < kept.size(); ++k)
        if (const std::size_t v = sizes + leads.size() + k; s.values[v] != at_first.values[v]) keeps(kept[k], kept[k].first == kept[k].second ? "is skewed otherwise" : "moves, turns or grows beside the rest of it");
      for (std::size_t k = 0; k < shapes.size(); ++k)
        if (s.formulas[k] != at_first.formulas[k]) keeps(shapes[k], "changes its shape");
    }
    for (std::size_t k = 0; k < leads.size(); ++k) {
      there[k].push_back(1);
      for (std::uint32_t n = 1; n <= u.last(); ++n) {
        const Seen& s = when[u.moment(n) - little];
        there[k].push_back(s.shown[k]);
        if (s.values[sizes + k] != when[first].values[sizes + k]) not_yet("has " + called(u.comp, leads[k].within) + " among its things, which grows or shrinks at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s, and what is stiff keeps its size");
      }
    }
    for (std::size_t k = 0; k < many.size(); ++k) {
      many[k].there.push_back(1);
      for (std::uint32_t n = 1; n <= u.last(); ++n) many[k].there.push_back(when[u.moment(n) - little].shown[leads.size() + k]);
    }
    // The frames within a step, where that is more than one.
    const std::int64_t frame = u.evaluator.grid().frame_start(1);
    std::vector<std::uint32_t> last_held(pins.size(), 0);
    for (std::size_t p = 0; p < pins.size(); ++p) {
      std::uint32_t& to = last_held[p];
      bool gone = false;
      for (std::uint32_t n = 1; n <= u.last(); ++n) {
        const bool holds = when[u.moment(n) - little].values[p][0] > 0;
        if (holds && gone) not_yet("is taken hold of again at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s, after it was let go");
        gone = gone || !holds;
        if (holds) to = n;
      }
      for (std::int64_t t = u.moment(to) + frame; to < u.last() && t < u.moment(to + 1); t += frame) when.want(t - little);
    }
    when.look();
    for (std::size_t p = 0; p < pins.size(); ++p) {
      const std::uint32_t to = last_held[p];
      std::int64_t gone = u.moment(to);
      for (std::int64_t t = gone + frame; to < u.last() && t < u.moment(to + 1); t += frame)
        if (when[t - little].values[p][0] > 0) gone = t;
      for (const std::uint32_t body : pins[p].bodies)
        if (gone >= let_go[body]) until[body] = to, let_go[body] = gone;
    }
  }
  {  // What leads one may go by where another is, as long as that is held too.
    std::map<std::uint32_t, std::uint32_t> body_of_thing;
    for (const Lead& l : leads) body_of_thing[l.within] = l.body;
    const std::vector<std::vector<eval::LedBy>> others = eval::led_by_others(u.evaluator, u.node);
    for (const Lead& l : leads)
      for (const auto& [other, asked] : others[l.thing])
        if (const std::uint32_t by = body_of_thing.at(other); let_go[by] < let_go[l.body] && let_go[by] <= asked)
          not_yet("has " + called(u.comp, l.within) + " among its things, which is held until " + std::to_string(eval::FrameGrid::seconds(let_go[l.body])) + " s and led by where " + called(u.comp, other) + " is, and that is let go at " +
                  std::to_string(eval::FrameGrid::seconds(let_go[by])) + " s: what is held goes by nothing that falls yet");
  }
  std::vector<std::uint32_t> nodes;
  std::vector<const Lead*> led;
  for (Lead& l : leads) {
    l.moves = !u.evaluator.stands_still(l.node);
    if (l.moves) led.push_back(&l), nodes.push_back(l.node);
  }
  for (Many& m : many) {
    m.until = until[m.bodies.front()];
    if (std::ranges::any_of(m.bodies, [&](std::uint32_t i) { return until[i] != m.until; })) not_yet("has copies of which some are held longer than others; make those a P.Copies of their own");
  }
  if (b.space() != kNone) nodes.push_back(b.space());
  std::vector<std::size_t> asked(touched.size(), kNone);
  std::vector<std::uint32_t> formulas;
  std::vector<std::pair<std::uint32_t, S::PropertyId>> samples;
  for (std::size_t q = 0; q < touched.size(); ++q) {
    nodes.push_back(u.evaluator.copied_by(touched[q]->node()).value_or(touched[q]->node()));  // of what is copied, the space of its copies
    const S::Surface& s = *u.comp.nodes()->Get(touched[q]->node())->kind_as_Surface();
    if (s.source_as_ParametricSurface() || s.source_as_SkinnedMesh()) asked[q] = formulas.size(), formulas.push_back(touched[q]->node());
    if (const S::SampledMesh* m = s.source_as_SampledMesh(); m && m->samples()->size() > 1) asked[q] = samples.size(), samples.push_back({touched[q]->node(), S::PropertyId::SampleTime});
    if (s.source_as_SampledMesh() && worked_out(u.comp, touched[q]->node())) not_yet("touches " + called(u.comp, touched[q]->node()) + ", which is worked out itself; two that act on each other are not done yet");
  }
  Times see(u.evaluator, nodes, samples, {}, {}, formulas, b);
  const bool moves = !led.empty() || !formulas.empty() || !samples.empty() || std::any_of(nodes.begin() + std::ptrdiff_t(led.size()), nodes.end(), [&](std::uint32_t n) { return !u.evaluator.stands_still(n); });
  std::vector<std::size_t> many_of(touched.size(), kNone);
  std::vector<std::uint32_t> copied;
  bool still = true;
  for (std::size_t q = 0; q < touched.size(); ++q)
    if (u.evaluator.copied_by(touched[q]->node())) many_of[q] = copied.size(), copied.push_back(touched[q]->node());
  if (!copied.empty()) {  // whether their copies go their own ways
    Times rows(u.evaluator, {}, {{copied[0], S::PropertyId::Translation}}, {}, {}, {}, b);
    rows.copied(copied);
    for (std::uint32_t n = 0; n <= u.last(); ++n) rows.want(u.moment(n)), rows.want(std::max(first, u.moment(n) - little));
    rows.look();
    still = std::ranges::all_of(rows.all(), [&](const auto& m) { return m.second.copies == rows[first].copies; });
  }
  see.copied(copied);
  see.want(first);
  for (std::uint32_t n = 1; (moves || !still) && n <= u.last(); ++n) see.want(u.moment(n)), see.want(u.moment(n - 1) + little), see.want(u.moment(n) - little);
  for (const Lead* l : led) see.want(let_go[l->body]);
  see.look();
  std::size_t at = led.size();
  if (b.space() != kNone && see.goes(at++, first, last)) not_yet("lies in a space that moves. Let the things lie in the scene itself, and give what they stand on in touches=");

  std::vector<std::size_t> touches;  // of each body behind the loose ones, which of the touched it is of
  double least = 1e300;  // how large the loose ones are at least
  for (std::size_t i = 0; i < loose; ++i) {
    const sim::StiffShape& s = run.shapes[run.bodies[i].shape];
    std::array<double, 3> wide{2. * s.size[0], 2. * s.size[1], 2. * s.size[2]};
    if (s.kind == sim::StiffShape::Kind::Ball) wide = {wide[0], wide[0], wide[0]};
    if (s.kind == sim::StiffShape::Kind::Can || s.kind == sim::StiffShape::Kind::Rod) wide = {wide[0], wide[0], wide[1]};
    if (s.kind == sim::StiffShape::Kind::Mesh)
      for (std::size_t a = 0; a < 3; ++a) {
        const auto [low, high] = std::ranges::minmax(s.points, {}, [&](const auto& p) { return p[a]; });
        wide[a] = double(high[a]) - low[a];
      }
    std::ranges::sort(wide);
    least = std::min(least, wide[1] * run.bodies[i].size);
  }
  struct Row {  // copies in the way, each a body
    struct One { std::uint32_t body; std::array<double, 3> by; V3 middle; double size; };
    std::size_t node = 0;  // the space that they lie in, among those that are looked at
    bool goes = false;
    std::map<std::int64_t, std::vector<eval::SceneEvaluator::Copy>> at;  // the first moment, and those at which any is elsewhere
    std::map<std::uint32_t, One> body;                                  // by row
    std::optional<Pose> pose(const Mat4& m, std::uint32_t row) const {
      const One& o = body.at(row);
      Mat4 k = m;
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t r = 0; r < 3; ++r) k[4 * c + r] /= o.by[c];
      auto p = pose_of(k);
      if (!p || std::abs(p->second - 1) > 1e-5) return std::nullopt;
      p->first.at = plus(p->first.at, turned(p->first.turn, times(o.middle, o.size)));
      return p->first;
    }
  };
  std::vector<Row> rows_of;
  struct Body { std::uint32_t body; std::size_t node; Mat4 back; };
  std::vector<Body> moved;
  struct Bends { std::uint32_t body; std::vector<V3> middles; std::map<std::int64_t, std::vector<Motion>> at; };  // from which body on its pieces are
  std::vector<Bends> bends;
  for (std::size_t q = 0; q < touched.size(); ++q, ++at) {
    const std::uint32_t node = touched[q]->node();
    const std::string name = called(u.comp, node);
    const S::Surface& of = *u.comp.nodes()->Get(node)->kind_as_Surface();
    const auto put = [&](sim::StiffShape s) {  // about its middle, so of its own kind: a table is a box wherever it stands
      std::array<float, 3> low = s.points[0], high = low;
      for (const auto& p : s.points)
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
      sim::StiffBody one;
      for (std::size_t a = 0; a < 3; ++a) one.start.place[a] = (low[a] + high[a]) / 2;
      for (auto& p : s.points)
        for (std::size_t a = 0; a < 3; ++a) p[a] -= one.start.place[a];
      if (!s.open) told_by_numbers(s);
      one.shape = shape_of(std::move(s)), one.friction = float(touched[q]->friction()), one.bounce = float(touched[q]->bounce());
      run.bodies.push_back(one), touches.push_back(q);
      return one.start.place;
    };
    if (u.evaluator.copied_by(node)) {
      if (asked[q] != kNone && (of.source_as_SampledMesh() || std::ranges::any_of(see.all(), [&](const auto& m) { return m.second.formulas[asked[q]] != see[first].formulas[asked[q]]; })))
        not_yet("touches the copies of " + name + ", whose points move by themselves");
      Row& its = rows_of.emplace_back();
      its.node = at;
      std::vector<std::int64_t> when;
      for (const auto& [t, seen] : see.all())
        if (t == first || see[t].copies[many_of[q]] != see[first].copies[many_of[q]]) when.push_back(t);
      for (const std::int64_t t : when) its.at[t];
      const auto scene_at = [&](std::int64_t t) { return u.evaluator.evaluate_as(as_of(b), t, 1); };
      its.at[first] = u.evaluator.copies_of(node, scene_at(first));
      if (double(when.size()) * double(its.at[first].size()) > 3e7) not_yet("touches the copies of " + name + ", so many of which go their own ways for so long that there is no room for it");
      side_by_side(when.size(), [&](std::size_t i) { its.at.at(when[i]) = u.evaluator.copies_of(node, scene_at(when[i])); });
      its.goes = when.size() > 1 || see.goes(at, first, last);
      std::vector<std::uint32_t> picks;
      const sim::ClothBody one = body_of(name, skin_at_first(node), rows(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, kPlace), false, picks);
      std::map<std::array<double, 3>, std::pair<std::uint32_t, V3>> looks;  // by how it is stretched, a shape and where its middle is
      for (const auto& [t, all] : its.at)
        for (const eval::SceneEvaluator::Copy& c : all) {
          if (its.body.contains(c.row)) continue;
          const Mat4 m = times(times(into, see[t].world[at]), c.at);
          std::array<double, 3> by{length({m[0], m[1], m[2]}), length({m[4], m[5], m[6]}), length({m[8], m[9], m[10]})};
          if (!(std::ranges::min(by) > 1e-9)) continue;  // there is nothing of it
          double size = 1;
          if (std::ranges::max(by) - std::ranges::min(by) < 1e-6 * by[0]) size = by[0], by = {1, 1, 1};
          else for (double& k : by) k = held(k, std::ldexp(1., std::ilogb(k) - 22));  // as near for what is thin, whose turn is judged by it
          const auto [look, fresh] = looks.try_emplace(by);
          if (fresh) {
            sim::StiffShape s;
            s.kind = sim::StiffShape::Kind::Mesh, s.points = one.points, s.faces = one.faces, s.open = one.open;
            std::array<double, 3> low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
            for (auto& p : s.points)
              for (std::size_t a = 0; a < 3; ++a) p[a] = float(p[a] * by[a]), low[a] = std::min(low[a], double(p[a])), high[a] = std::max(high[a], double(p[a]));
            V3& mid = look->second.second;
            for (std::size_t a = 0; a < 3; ++a) mid[a] = held((low[a] + high[a]) / 2, kPlace);
            for (auto& p : s.points)
              for (std::size_t a = 0; a < 3; ++a) p[a] = float(p[a] - mid[a]);
            if (!s.open) told_by_numbers(s);
            look->second.first = shape_of(std::move(s));
          }
          sim::StiffBody body;
          body.shape = look->second.first, body.size = float(size), body.friction = float(touched[q]->friction()), body.bounce = float(touched[q]->bounce());
          its.body[c.row] = {std::uint32_t(run.bodies.size()), {size * by[0], size * by[1], size * by[2]}, look->second.second, size};
          const auto p = its.pose(m, c.row);
          if (!p) not_yet("touches the copies of " + name + ", one of which is skewed or mirrored");
          body.start = stiff(*p);
          out.of[node].push_back(std::uint32_t(run.bodies.size()));
          run.bodies.push_back(body), touches.push_back(q);
        }
      if (its.body.empty()) refuse("touches the copies of " + name + ", of which there is none while it runs");
      continue;
    }
    if (asked[q] != kNone && (of.source_as_SampledMesh() || std::ranges::any_of(see.all(), [&](const auto& m) { return m.second.formulas[asked[q]] != see[first].formulas[asked[q]]; }))) {
      InPieces its = in_pieces(u, Bent{.node = node, .mesh = of.source_as_SampledMesh(), .skin = of.source_as_SkinnedMesh() != nullptr, .asked = asked[q]}, see, at, into, least);
      Bends& to = bends.emplace_back(Bends{std::uint32_t(run.bodies.size()), {}, std::move(its.at)});
      std::array<double, 3> low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
      for (const Piece& piece : its.all)
        for (const V3& p : piece.points)
          for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a]);
      const double thick = .015 * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
      for (const Piece& piece : its.all) {
        sim::StiffShape s;
        s.kind = sim::StiffShape::Kind::Mesh, s.open = piece.open, s.back = piece.open ? float(thick) : 0;
        for (const V3& p : piece.points) s.points.push_back(three(p, kPlace));
        s.faces = piece.faces;
        const auto mid = put(std::move(s));
        to.middles.push_back({mid[0], mid[1], mid[2]});
      }
      continue;  // a cloth of the same run meets it as it is, and not as its pieces
    }
    std::vector<std::uint32_t> picks;
    sim::ClothBody skin = body_of(name, skin_at_first(node), rows(times(into, see[first].world[at]), kPlace), false, picks);
    sim::StiffShape s;
    s.kind = sim::StiffShape::Kind::Mesh, s.points = std::move(skin.points), s.faces = std::move(skin.faces), s.open = skin.open;
    const std::uint32_t me = std::uint32_t(run.bodies.size());
    const auto mid = put(std::move(s));
    if (see.goes(at, first, last)) {
      const auto to_first = back(times(into, see[first].world[at]));
      if (!to_first) refuse("touches " + name + ", which has no size when it begins");
      Mat4 shift{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, mid[0], mid[1], mid[2], 1};
      moved.push_back({me, at, times(*to_first, shift)});
    }
    out.of[node].push_back(me);
  }

  // Who holds together.
  std::vector<sim::StiffGlue> glue;
  std::map<std::uint32_t, std::function<double(const V3&)>> skins;  // of a shape that something hangs from, how far a place is from it
  for (std::uint32_t k = 0; solver.joints() && k < solver.joints()->size(); ++k) {
    const S::StiffJoint& q = *solver.joints()->Get(k);
    const auto a = among.find({q.a(), q.a_row()}), b_at = among.find({q.b(), q.b_row()});
    if (a == among.end()) refuse("holds " + called(u.comp, q.a()) + " to something, which is none of its things");
    const auto* const said = resource<S::ColumnData>(u.container, q.places())->singles();
    const std::uint32_t numbers = said ? said->size() : 0, many_places = numbers / 6;
    if (!numbers || numbers % 6) refuse("holds " + called(u.comp, q.a()) + " to something at places that are " + std::to_string(numbers) + " numbers, and it takes six for each");
    const auto places = singles(u.container, q.places(), numbers, "where its things hold together");
    sim::StiffJoint j;
    j.a = a->second.first, j.slack = float(q.slack()), j.most = float(q.bears()), j.slows = float(q.slows()), j.eases = float(q.eases()), j.meets = q.meets();
    const auto at = [](const Mat4& m, const V3& p) { return V3{m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13], m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]}; };
    if (q.way()) {  // square to a break, which a skewed thing's own directions don't stay
      const auto its = back(own[a->second.second]);
      if (!its) refuse("holds " + called(u.comp, q.a()) + " to something, and that has no size");
      const Mat4& m = *its;
      const V3 w{q.way()->x(), q.way()->y(), q.way()->z()}, to{m[0] * w[0] + m[1] * w[1] + m[2] * w[2], m[4] * w[0] + m[5] * w[1] + m[6] * w[2], m[8] * w[0] + m[9] * w[1] + m[10] * w[2]};
      if (const double l = length(to); l > 0) j.way = three(times(to, 1 / l), 1e-9);
    }
    for (std::uint32_t i = 0; i < many_places; ++i) {
      const V3 pa{places[6 * i], places[6 * i + 1], places[6 * i + 2]}, pb{places[6 * i + 3], places[6 * i + 4], places[6 * i + 5]};
      sim::StiffTie t;
      t.a = three(at(own[a->second.second], pa), 1e-9);
      if (q.b() == kNone) {
        t.b = three(times(pb, told.unit), 1e-9);
      } else if (b_at != among.end()) {
        j.b = b_at->second.first, t.b = three(at(own[b_at->second.second], pb), 1e-9);
      } else {  // of what it touches: the body that is nearest to there
        const V3 p = at(times(into, in_metres(begins.nodes[q.b()].world)), pb);
        const auto its_own = [&](const sim::StiffBody& o) {
          const auto& r = o.start.turn;
          const V3 v = less(p, {o.start.place[0], o.start.place[1], o.start.place[2]}), w{-r[1], -r[2], -r[3]};
          const auto over = [](const V3& x, const V3& y) { return V3{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]}; };
          const V3 c = times(over(w, v), 2);
          return times(plus(plus(v, times(c, r[0])), over(w, c)), 1 / double(o.size));
        };
        double best = 1e300;
        for (std::size_t o = loose; o < run.bodies.size() && i == 0; ++o) {
          std::int64_t n = touched[touches[o - loose]]->node();
          while (n >= 0 && n != std::int64_t(q.b())) n = u.comp.nodes()->Get(std::uint32_t(n))->parent();
          if (n < 0) continue;
          const std::uint32_t shape = run.bodies[o].shape;
          auto& far_from = skins[shape];
          if (!far_from) far_from = sim::stiff_far(run.shapes[shape]);
          if (const double far = far_from(its_own(run.bodies[o])) * run.bodies[o].size; far < best) best = far, j.b = std::uint32_t(o);
        }
        if (j.b == sim::StiffJoint::kNoBody) refuse("holds " + called(u.comp, q.a()) + " to " + called(u.comp, q.b()) + ", which is none of its things and nothing that they touch");
        t.b = three(its_own(run.bodies[j.b]), 1e-9);
      }
      j.ties.push_back(t);
    }
    if (q.knock() > 0) glue.push_back({std::uint32_t(run.joints.size()), q.area(), q.knock()});
    run.joints.push_back(std::move(j));
  }
  sim::stiff_glue(run, glue);

  std::vector<sim::StiffGiven> given(u.last() + 1);
  std::vector<sim::StiffPose> left;  // of each body, where what it was told last leaves it
  for (const sim::StiffBody& o : run.bodies) left.push_back(o.start);
  const S::Vec3* const g = b.gravity();
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::StiffGiven& now = given[n];
    now.gravity = g ? three(turned_back(space.turn, {g->x(), g->y(), g->z()}), kPlace) : std::array<float, 3>{};
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    const double beside = eval::FrameGrid::seconds(little);
    const auto leads_it = [&](std::uint32_t body, auto&& pose) {
      sim::StiffLed l;
      l.body = body, l.how = sim::StiffLed::How::Led;
      const Pose a = pose(t0), a1 = pose(t0 + little), c0 = pose(t1 - little), c = pose(t1);
      l.at0 = stiff(a), l.at1 = stiff(c), l.going0 = stiff_speed(a, a1, beside), l.going1 = stiff_speed(c0, c, beside);
      const auto far = [](const sim::StiffSpeed& s) { return double(std::hypot(s.speed[0], s.speed[1], s.speed[2]) + std::hypot(s.spin[0], s.spin[1], s.spin[2])); };
      const double whole = length(less(c.at, a.at)) + length(turn_between(a.turn, c.turn)), begins_at = far(l.going0) * run.step, ends_at = far(l.going1) * run.step;
      const bool leaps0 = leaps(begins_at, whole, ends_at), leaps1 = leaps(ends_at, whole, begins_at);
      if (leaps0) l.going0 = {};
      if (leaps1) l.going1 = {};
      if (leaps0 || leaps1) l.at0 = l.at1;  // what leaps is there at once, and pushes nothing on its way
      for (const auto& v : {l.at0.place, l.at1.place, l.going0.speed, l.going0.spin, l.going1.speed, l.going1.spin})
        for (const float x : v)
          if (!std::isfinite(x)) refuse("is led by, or touches, something that is nowhere at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
      now.led.push_back(l);
    };
    for (std::size_t j = 0, k = 0; j < leads.size(); ++j) {  // k: which of those that are looked at
      const Lead& l = leads[j];
      const bool looked = k < led.size() && led[k] == &l;
      const std::size_t at = looked ? k++ : 0;
      const auto pose = [&](std::int64_t t) {
        if (!looked) return l.at;
        auto p = placed(see[t].world[at]);
        if (!p) not_yet("has " + called(u.comp, l.within) + " among its things, which is stretched, skewed or mirrored at " + std::to_string(eval::FrameGrid::seconds(t)) + " s");
        p->first.at = plus(p->first.at, turned(p->first.turn, l.middle));
        return p->first;
      };
      const std::uint32_t held_until = until[l.body];
      if (l.moves && n > held_until && !alike(see[t1].world[at], see[let_go[l.body]].world[at]))
        refuse("has " + called(u.comp, l.within) + " among its things, which is loose from " + std::to_string(eval::FrameGrid::seconds(let_go[l.body])) + " s on and is moved by hand at " +
               std::to_string(eval::FrameGrid::seconds(t1)) + " s: move it before it is let go, or let it be held until then (held=)");
      const auto to_body = [&](sim::StiffLed::How how) {
        sim::StiffLed t;
        t.body = l.body, t.how = how;
        if (how == sim::StiffLed::How::Thrown) t.at0 = t.at1 = stiff(pose(t0)), t.going0 = run.bodies[l.body].going;
        now.led.push_back(t);
      };
      if (!there[j][n]) to_body(sim::StiffLed::How::Away);
      else if (n <= held_until) leads_it(l.body, pose);
      else if (!there[j][n - 1] || (n == held_until + 1 && n > 1 && l.goes)) to_body(sim::StiffLed::How::Thrown);
    }
    for (const Body& q : moved)
      leads_it(q.body, [&](std::int64_t t) {
        const auto p = pose_of(times(times(into, see[t].world[q.node]), q.back));
        if (!p || std::abs(p->second - 1) > 1e-6) not_yet("touches " + called(u.comp, nodes[q.node]) + ", which grows, shrinks or is stretched at " + std::to_string(eval::FrameGrid::seconds(t)) + " s; what is moved and turned is worked out");
        return p->first;
      });
    for (const Row& its : rows_of) {
      if (!its.goes) continue;
      const auto all = [&](std::int64_t t) -> const auto& { const auto found = its.at.find(t); return found == its.at.end() ? its.at.at(first) : found->second; };
      const auto one = [&](std::int64_t t, std::uint32_t row) -> std::optional<Pose> {
        const auto& copies = all(t);
        const auto c = std::ranges::lower_bound(copies, row, {}, &eval::SceneEvaluator::Copy::row);
        if (c == copies.end() || c->row != row) return std::nullopt;
        const auto p = its.pose(times(times(into, see[t].world[its.node]), c->at), row);
        if (!p) not_yet("touches copies of which one grows, shrinks or is stretched at " + std::to_string(eval::FrameGrid::seconds(t)) + " s; what is moved and turned is worked out");
        return p;
      };
      for (const auto& [row, its_body] : its.body) {
        const auto ends = one(t1, row);
        if (!ends) now.led.push_back({.body = its_body.body, .how = sim::StiffLed::How::Away});
        else leads_it(its_body.body, [&, r = row](std::int64_t t) { return one(t, r).value_or(*ends); });
      }
    }
    for (const Bends& q : bends)
      for (std::uint32_t k = 0; k < q.middles.size(); ++k)
        leads_it(q.body + k, [&](std::int64_t t) {
          const Motion& m = q.at.at(t)[k];
          return Pose{m.turn, m(q.middles[k])};
        });
    std::erase_if(now.led, [&](const sim::StiffLed& l) {  // what stands where it began, and is there, needs no word
      return l.body >= loose && l.how == sim::StiffLed::How::Led && l.at0 == run.bodies[l.body].start && l.at0 == left[l.body] && l.at1 == l.at0 && l.going0 == sim::StiffSpeed{} && l.going1 == sim::StiffSpeed{};
    });
    for (const sim::StiffLed& l : now.led)
      if (l.how == sim::StiffLed::How::Led) left[l.body] = l.at1;
    std::ranges::sort(now.led, {}, &sim::StiffLed::body);
  }
  std::erase_if(many, [&](const Many& m) { return m.until == 0 && std::ranges::count(m.there, 1) == std::ptrdiff_t(m.there.size()); });
  struct Copied { sim::StiffLed stands, thrown; };  // what each of those is told, whichever step it is
  std::vector<std::vector<Copied>> of_many;
  for (const Many& m : many) {
    std::vector<Copied>& to = of_many.emplace_back();
    for (const std::uint32_t i : m.bodies) {
      Copied& c = to.emplace_back();
      c.stands.body = c.thrown.body = i, c.stands.how = sim::StiffLed::How::Led, c.thrown.how = sim::StiffLed::How::Thrown;
      c.stands.at0 = c.stands.at1 = c.thrown.at0 = c.thrown.at1 = run.bodies[i].start, c.thrown.going0 = run.bodies[i].going;
    }
    if (m.until) for (const std::uint32_t i : m.bodies) run.bodies[i].going = {};
  }
  for (const Lead& l : leads)
    if (until[l.body]) run.bodies[l.body].going = {};  // it goes as it is led
  std::vector<std::string>& names = out.names;
  names.resize(run.bodies.size());
  for (const S::StiffThing* t : *solver.things())
    for (const std::uint32_t row : *t->rows()) names[told.body[t->to()][row]] = called(u.comp, t->within()) + " at line " + std::to_string(line_of(u.comp, t->within())) + (t->rows()->size() > 1 ? ", copy " + std::to_string(row) : "");
  for (std::size_t q = 0; q < touches.size(); ++q) names[loose + q] = called(u.comp, touched[touches[q]]->node()) + " at line " + std::to_string(line_of(u.comp, touched[touches[q]]->node()));
  out.given = [given = std::move(given), many = std::move(many), of_many = std::move(of_many)](std::uint32_t n) {
    sim::StiffGiven now = given.at(n);
    for (std::size_t k = 0; k < many.size(); ++k) {
      const Many& m = many[k];
      const bool away = !m.there[n], held = n <= m.until;
      if (!away && !held && m.there[n - 1] && !(n == m.until + 1 && n > 1 && m.goes)) continue;
      for (const Copied& c : of_many[k]) {
        sim::StiffLed& l = now.led.emplace_back(!away && !held ? c.thrown : c.stands);
        if (away) l = {.body = l.body, .how = sim::StiffLed::How::Away};
      }
    }
    std::ranges::sort(now.led, {}, &sim::StiffLed::body);
    return now;
  };
  return out;
}
/// Which of them reach into each other where they begin.
std::string overlaps_of(const std::vector<sim::StiffOverlap>& all, const std::vector<std::string>& names) {
  std::string overlaps;
  std::vector<sim::StiffOverlap> into_each_other;  // of one that goes in pieces, once
  for (const sim::StiffOverlap& o : all) {
    const auto same = std::ranges::find_if(into_each_other, [&](const sim::StiffOverlap& k) { return k.a == o.a && names[k.b] == names[o.b]; });
    if (same == into_each_other.end()) into_each_other.push_back(o);
    else if (o.deep > same->deep) *same = o;
  }
  for (std::size_t k = 0; k < into_each_other.size() && k < 4; ++k) {
    char deep[32];
    std::snprintf(deep, sizeof deep, "%.3g mm", 1000 * into_each_other[k].deep);
    overlaps += (k ? "; " : "") + names[into_each_other[k].a] + " (" + std::to_string(into_each_other[k].a) + ") and " + names[into_each_other[k].b] + " (" + std::to_string(into_each_other[k].b) + ") by " + deep;
  }
  if (into_each_other.size() > 4) overlaps += "; and " + std::to_string(into_each_other.size() - 4) + " pairs more";
  return overlaps;
}

/// Puts samples of a table's four columns into the package, 64 moments a piece, as a table is loaded in pieces. `of`: the bodies' numbers at a moment.
void put_rows(ir::PackageBuild& build, S::TableT& table, const std::vector<std::uint32_t>& body, double unit, std::uint32_t count, const std::function<std::vector<float>(std::uint32_t)>& of) {
  constexpr std::array<std::pair<std::size_t, std::size_t>, 4> kColumns{{{0, 3}, {3, 4}, {7, 3}, {10, 3}}};
  constexpr std::uint32_t kPiece = 64;
  table.samples.clear();
  for (std::uint32_t from = 0; from < count; from += kPiece) {
    const std::uint32_t many = std::min(kPiece, count - from);
    std::array<std::vector<float>, 4> values;
    for (std::size_t c = 0; c < 4; ++c) values[c].reserve(std::size_t(many) * body.size() * kColumns[c].second);
    for (std::uint32_t n = from; n < from + many; ++n) {
      const std::vector<float> all = of(n);
      for (std::size_t c = 0; c < 4; ++c)
        for (const std::uint32_t i : body)
          for (std::size_t k = 0; k < kColumns[c].second; ++k) {
            const float v = all.at(kNumbers * i + kColumns[c].first + k);
            values[c].push_back(c % 2 == 0 && unit != 1 ? float(v / unit) : v);
          }
    }
    auto piece = std::make_unique<S::TableSamplesT>();
    piece->count = many;
    for (const std::vector<float>& v : values) {
      flatbuffers::FlatBufferBuilder fbb(4 * v.size() + 64);
      fbb.Finish(S::CreateColumnDataDirect(fbb, &v));
      piece->values.push_back(S::ResourceRef(build.add_resource({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()})));
    }
    table.samples.push_back(std::move(piece));
  }
}

/// Of a run that gives a part of a sea: how high that stands is no shape.
void top_of(BakeRun& run, const S::Bake& b) {
  const S::LiquidSolver* liquid = b.solver_as_LiquidSolver();
  if (!liquid || !liquid->sea()) return;
  run.top = liquid->sea()->top();
  std::erase(run.shapes, run.top);
}
/// Puts how high it stands, moment after moment, into the package, in pieces as above.
void put_top(ir::PackageBuild& build, S::SampledFieldT& field, std::uint32_t count, const std::function<std::vector<float>(std::uint32_t)>& of) {
  std::size_t places = 3;
  for (const auto& a : field.axes) places *= a->count;
  constexpr std::uint32_t kPiece = 64;
  field.samples.clear();
  for (std::uint32_t from = 0; from < count; from += kPiece) {
    auto piece = std::make_unique<S::TableSamplesT>();
    piece->count = std::min(kPiece, count - from);
    std::vector<float> all;
    all.reserve(places * piece->count);
    for (std::uint32_t n = from; n < from + piece->count; ++n) {
      const std::vector<float> one = of(n);
      if (one.size() != places) throw std::runtime_error("how high its sample " + std::to_string(n) + " stands is said over " + std::to_string(one.size() / 3) + " places, and its field has " + std::to_string(places / 3));
      all.insert(all.end(), one.begin(), one.end());
    }
    flatbuffers::FlatBufferBuilder fbb(4 * all.size() + 64);
    fbb.Finish(S::CreateColumnDataDirect(fbb, &all));
    piece->values.push_back(S::ResourceRef(build.add_resource({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()})));
    field.samples.push_back(std::move(piece));
  }
}

// Every place in a package that names a blob by its number (package.fbs, "an index into ScenePackage.blobs").
template <class F>
void each_blob(S::ScenePackageT& p, F&& f) {
  const auto file = [&](std::unique_ptr<S::ClipFileT>& c) { if (c) f(c->blob); };
  for (auto& n : p.composition->nodes) {
    if (S::SurfaceT* s = n->kind.AsSurface())
      if (S::SampledMeshT* m = s->source.AsSampledMesh())
        for (auto& k : m->samples) {
          f(k->points);
          if (k->mesh != kNone) f(k->mesh);
        }
    if (S::DensityT* a = n->kind.AsDensity(); a && a->gas)
      for (auto& k : a->gas->samples) f(k->bricks);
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

bool bake_runs(const S::ScenePackage& package, const ir::Container& container, const eval::SceneEvaluator& evaluator, const ir::Blobs& blobs, ir::Diagnostics& d, std::vector<BakeRun>& out) {
  const S::Composition& comp = *package.composition();
  bool ok = true;
  for (std::uint32_t i = 0; comp.nodes() && i < comp.nodes()->size(); ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    const S::Bake* b = n.kind_as_Bake();
    if (!b) continue;
    std::uint32_t at = i;  // what is spoken of
    try {
      if (b->with() != kNone) continue;  // it is in that one's run
      BakeRun run;
      run.state = {i, called(comp, b->gives()->Get(0)), 0, b->steps() + 1, b->settle(), b->begin(), b->step()};
      run.bakes = {i}, run.as_of = as_of(*b);
      const S::StiffSolver* const stiff = b->solver_as_StiffSolver();
      if (stiff) run.rows.tables.assign(b->gives()->begin(), b->gives()->end());
      else run.shapes.assign(b->gives()->begin(), b->gives()->end());
      top_of(run, *b);
      run.state.own_time = own_clock(comp, run.as_of) >= 0;
      const Setup u{comp, container, evaluator, blobs, *b, i};
      if (const S::ClothSolver* cloth = b->solver_as_ClothSolver()) {
        ClothRun its = cloth_run(u, *cloth, nullptr);
        run.plan = sim::cloth_plan(std::move(its.cloth), std::move(its.given), std::move(its.points));
      } else if (const S::GasSolver* gas = b->solver_as_GasSolver()) run.plan = gas_run(u, *gas);
      else if (const S::LiquidSolver* liquid = b->solver_as_LiquidSolver()) {
        LiquidRun its = liquid_run(u, *liquid, nullptr);
        run.plan = sim::liquid_plan(std::move(its.liquid), std::move(its.given));
      }
      else if (stiff) {
        StiffRun its = stiff_run(u, *stiff, run.rows);
        for (std::uint32_t k = 0; k < comp.nodes()->size(); ++k)
          if (const S::Bake* c = comp.nodes()->Get(k)->kind_as_Bake(); c && c->with() == i) run.bakes.push_back(k);
        std::vector<sim::StiffOverlap> overlaps;
        if (run.bakes.size() > 2) not_yet("meets several cloths or liquids, and in one run there is one of them yet: sew the cloths into one, or let the others be without these things");
        if (run.bakes.size() == 2) {
          at = run.bakes[1];
          const S::Bake& c = *comp.nodes()->Get(at)->kind_as_Bake();
          if (own_clock(comp, as_of(c)) != own_clock(comp, run.as_of)) not_yet("has another time of its own than the loose things that it meets");
          const Setup v{comp, container, evaluator, blobs, c, at};
          run.shapes.assign(c.gives()->begin(), c.gives()->end());
          top_of(run, c);
          run.state.called = called(comp, run.shapes[0]) + " with " + run.state.called;
          if (const S::LiquidSolver* liquid = c.solver_as_LiquidSolver()) {
            LiquidRun water = liquid_run(v, *liquid, &its);
            at = i, run.rows.sample = run.top == kNone ? 2 : 5;  // behind its points and its faces, of a part of a sea both twice, and how high that stands
            run.plan = sim::afloat_plan({std::move(water.liquid), std::move(its.run), std::move(water.floats)}, std::move(water.given), std::move(its.given), &overlaps);
          } else {
            ClothRun cloth = cloth_run(v, *c.solver_as_ClothSolver(), &its);
            at = i, run.rows.sample = 1;
            run.plan = sim::together_plan({std::move(cloth.cloth), std::move(its.run), std::move(cloth.meets)}, std::move(cloth.given), std::move(its.given), std::move(cloth.points), &overlaps);
          }
        } else {
          run.plan = sim::stiff_plan(std::move(its.run), std::move(its.given), &overlaps);
        }
        if (!overlaps.empty()) d.add(ir::code("BAKE_OVERLAP"), "where they begin, some things of P.Loose reach into each other: " + overlaps_of(overlaps, its.names)).node_id = n.id();
      }
      else not_yet("has a solver that there is not");
      run.names = std::make_unique<const sim::Names>(*run.plan);
      out.push_back(std::move(run));
    } catch (const std::runtime_error& e) {
      const auto* refused = dynamic_cast<const Refused*>(&e);
      ir::Diagnostic& x = d.add(refused ? refused->code : ir::code("BAKE_INVALID"), called(comp, comp.nodes()->Get(at)->kind_as_Bake()->gives()->Get(0)) + (refused ? " " : ": ") + e.what());
      x.node_id = comp.nodes()->Get(at)->id();
      if (const auto* p = comp.nodes()->Get(at)->provenance()) {
        if (p->file()) x.file = p->file()->str();
        x.line = p->line();
      }
      ok = false;
    }
  }
  return ok;
}

std::int64_t own_until(const eval::SceneEvaluator& e, const S::Composition& c, std::uint32_t node, std::int64_t flicks) {
  if (own_clock(c, node) < 0) return flicks;
  std::int64_t last = 0;
  for (std::int64_t k = 0; k <= e.duration() && e.grid().frame_start(k) <= flicks; ++k) last = std::max(last, e.time_of(node, e.evaluate(e.grid().frame_start(k))));
  return last;
}

std::unique_ptr<sim::List> list_of(const std::filesystem::path& root, const ir::Hash& start, const S::Node& n, const std::string& called, ir::Diagnostics& d) {
  try {
    return std::make_unique<sim::List>(root, start);
  } catch (const std::runtime_error& e) {
    ir::Diagnostic& x = d.add(ir::code("BAKE_FAILED"), "what there is of " + called + " can't be known: " + e.what());
    x.node_id = n.id();
    return nullptr;
  }
}

bool bakes_stage(ir::PackageBuild& build, const std::filesystem::path& root, ir::Diagnostics& d, std::vector<BakeState>* states) {
  {
    const auto* nodes = build.view().composition()->nodes();
    if (!nodes || std::ranges::none_of(*nodes, [](const S::Node* n) { return n->kind_as_Bake() != nullptr; })) return true;
  }
  std::vector<std::uint32_t> to_the_end;
  {  // a run without a number of steps goes on to the scene's end
    S::ScenePackageT& object = build.object();
    const auto& timing = object.composition->timing;
    const std::int64_t frames = timing && object.baked && timing->root < object.baked->solved.size() ? object.baked->solved[timing->root].end() : 0;
    for (std::uint32_t i = 0; i < object.composition->nodes.size(); ++i)
      if (S::BakeT* b = object.composition->nodes[i]->kind.AsBake(); b && b->steps == 0) {
        to_the_end.push_back(i);
        const eval::FrameGrid grid(object.frame_rate->num(), object.frame_rate->den());
        const std::int64_t left = grid.frame_start(frames) - b->begin;
        b->steps = std::uint32_t(std::max<std::int64_t>(left / b->step + (left % b->step > 0), 0));
      }
  }
  std::optional<ir::Container> container;
  std::optional<eval::SceneEvaluator> evaluator;
  std::optional<ir::BuiltPackage> so_far;
  const auto open = [&] {
    evaluator.reset(), container.reset();
    if (!(so_far = build.closed_so_far(d)) || !(container = ir::parse_container(so_far->file, ir::Verify::Structure, d))) return false;
    container->verified = ir::Verify::Full;  // its hashes were computed from these bytes just now
    evaluator = eval::SceneEvaluator::create(*container, d);
    return evaluator.has_value();
  };
  if (!open()) return false;
  if (!to_the_end.empty()) {  // in a time of its own the scene's end is another
    bool other = false;
    for (const std::uint32_t i : to_the_end) {
      S::BakeT& b = *build.object().composition->nodes[i]->kind.AsBake();
      if (b.gives.empty() || b.gives[0] >= build.object().composition->nodes.size()) continue;  // which the checks say
      const S::Composition& comp = *container->package()->composition();
      const std::int64_t left = own_until(*evaluator, comp, as_of(*comp.nodes()->Get(i)->kind_as_Bake()), evaluator->grid().frame_start(evaluator->duration())) - b.begin;
      const std::uint32_t steps = std::uint32_t(std::max<std::int64_t>(left / b.step + (left % b.step > 0), 0));
      other |= steps != b.steps, b.steps = steps;
    }
    if (other && !open()) return false;
  }
  const std::shared_ptr<const ir::Blobs> blobs = blobs_at(root);
  std::vector<BakeRun> runs;
  if (!evaluator || !bake_runs(*container->package(), *container, *evaluator, *blobs, d, runs)) return false;

  S::ScenePackageT& object = build.object();
  using Key = std::array<std::uint8_t, 32>;
  const auto digest = [](const S::BlobT& b) { Key k{}; std::ranges::copy(*b.digest->bytes(), k.begin()); return k; };
  std::map<Key, std::uint32_t> known;
  for (std::uint32_t i = 0; i < object.blobs.size(); ++i) known[digest(*object.blobs[i])] = i;
  bool grown = false;
  for (BakeRun& run : runs) {
    const ir::Hash& start = run.names->names[0];
    for (const std::uint32_t i : run.bakes) object.composition->nodes[i]->kind.AsBake()->run = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(start.bytes));
    const auto table = [&](std::size_t g) -> S::TableT& { return *object.composition->nodes[run.rows.tables[g]]->kind.AsTable(); };
    for (std::size_t g = 0; g < run.rows.body.size(); ++g) put_rows(build, table(g), run.rows.body[g], run.rows.unit, 1, [&](std::uint32_t) { return run.rows.start; });
    if (root.empty()) continue;  // the blob stage says what is missing then
    const std::unique_ptr<const sim::List> kept = list_of(root, start, *container->package()->composition()->nodes()->Get(run.state.node), run.state.called, d);
    if (!kept) return false;
    const sim::List& list = *kept;
    const std::uint32_t reach = list.reach(*run.names), first = run.plan->settle;
    run.state.before = first - std::min(reach, first);
    if (reach <= first) continue;
    run.state.done = reach - first;
    for (const std::uint32_t i : run.bakes) object.composition->nodes[i]->kind.AsBake()->done = run.state.done;
    if (!run.rows.body.empty()) {
      try {
        for (std::size_t g = 0; g < run.rows.body.size(); ++g)
          put_rows(build, table(g), run.rows.body[g], run.rows.unit, run.state.done, [&](std::uint32_t n) {
            const ir::Blobs::Held file = blobs->open(ir::Hash{list.find(run.names->names[first + n])->samples.at(run.rows.sample).digest});
            if (file.bytes.size() < run.rows.start.size() * sizeof(float)) throw std::runtime_error("sample " + std::to_string(n) + " of " + run.state.called + " is of fewer things than there are");
            std::vector<float> all(run.rows.start.size());
            std::memcpy(all.data(), file.bytes.data(), all.size() * sizeof(float));
            return all;
          });
      } catch (const std::runtime_error& e) {
        d.add(ir::code("LOCK_BLOB_MISSING"), "what was worked out of " + run.state.called + " can't be read: " + e.what()).node_id = container->package()->composition()->nodes()->Get(run.state.node)->id();
        return false;
      }
    }
    if (run.top != kNone) {
      try {
        put_top(build, *object.composition->nodes[run.top]->kind.AsSampledField(), run.state.done, [&](std::uint32_t n) {
          const ir::Blobs::Held file = blobs->open(ir::Hash{list.find(run.names->names[first + n])->samples.at(4).digest});
          flatbuffers::Verifier sound(file.bytes.data(), file.bytes.size());
          if (!sound.VerifyBuffer<S::ColumnData>(nullptr)) throw std::runtime_error("sample " + std::to_string(n) + " is not what was worked out");
          const auto* v = flatbuffers::GetRoot<S::ColumnData>(file.bytes.data())->singles();
          return v ? std::vector<float>(v->begin(), v->end()) : std::vector<float>{};
        });
      } catch (const std::runtime_error& e) {
        d.add(ir::code("LOCK_BLOB_MISSING"), "what was worked out of " + run.state.called + " can't be read: " + e.what()).node_id = container->package()->composition()->nodes()->Get(run.state.node)->id();
        return false;
      }
    }
    for (std::size_t g = 0; g < run.shapes.size(); ++g) {
      S::NodeT& to = *object.composition->nodes[run.shapes[g]];
      S::SampledMeshT* mesh = to.kind.AsSurface() ? to.kind.AsSurface()->source.AsSampledMesh() : nullptr;
      S::GasOfT* gas = mesh ? nullptr : to.kind.AsDensity()->gas.get();
      if (mesh) mesh->samples.clear();
      else gas->samples.clear();
      std::array<float, 3> least{}, most{};
      bool some = false;
      for (std::uint32_t n = first; n < reach; ++n) {
        const bool own = mesh && !mesh->mesh;  // a liquid's: its faces come beside its points
        const sim::Entry::Sample& s = list.find(run.names->names[n])->samples.at(own ? 2 * g : g);
        const auto named = [&](const sim::Entry::Sample& of, const char* role) {
          const auto [at, fresh] = known.try_emplace(of.digest, std::uint32_t(object.blobs.size()));
          if (fresh) {
            auto blob = std::make_unique<S::BlobT>();
            blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(of.digest));
            blob->size = of.size, blob->role = role;
            object.blobs.push_back(std::move(blob)), grown = true;
          }
          return at->second;
        };
        const std::uint32_t at = named(s, mesh ? "shape" : "field");
        const auto vec = [](const std::array<float, 3>& v) { return std::make_unique<S::Vec3>(v[0], v[1], v[2]); };
        if (mesh) {
          auto sample = std::make_unique<S::ShapeSampleT>();
          sample->points = at, sample->low = vec(s.low), sample->high = vec(s.high), sample->fastest = vec(s.fastest);
          if (own) {
            const sim::Entry::Sample& faces = list.find(run.names->names[n])->samples.at(2 * g + 1);
            sample->mesh = named(faces, "faces");
            try {
              const ir::Blobs::Held held = blobs->open(ir::Hash{faces.digest}, false);
              flatbuffers::Verifier sound(held.bytes.data(), held.bytes.size());
              if (held.bytes.size() != faces.size || !sound.VerifyBuffer<S::ShapeMesh>(nullptr)) throw std::runtime_error("its faces are not what was worked out");
              const auto* m = flatbuffers::GetRoot<S::ShapeMesh>(held.bytes.data());
              if (!m->indices() || m->indices()->size() < 3) throw std::runtime_error("its faces are none");
              sample->count = m->points(), sample->triangles = m->indices()->size() / 3;
            } catch (const std::runtime_error& e) {
              d.add(ir::code("LOCK_BLOB_MISSING"), "a moment of " + run.state.called + " can't be read: " + e.what()).node_id = to.id;
              return false;
            }
          }
          mesh->samples.push_back(std::move(sample));
          continue;
        }
        auto sample = std::make_unique<S::GasMomentT>();
        sample->bricks = at, sample->fastest = vec(s.fastest);
        try {
          const ir::Blobs::Held file = blobs->open(ir::Hash{s.digest}, false);
          std::string why;
          if (const auto head = ir::field_head(file.bytes.first(std::min(file.bytes.size(), sizeof(ir::FieldHead))), file.bytes.size(), why)) sample->cell = head->cell, sample->thickest = head->most[0] * head->factor[0];
        } catch (const std::runtime_error& e) {
          d.add(ir::code("LOCK_BLOB_MISSING"), "a moment of " + run.state.called + " can't be read: " + e.what()).node_id = to.id;
          return false;
        }
        if (s.low[0] < s.high[0]) {
          sample->low = vec(s.low), sample->high = vec(s.high);
          for (std::size_t a = 0; a < 3; ++a) least[a] = some ? std::min(least[a], s.low[a]) : s.low[a], most[a] = some ? std::max(most[a], s.high[a]) : s.high[a];
          some = true;
        }
        gas->samples.push_back(std::move(sample));
      }
      if (gas) gas->low = some ? std::make_unique<S::Vec3>(least[0], least[1], least[2]) : nullptr, gas->high = some ? std::make_unique<S::Vec3>(most[0], most[1], most[2]) : nullptr;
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
  if (std::ranges::any_of(runs, [](const BakeRun& run) { return run.state.done > 0; }) && !ir::follow_runs(build, d)) return false;
  if (states)
    for (const BakeRun& run : runs) states->push_back(run.state);
  return true;
}

}  // namespace palladion::daemon::jobs::detail
