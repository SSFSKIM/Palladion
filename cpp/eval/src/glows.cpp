#include "palladion/eval/glows.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <queue>

#include "palladion/eval/property_set.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/glow.h"
#include "palladion/ir/light.h"
#include "frame_light.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using P = S::PropertyId;
using ir::Point3f;
using D3 = std::array<double, 3>;

constexpr std::int64_t kMoments = 33;   // that a film is looked at, evenly
constexpr std::uint32_t kGrid = 65;     // of a formula's corners along u and along v at most
constexpr double kMore = 1.5;           // times what those moments show, of what bends or is copied: it may be more between them
constexpr double kFine = 256;           // cells that the way from the camera to a body holds: finer ones can't be told apart
constexpr std::uint32_t kEnough = 4 * ir::kMostGlowCells;
constexpr double kSaid = 10;            // cd/m2
constexpr std::size_t kMostApart = 2000;  // surfaces of one frame that are told apart by where they stand

/// How many cells of a side what lies in them touches, about, and into how many pieces it is cut for them.
struct Counted {
  double cells = 0, pieces = 0;
};

/// The triangles of a surface in its own space.
struct Form {
  std::vector<Point3f> points;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  double area = 0;
  Bounds box;
  std::map<int, Counted> counted;  // by the side's power of two
  std::uint32_t known = 0;         // where the triangles aren't: how many, and `area` is about that

  void measure() {
    for (const Point3f& p : points) {
      if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
      for (std::size_t k = 0; k < 3; ++k) box.min[k] = std::min(box.min[k], double(p[k])), box.max[k] = std::max(box.max[k], double(p[k]));
    }
    std::erase_if(triangles, [&](const auto& t) { return !(area_of(t) > 0) || !std::isfinite(area_of(t)); });
    for (const auto& t : triangles) area += area_of(t);
  }
  double area_of(const std::array<std::uint32_t, 3>& t) const {
    const auto way = [&](std::size_t k) { return D3{double(points[t[k]][0]) - points[t[0]][0], double(points[t[k]][1]) - points[t[0]][1], double(points[t[k]][2]) - points[t[0]][2]}; };
    const D3 a = way(1), b = way(2);
    return std::hypot(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]) / 2;
  }
  const Counted& at(int power) {
    const auto [found, fresh] = counted.try_emplace(power);
    if (fresh) found->second = count(std::ldexp(1., power));
    return found->second;
  }
  /// In copies `scale` times as large.
  Counted at(int power, double scale) {
    const double level = power - std::log2(scale), low = std::floor(level), way = level - low;
    if (!std::isfinite(level) || std::fabs(level) > 200) return {1, double(std::max<std::size_t>(known, triangles.size()))};
    const Counted a = at(int(low)), b = at(int(low) + 1);
    const auto between = [&](double x, double y) { return std::exp2((1 - way) * std::log2(std::max(x, 1.)) + way * std::log2(std::max(y, 1.))); };
    return {between(a.cells, b.cells), between(a.pieces, b.pieces)};
  }

 private:
  Counted count(double side) const {
    const double even = area / (side * side);
    if (known || !(even < 2 * kEnough)) return {1.5 * even + 1, double(std::max<std::size_t>(known, triangles.size())) + 2.5 * even};
    Counted out;
    std::vector<std::uint64_t> held(std::bit_ceil(2 * std::size_t(kEnough) + 2));
    const float finest = float(side);
    for (const auto& t : triangles) {
      const ir::GlowCut cut(points[t[0]], points[t[1]], points[t[2]], finest);
      for (std::uint32_t row = 0; row < cut.rows; ++row)
        for (std::uint32_t k = 0, many = cut.pieces(row); k < many; ++k, ++out.pieces) {
          const auto piece = cut.piece(row, k);
          std::uint64_t key = 1;
          for (std::size_t c = 0; c < 3; ++c) key = key << 21 | (std::uint64_t(std::int64_t(std::floor((double(piece[0][c]) + piece[1][c] + piece[2][c]) / (3 * side)))) & 0x1fffff);
          std::size_t at = std::size_t((key * 0x9e3779b97f4a7c15ull) >> 20) & (held.size() - 1);
          while (held[at] && held[at] != key) at = (at + 1) & (held.size() - 1);
          if (!held[at]) held[at] = key, ++out.cells;
          if (out.cells >= kEnough) return {std::max(1.5 * even, double(kEnough)), double(triangles.size()) + 2.5 * even};
        }
    }
    return out;
  }
};

