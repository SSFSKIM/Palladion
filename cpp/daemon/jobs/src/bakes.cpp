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

V3 through(const Mat4& m, const V3& v, double w) {  // a place (w = 1) or a way (0)
  V3 out;
  for (int r = 0; r < 3; ++r) out[r] = m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] + m[12 + r] * w;
  return out;
}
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
bool rigid(const Mat4& m) {
  for (int a = 0; a < 3; ++a)
    for (int b = a; b < 3; ++b) {
      const double dot = m[4 * a] * m[4 * b] + m[4 * a + 1] * m[4 * b + 1] + m[4 * a + 2] * m[4 * b + 2];
      if (!(std::abs(dot - (a == b)) < 1e-6)) return false;
    }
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
};
class Times {
 public:
  Times(const eval::SceneEvaluator& e, std::vector<std::uint32_t> nodes, std::vector<std::pair<std::uint32_t, S::PropertyId>> values)
      : e_(e), nodes_(std::move(nodes)), values_(std::move(values)) {}
  void want(std::int64_t t) { at_.try_emplace(t); }
  void look() {
    std::vector<std::pair<const std::int64_t, Seen>*> all;
    for (auto& entry : at_) all.push_back(&entry);
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
      for (std::size_t i; (i = next.fetch_add(1)) < all.size();) {
        const eval::EvaluatedScene s = e_.evaluate(all[i]->first);
        for (const std::uint32_t n : nodes_) all[i]->second.world.push_back(s.nodes[n].world);
        for (const auto& [n, p] : values_) all[i]->second.values.push_back(s.nodes[n][p]);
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
  std::vector<std::uint32_t> nodes, winds, pins;
  std::vector<std::pair<std::uint32_t, S::PropertyId>> values;
  const std::int32_t space = b.space() == kNone ? -1 : 0;
  if (space == 0) nodes.push_back(b.space());
  std::vector<std::int32_t> with;  // of each pin, among `nodes`: -1 the space itself
  for (std::uint32_t k = 0; b.reads() && k < b.reads()->size(); ++k) {
    const S::BakeRead& r = *b.reads()->Get(k);
    if (const S::BakeWind* w = r.what_as_BakeWind()) {
      winds.push_back(w->node());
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
  if (winds.size() > 4) not_yet("is in " + std::to_string(winds.size()) + " winds at once; there may be four");
  const std::size_t first_pin = 2 * winds.size();
  for (const std::uint32_t w : winds) values.push_back({w, S::PropertyId::Velocity}), values.push_back({w, S::PropertyId::Gusts});
  for (const std::uint32_t p : pins) values.push_back({p, S::PropertyId::Strength}), values.push_back({p, S::PropertyId::Slack});

  Times see(u.evaluator, nodes, values);
  const std::int64_t before = u.moment(0), after = u.moment(u.last()), little = std::max<std::int64_t>(b.step() / 64, 1);
  const bool moved = std::ranges::any_of(with, [](std::int32_t w) { return w >= 0; });
  for (std::uint32_t n = 0; n <= u.last(); ++n) {
    see.want(u.moment(n));
    if (moved && n < u.last()) see.want(u.moment(n) + little);  // how fast it goes where a step begins, and where it ends
    if (moved && n > 0) see.want(u.moment(n) - little);
  }
  // How far the air of a wind has gone since the scene began is added up frame by frame, whatever a run's own steps are.
  const eval::FrameGrid& grid = u.evaluator.grid();
  std::vector<std::int64_t> frames{0};
  if (!winds.empty()) {
    for (std::int64_t k = 1; grid.frame_start(k - 1) < after; ++k) frames.push_back(grid.frame_start(k));
    for (std::int64_t k = -1; grid.frame_start(k + 1) > before; --k) frames.insert(frames.begin(), grid.frame_start(k));
    for (const std::int64_t t : frames) see.want(t);
  }
  see.look();

  // The space, which has to stand still as yet.
  const Mat4 still = space < 0 ? Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} : see[before].world[0];
  if (!rigid(still)) not_yet("lies in a space that is scaled or skewed, and a fabric is as thick and heavy as it is: say its size by width= and height= and leave its scale alone");
  if (space == 0)
    for (std::uint32_t n = 0; n <= u.last(); ++n) {
      const Mat4& now = see[u.moment(n)].world[0];
      for (int k = 0; k < 16; ++k)
        if (std::abs(now[k] - still[k]) > 1e-9) not_yet("lies in something that moves at " + std::to_string(eval::FrameGrid::seconds(u.moment(n))) + " s, which is not done yet; pin it to what moves instead, and leave the cloth itself where it is");
    }
  const Mat4 into = *back(still);

  // The winds, as the space sees them.
  struct Air { V3 way{}; double stir = 0; };  // since the scene began
  std::vector<std::map<std::int64_t, Air>> gone(winds.size());
  const auto wind = [&](std::size_t w, std::int64_t t) { const auto& v = see[t].values[2 * w]; return V3{v[0], v[1], v[2]}; };
  const auto gust = [&](std::size_t w, std::int64_t t) { return std::max(0., see[t].values[2 * w + 1][0]); };
  const auto on = [&](std::size_t w, const Air& a, std::int64_t t0, std::int64_t t1) {
    const double h = eval::FrameGrid::seconds(t1 - t0) / 2;
    const V3 v0 = wind(w, t0), v1 = wind(w, t1);
    Air out = a;
    for (int k = 0; k < 3; ++k) out.way[k] += h * (v0[k] + v1[k]);
    out.stir += h * (std::hypot(v0[0], v0[1], v0[2]) * gust(w, t0) + std::hypot(v1[0], v1[1], v1[2]) * gust(w, t1));
    return out;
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
  const auto seen_from = [&](std::size_t p, std::int64_t t) { return times(into, see[t].world[std::size_t(with[p])]); };
  for (std::size_t p = 0; p < with.size(); ++p)
    if (with[p] >= 0) {
      const auto turned = back(seen_from(p, before));
      if (!turned) refuse("is pinned to " + called(u.comp, nodes[std::size_t(with[p])]) + ", which has no size when it begins");
      from_start[p] = *turned;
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

  std::vector<sim::ClothGiven> given(u.last() + 1);
  const S::Vec3* g = b.gravity();
  const V3 down = through(into, g ? V3{g->x(), g->y(), g->z()} : V3{0, 0, 0}, 0);
  for (std::uint32_t n = 1; n <= u.last(); ++n) {
    sim::ClothGiven& now = given[n];
    const std::int64_t t0 = u.moment(n - 1), t1 = u.moment(n);
    for (int k = 0; k < 3; ++k) now.gravity[k] = float(held(down[k], kPlace));
    for (std::size_t w = 0; w < winds.size(); ++w) {
      sim::ClothGust s;
      const Air a0 = air(w, t0), a1 = air(w, t1);
      const V3 v0 = through(into, wind(w, t0), 0), v1 = through(into, wind(w, t1), 0);
      const V3 w0 = through(into, a0.way, 1), w1 = through(into, a1.way, 1);
      s.gust0 = float(gust(w, t0)), s.gust1 = float(gust(w, t1));
      const bool lumps = s.gust0 > 0 || s.gust1 > 0;  // an even air is the same wherever it comes from
      for (int k = 0; k < 3; ++k) {
        s.v0[k] = float(held(v0[k], kRate)), s.v1[k] = float(held(v1[k], kRate));
        if (lumps) s.way0[k] = float(held(w0[k], kRate)), s.way1[k] = float(held(w1[k], kRate));
      }
      if (lumps) s.stir0 = float(held(a0.stir, kRate)), s.stir1 = float(held(a1.stir, kRate));
      s.size = float(u.comp.nodes()->Get(winds[w])->kind_as_Wind()->lumps());
      now.winds.push_back(s);
    }
    for (std::size_t p = 0; p < with.size(); ++p) {
      const auto& strength = see[t0].values[first_pin + 2 * p];
      if (see[t0].values[first_pin + 2 * p + 1][0] > 0) not_yet("has a pin with slack, which is not done yet");
      sim::ClothHold h;
      h.strength = strength[0] > 0 ? 1.f : 0.f;
      if (with[p] < 0 || h.strength == 0) {  // what has let go doesn't matter to the cloth
        h.at0 = h.at1 = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
      } else {
        h.at0 = rows(times(seen_from(p, t0), from_start[p]), kPlace), h.at1 = rows(times(seen_from(p, t1), from_start[p]), kPlace);
        h.rate0 = rate(p, t0, t0 + little), h.rate1 = rate(p, t1 - little, t1);
      }
      now.holds.push_back(h);
    }
    const auto finite = [](std::span<const float> v) { return std::ranges::all_of(v, [](float x) { return std::isfinite(x); }); };
    for (const sim::ClothGust& s : now.winds)
      if (!finite({s.v0.data(), 17})) refuse("is in a wind that is no number at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
    for (const sim::ClothHold& h : now.holds)
      if (!finite({h.at0.data(), 49})) refuse("is pinned to something that is nowhere at " + std::to_string(eval::FrameGrid::seconds(t1)) + " s");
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
      run.state = {i, called(comp, b->gives()->Get(0)), 0, b->steps() + 1, b->begin(), b->step()};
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