/// What a body holds at one moment: forms, each so many times at about a scale.
struct Held {
  std::map<std::pair<Form*, int>, double> forms;  // by four times the scale's power of two
  static int scale_of(double s) { return int(std::lround(4 * std::log2(s))); }
  Counted at(int power) const {
    Counted all;
    for (const auto& [key, many] : forms) {
      const Counted one = key.first->at(power, std::exp2(key.second / 4.));
      all.cells += one.cells * many, all.pieces += one.pieces * many;
    }
    return all;
  }
};

double largest(const Mat4& m) {
  double s = 0;
  for (std::size_t c = 0; c < 3; ++c) s = std::max(s, std::hypot(m[4 * c], m[4 * c + 1], m[4 * c + 2]));
  return s;
}
/// By how much areas grow, on the whole.
double spread(const Mat4& m) {
  const double det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]);
  const double s = std::cbrt(std::fabs(det));
  return s * s;
}
void grow(Bounds& b, const Bounds& by) {
  for (std::size_t k = 0; k < 3; ++k) b.min[k] = std::min(b.min[k], by.min[k]), b.max[k] = std::max(b.max[k], by.max[k]);
}
double widest(const Bounds& b) { return b.empty() ? 0 : std::max({b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2]}); }
/// How far a place is from a box, 0 inside it.
double off(const Bounds& b, const D3& p) {
  D3 d{};
  for (std::size_t k = 0; k < 3; ++k) d[k] = std::max({b.min[k] - p[k], p[k] - b.max[k], 0.});
  return std::hypot(d[0], d[1], d[2]);
}
double apart(const Bounds& a, const Bounds& b) {
  D3 d{};
  for (std::size_t k = 0; k < 3; ++k) d[k] = std::max({a.min[k] - b.max[k], b.min[k] - a.max[k], 0.});
  return std::hypot(d[0], d[1], d[2]);
}

class Finder {
 public:
  Finder(const ir::Container& package, const SceneEvaluator& evaluator) : package_(package), evaluator_(evaluator), e_(impl_of(evaluator)) {
    moves_.assign(e_.nodes.size(), 0);
    const PropertySet places(kTransformProps);
    for (const std::uint32_t s : e_.static_plan.maybe)
      if (e_.order[s].kind == EvalStep::Kind::Property && places.has(e_.order[s].property)) moves_[e_.order[s].node] = 1;
    for (std::size_t i = 0; i < e_.nodes.size(); ++i) moves_[i] |= e_.nodes[i].layout.size() > 1 || !e_.nodes[i].travels.empty();
  }

  Glows find() {
    std::vector<std::uint32_t> surfaces;
    for (std::uint32_t i = 0; i < e_.nodes.size(); ++i)
      if (e_.nodes[i].kind == S::NodeKind::Surface && shines(i)) surfaces.push_back(i);
    if (surfaces.empty() || e_.camera < 0) return {};
    // What each is by itself: a thing that keeps its form, or one that bends or is copied.
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> own;  // by the frame and, of one that stands alone, its node
    for (const std::uint32_t i : surfaces) {
      const NodePrep& p = e_.nodes[i];
      const std::uint32_t top = p.copied >= 0 ? std::uint32_t(p.copied) : i;
      const bool alone = p.copied >= 0 || p.surface_varies || p.shape;
      if (alone) {
        const auto [at, fresh] = own.try_emplace({frame_of(top), top}, things_.size());
        if (fresh) things_.push_back({.frame = frame_of(top), .alone = true});
        things_[at->second].surfaces.push_back(i);
      } else {
        things_.push_back({.frame = frame_of(top), .surfaces = {i}});
      }
    }
    const std::int64_t frames = std::max<std::int64_t>(evaluator_.duration(), 1), many = std::min(frames, kMoments);
    for (std::int64_t k = 0; k < many; ++k) look(evaluator_.evaluate(evaluator_.grid().frame_start(many > 1 ? k * (frames - 1) / (many - 1) : 0)), std::size_t(k));
    return join(std::size_t(many));
  }

 private:
  struct Thing {
    std::uint32_t frame = kWorldFrame;
    bool alone = false;
    std::vector<std::uint32_t> surfaces{};
    Bounds box{}, world{}, world_first{};  // in its frame, over the film; in the world, too, and there at the first moment
    std::vector<Held> held{};  // by moment
    double light = 0, eye = std::numeric_limits<double>::infinity();  // how near the camera comes
    double about = 0;  // what it would give as bright as a thing that is seen to glow
  };

  bool shines(std::uint32_t i) const {
    const NodePrep& p = e_.nodes[i];
    if (!(p.lights_others > 0) || p.domain == S::RadiometricDomain::DisplayReferred || (p.shader >= 0 && !(p.shader_shines && shared(i)))) return false;
    for (std::uint32_t l = 0; l < e_.nodes.size(); ++l)
      if (e_.nodes[l].stands_in >= 0 && is_under(e_.nodes, i, e_.nodes[l].stands_in)) return false;
    if (p.shader >= 0) return true;
    const auto& base = p.base[std::size_t(P::Emission)];
    if (base.program || p.track[std::size_t(P::Emission)] >= 0 || (e_.rows && e_.rows->own(i, P::Emission) != kNone)) return true;
    return std::ranges::any_of(std::array{0, 1, 2}, [&](int k) { return base.values[std::size_t(k)] > 0; });
  }

  /// Of copies, whether their shader is given the same for all of them.
  bool shared(std::uint32_t i) const {
    const NodePrep& p = e_.nodes[i];
    if (p.copied < 0) return true;
    return std::ranges::none_of(e_.nodes[std::size_t(p.copied)].copies->look_of, [&](const auto& of) {
      return (of.first == i && (of.second == P::Emission || of.second == P::BaseColor)) || (of.second == P::ShaderElement && e_.nodes[of.first].parent == p.shader);
    });
  }

  std::uint32_t frame_of(std::uint32_t i) const {
    for (std::int32_t at = std::int32_t(i); at >= 0; at = e_.nodes[std::size_t(at)].parent)
      if (moves_[std::size_t(at)]) return std::uint32_t(at);
    return kWorldFrame;
  }

  Form* mesh(const NodePrep& p) {
    auto& held = meshes_[p.geometry.resource];
    if (held) return held.get();
    held = std::make_unique<Form>();
    const S::MeshData& m = *p.mesh;
    if (const auto* v = m.positions())
      for (std::uint32_t k = 0; k + 2 < v->size(); k += 3) held->points.push_back({float((*v)[k]), float((*v)[k + 1]), float((*v)[k + 2])});
    if (const auto* t = m.indices())
      for (std::uint32_t k = 0; k + 2 < t->size(); k += 3)
        if (std::max({(*t)[k], (*t)[k + 1], (*t)[k + 2]}) < held->points.size()) held->triangles.push_back({(*t)[k], (*t)[k + 1], (*t)[k + 2]});
    held->measure();
    return held.get();
  }

  Form* formula(std::uint32_t i, const NodePrep& p, const EvaluatedScene& now) {
    std::vector<double> inputs = evaluator_.surface_inputs(i, now);
    auto& [before, form] = formulas_[i];
    if (form && before == inputs) return form;
    before = std::move(inputs);
    auto made = std::make_unique<Form>();
    const KernelInfo& k = p.kernel;
    const auto [time, reads] = e_.taken_by(i, now);
    const std::uint32_t nu = std::clamp(k.u_samples, 2u, kGrid), nv = std::clamp(k.v_samples, 2u, kGrid);
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1), k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
        double at[3];
        p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<double>(at, 3));
        made->points.push_back({float(at[0]), float(at[1]), float(at[2])});
      }
    for (std::uint32_t y = 0; y + 1 < nv; ++y)
      for (std::uint32_t x = 0; x + 1 < nu; ++x) {
        const std::uint32_t a = y * nu + x;
        made->triangles.push_back({a, a + 1, a + nu + 1}), made->triangles.push_back({a, a + nu + 1, a + nu});
      }
    made->measure();
    forms_.push_back(std::move(made));
    return form = forms_.back().get();
  }

  /// Of a mesh whose points are given over time only its box is known here: about as much area as that has.
  Form* shape(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    auto made = std::make_unique<Form>();
    made->box = n.local_bounds, made->known = p.shape->triangles;
    const auto& b = made->box;
    const double x = b.max[0] - b.min[0], y = b.max[1] - b.min[1], z = b.max[2] - b.min[2];
    made->area = b.empty() ? 0 : 2 * (x * y + y * z + z * x);
    forms_.push_back(std::move(made));
    return shapes_[i] = forms_.back().get();
  }

  Form* form(std::uint32_t i, const EvaluatedScene& now) {
    const NodePrep& p = e_.nodes[i];
    return p.surface ? formula(i, p, now) : p.mesh ? mesh(p) : p.shape ? shape(i, p, now.nodes[i]) : nullptr;
  }

  /// That a form stands `there`.
  void put(Thing& t, Held& held, Form* form, const Mat4& there, const Mat4& in_frame, const D3& eye) {
    const double s = std::sqrt(spread(there));
    if (form->box.empty() || !(form->area > 0) || !(s > 0) || !std::isfinite(s)) return;
    const Bounds box = world_bounds(form->box, in_frame);
    if (!std::isfinite(widest(box))) return;
    grow(t.box, box);
    const Bounds world = world_bounds(form->box, there);
    grow(t.world, world);
    t.eye = std::min(t.eye, off(world, eye));
    held.forms[{form, Held::scale_of(std::max(s, largest(there) / 8))}] += 1;
  }

  void look(const EvaluatedScene& now, std::size_t moment) {
    const Mat4& cam = now.nodes[std::size_t(e_.camera)].world;
    const D3 eye{cam[12], cam[13], cam[14]};
    for (Thing& t : things_) {
      Held& held = t.held.emplace_back();
      if (moment == 1) t.world_first = t.world;
      Mat4 back = kIdentity4;
      if (t.frame != kWorldFrame) back = inverse(resting(now.nodes[t.frame].world));
      double light = 0, about = 0;
      for (const std::uint32_t i : t.surfaces) {
        const NodePrep& p = e_.nodes[i];
        const EvaluatedNode& n = now.nodes[i];
        Form* f = form(i, now);
        if (!f) continue;
        const auto bright = [&](std::span<const double> c) {
          return (ir::kGlowWeights[0] * std::max(c[0], 0.) + ir::kGlowWeights[1] * std::max(c[1], 0.) + ir::kGlowWeights[2] * std::max(c[2], 0.)) * p.lights_others * std::clamp(n.opacity, 0., 1.);
        };
        // What a shader gives is not known here. It is about as bright as a thing that is seen to glow, which decides only whose rays are told apart.
        const double own = p.shader >= 0 ? bright(std::array{kSaid, kSaid, kSaid}) : bright(n[P::Emission]);
        if (p.copied < 0) {
          light += own * f->area * spread(n.world), about += p.lights_others * kSaid * f->area * spread(n.world);
          put(t, held, f, n.world, multiply(back, n.world), eye);
        } else {
          light += copies(t, held, i, f, now, back, eye, own, bright);
        }
      }
      t.light = std::max(t.light, light), t.about = std::max(t.about, about);
    }
  }

  template <class Bright>
  double copies(Thing& t, Held& held, std::uint32_t i, Form* f, const EvaluatedScene& now, const Mat4& back, const D3& eye, double same, Bright&& bright) {
    const std::uint32_t node = std::uint32_t(e_.nodes[i].copied);
    const auto* c = package_.package()->composition()->nodes()->Get(node)->kind_as_Copies();
    const auto& along = now.nodes[node].along;
    const auto [time, reads] = e_.taken_by(node, now);
    const RowTables::Instant at{time, reads, along ? std::span<const double>(*along) : std::span<const double>{}};
    const RowTable* table = e_.rows ? e_.rows->table(c->table()) : nullptr;
    if (!table) return 0;
    Mat4 below = kIdentity4;
    for (std::uint32_t j = i; j != node; j = std::uint32_t(e_.nodes[j].parent)) below = multiply(now.nodes[j].local, below);
    const std::uint32_t glow = e_.rows->own(i, P::Emission);
    double light = 0;
    for (std::uint32_t row = 0; row < table->rows(); ++row) {
      const auto value = [&](std::uint32_t column, std::span<double> to) { return column == kNone || e_.rows->value(c->table(), column, row, at, to); };
      double shown = 1, which = 0;
      std::array<double, 3> place{}, size{1, 1, 1}, own{};
      std::array<double, 4> turn{0, 0, 0, 1};
      if (!table->there(row, e_.rows->moment(c->table(), at)) || !value(c->shown(), {&shown, 1}) || shown == 0 || !value(c->which(), {&which, 1}) || double(e_.nodes[i].child) != std::nearbyint(which)) continue;
      const std::uint32_t wide = c->size() == kNone ? 3 : e_.rows->width(c->table(), c->size());
      if (!value(c->place(), place) || !value(c->turn(), turn) || !value(c->size(), std::span(size).first(wide))) continue;
      if (wide == 1) size[1] = size[2] = size[0];
      const auto [x, y, z, w] = turn;
      const std::array<double, 9> r{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z),
                                    2 * (y * z + x * w),     2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
      Mat4 m = kIdentity4;
      for (std::size_t a = 0; a < 3; ++a) {
        for (std::size_t b = 0; b < 3; ++b) m[4 * a + b] = r[3 * a + b] * size[a];
        m[12 + a] = place[a];
      }
      const Mat4 there = multiply(multiply(now.nodes[node].world, m), below);
      const double mine = (glow != kNone && value(glow, own) ? bright(own) : same) * f->area * spread(there);
      if (std::isfinite(mine)) light += mine;
      put(t, held, f, there, multiply(back, there), eye);
    }
    return light;
  }

  Glows join(std::size_t moments) {
    for (Thing& t : things_)
      if (!(t.light > 0)) t.light = t.about;  // it flashes between the moments that were looked at
    std::erase_if(things_, [](const Thing& t) { return t.box.empty() || !(t.light > 0); });
    if (things_.empty()) return {};
    // Those of one frame that stand near each other are one: no further apart than half of the larger's width.
    std::vector<std::size_t> first(things_.size());
    std::iota(first.begin(), first.end(), 0);
    const auto root = [&](std::size_t i) {
      while (first[i] != i) i = first[i] = first[first[i]];
      return i;
    };
    std::map<std::uint32_t, std::vector<std::size_t>> of;
    for (std::size_t i = 0; i < things_.size(); ++i)
      if (!things_[i].alone) of[things_[i].frame].push_back(i);
    for (const auto& [frame, them] : of)
      for (std::size_t a = 0; a < them.size(); ++a)
        for (std::size_t b = them.size() > kMostApart ? 0 : a + 1; b < (them.size() > kMostApart ? 1 : them.size()); ++b)
          if (const Thing &x = things_[them[a]], &y = things_[them[b]]; them.size() > kMostApart || apart(x.box, y.box) <= std::max(widest(x.box), widest(y.box)) / 2)
            if (const std::size_t p = root(them[a]), q = root(them[b]); p != q) first[std::max(p, q)] = std::min(p, q);
    struct Joined {
      std::vector<std::size_t> things;
      Bounds box, world;
      double light = 0, eye = std::numeric_limits<double>::infinity(), more = 1;
      int power = 0, least = 0;
      std::uint64_t place = 0;
    };
    std::map<std::size_t, Joined> joined;
    Bounds whole;
    for (std::size_t i = 0; i < things_.size(); ++i) {
      Joined& j = joined[root(i)];
      const Thing& t = things_[i];
      j.things.push_back(i), grow(j.box, t.box), grow(j.world, t.world_first.empty() ? t.world : t.world_first);
      j.light += t.light, j.eye = std::min(j.eye, t.eye);
      if (t.alone) j.more = kMore;
      grow(whole, j.world);
    }
    std::vector<Joined> bodies;
    for (auto& [_, j] : joined) bodies.push_back(std::move(j));
    const auto counted = [&](const Joined& j, int power) {
      Counted most;
      for (std::size_t m = 0; m < moments; ++m) {
        Counted all;
        for (const std::size_t i : j.things) {
          const Counted one = things_[i].held[m].at(power);
          all.cells += one.cells, all.pieces += one.pieces;
        }
        most.cells = std::max(most.cells, all.cells), most.pieces = std::max(most.pieces, all.pieces);
      }
      double held = 1;  // no more than there are in its box: many copies share one
      for (std::size_t k = 0; k < 3; ++k) held *= std::floor((j.box.max[k] - j.box.min[k]) / std::ldexp(1., power)) + 2;
      return Counted{std::min(most.cells, held) * j.more, most.pieces * j.more};
    };
    // The finest that is seen of each, and then the largest ones coarser until all of them fit.
    std::vector<Counted> count;
    for (Joined& j : bodies) {
      const double wide = std::max(widest(j.box), 1e-9), eye = std::max(j.eye, wide / 8);
      j.power = int(std::ceil(std::log2(std::max(eye / kFine, 4 * wide / double(1u << ir::kMostGlowBits)))));
      count.push_back(counted(j, j.power));
    }
    const auto total = [&](double Counted::*what) { return std::accumulate(count.begin(), count.end(), 0., [&](double s, const Counted& c) { return s + c.*what; }); };
    for (double Counted::*what : {&Counted::cells, &Counted::pieces}) {
      const double most = what == &Counted::cells ? ir::kMostGlowCells : ir::kMostGlowPieces;
      double all = total(what);
      std::priority_queue<std::pair<double, std::size_t>> next;
      const auto wait = [&](std::size_t k) {  // a cell as large as all of it is the last
        if (std::ldexp(1., bodies[k].power) < widest(bodies[k].box)) next.push({count[k].*what, k});
      };
      for (std::size_t k = 0; k < count.size(); ++k) wait(k);
      while (all > most && !next.empty()) {
        const std::size_t k = next.top().second;
        next.pop(), all -= count[k].*what;
        count[k] = counted(bodies[k], ++bodies[k].power), all += count[k].*what;
        wait(k);
      }
    }

    // Near ones beside each other: along a curve through the box round all of them.
    std::vector<std::size_t> order(bodies.size());
    std::iota(order.begin(), order.end(), 0);
    for (Joined& j : bodies)
      for (std::size_t bit = 21; bit-- > 0;)
        for (std::size_t k = 0; k < 3; ++k) {
          const double middle = (j.world.min[k] + j.world.max[k]) / 2, size = std::max(widest(whole), 1e-9), step = std::clamp((middle - whole.min[k]) / size, 0., 1.) * 0x1fffff;
          j.place = j.place << 1 | (std::uint64_t(step) >> bit & 1);
        }
    std::ranges::stable_sort(order, {}, [&](std::size_t k) { return bodies[k].place; });

    Glows out;
    for (const std::size_t k : order) {
      const Joined& j = bodies[k];
      Glows::Body b;
      b.frame = things_[j.things[0]].frame, b.side = std::ldexp(1., j.power), b.light = j.light;
      const double half = b.side / 2, room = (j.more > 1 ? widest(j.box) / 8 : 0) + half;  // what bends may go further between the moments
      double wide = 0;
      for (std::size_t c = 0; c < 3; ++c) {
        b.low[c] = std::floor((j.box.min[c] - room) / b.side) * b.side;
        wide = std::max(wide, j.box.max[c] + room - b.low[c]);
      }
      b.bits = std::uint32_t(std::clamp(std::ceil(std::log2(wide / half)), 1., double(ir::kMostGlowBits)));
      for (const std::size_t i : j.things)
        for (const std::uint32_t s : things_[i].surfaces) out.surfaces.push_back({s, std::uint32_t(out.bodies.size())});
      out.bodies.push_back(b);
    }
    std::ranges::sort(out.surfaces, {}, &Glows::Of::node);
    out.cells = std::uint32_t(std::clamp(std::ceil(total(&Counted::cells)), 1., double(ir::kMostGlowCells)));
    out.pieces = std::uint32_t(std::clamp(std::ceil(total(&Counted::pieces)), 1., double(ir::kMostGlowPieces)));
    return out;
  }

  static constexpr Mat4 kIdentity4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const ir::Container& package_;
  const SceneEvaluator& evaluator_;
  const SceneEvaluator::Impl& e_;
  std::vector<char> moves_;  // by node: whether its own place among its parent's changes at some time
  std::vector<Thing> things_;
  std::map<ir::Hash, std::unique_ptr<Form>> meshes_;
  std::map<std::uint32_t, std::pair<std::vector<double>, Form*>> formulas_;
  std::map<std::uint32_t, Form*> shapes_;
  std::vector<std::unique_ptr<Form>> forms_;
};

}  // namespace

Mat4 resting(const Mat4& m) {
  const auto dot = [](const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto unit = [&](const D3& a, const D3& otherwise) {
    const double l = std::sqrt(dot(a, a));
    return l > 0 && std::isfinite(l) ? D3{a[0] / l, a[1] / l, a[2] / l} : otherwise;
  };
  const D3 x = unit({m[0], m[1], m[2]}, {1, 0, 0}), aside = std::fabs(x[0]) < .9 ? D3{1, 0, 0} : D3{0, 1, 0};
  const auto across = [&](const D3& a) {
    const double d = dot(a, x);
    return D3{a[0] - x[0] * d, a[1] - x[1] * d, a[2] - x[2] * d};
  };
  const D3 y = unit(across(unit({m[4], m[5], m[6]}, {0, 0, 0})), unit(across(aside), {0, 1, 0}));
  return {x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0], 0, m[12], m[13], m[14], 1};
}

bool may_want_glows(const S::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  return nodes && std::ranges::any_of(*nodes, [](const S::Node* n) { const S::Surface* f = n->kind_as_Surface(); return f && f->shader() != 0xFFFFFFFFu && f->lights_others() > 0; }) && lets_glows_light(package);
}

bool wants_glows(const S::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  bool camera = false, shines = false;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    camera = camera || n.kind_type() == S::NodeKind::Camera;
    if (const S::Surface* f = n.kind_as_Surface(); f && f->lights_others() > 0 && n.domain() != S::RadiometricDomain::DisplayReferred && n.properties())
      shines = shines || std::ranges::any_of(*n.properties(), [](const S::Property* p) { return p->id() == P::Emission; });
    if (const S::Surface* f = n.kind_as_Surface(); f && f->lights_others() > 0 && f->shader() != 0xFFFFFFFFu)
      if (const std::int64_t row = baked_shader(package, f->shader()); row >= 0) shines = shines || (package.baked()->shaders()->Get(std::uint32_t(row))->reads() & kShines);
  }
  if (!shines && package.composition() && package.composition()->tracks())
    shines = std::ranges::any_of(*package.composition()->tracks(), [](const S::Track* t) { return t->property() == P::Emission; });
  return camera && shines && lets_glows_light(package);
}

std::optional<Glows> bake_glows(const ir::Container& package, ir::Diagnostics& diagnostics) {
  const auto evaluator = SceneEvaluator::create(package, diagnostics);
  if (!evaluator) return std::nullopt;
  return Finder(package, *evaluator).find();
}

std::shared_ptr<const Glows> held_glows(const ir::Container& package, std::string& error) {
  const auto* baked = package.package()->baked();
  const S::Glows* g = baked ? baked->glows() : nullptr;
  if (!g) return nullptr;
  const auto wrong = [&](const char* what) { return error = std::string("the package's glowing bodies ") + what, nullptr; };
  const auto& nodes = *package.package()->composition()->nodes();
  if (!g->bodies() || !g->bodies()->size() || !g->surfaces() || !g->surfaces()->size()) return wrong("are none");
  if (!g->cells() || g->cells() > ir::kMostGlowCells || !g->pieces()) return wrong("lack how many cells and pieces they have");
  auto out = std::make_shared<Glows>();
  for (const S::GlowBody* b : *g->bodies()) {
    if (b->frame() != kWorldFrame && b->frame() >= nodes.size()) return wrong("move with a node that there is not");
    int power = 0;
    if (!(b->side() > 0) || !std::isfinite(b->side()) || std::frexp(b->side(), &power) != .5) return wrong("have cells whose side is no power of two");
    if (!b->bits() || b->bits() > ir::kMostGlowBits) return wrong("have too many cells or none");
    const std::array<double, 3> low{b->low().x(), b->low().y(), b->low().z()};
    if (!std::ranges::all_of(low, [](double v) { return std::isfinite(v); }) || !(b->light() >= 0) || !std::isfinite(b->light())) return wrong("have a place or a light that is not finite");
    out->bodies.push_back({b->frame(), b->bits(), low, b->side(), b->light(), 0});
  }
  for (const S::GlowSurface* s : *g->surfaces()) {
    if (s->node() >= nodes.size() || nodes.Get(s->node())->kind_type() != S::NodeKind::Surface || s->body() >= out->bodies.size()) return wrong("have a surface or a body that there is not");
    if (!out->surfaces.empty() && out->surfaces.back().node >= s->node()) return wrong("name their surfaces out of order");
    out->surfaces.push_back({s->node(), s->body()});
  }
  out->cells = g->cells(), out->pieces = g->pieces();
  std::vector<std::uint32_t> order(out->bodies.size());
  std::iota(order.begin(), order.end(), 0u);
  std::ranges::stable_sort(order, std::greater<>{}, [&](std::uint32_t k) { return out->bodies[k].light; });
  for (std::uint32_t k = 0; k < order.size(); ++k) out->bodies[order[k]].rank = k;
  return out;
}

}  // namespace palladion::eval
