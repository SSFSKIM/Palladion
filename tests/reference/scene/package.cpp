#include "package.h"
#include "formulas.h"
#include "moving.h"

#include <atomic>
#include <bit>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <utility>
#include <thread>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/finish.h"
#include "palladion/eval/inside.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/skin.h"
#include "palladion/eval/tables.h"
#include "palladion/reference/overlay.h"
#include "palladion/reference/scene_picture.h"

namespace palladion::reference::scene {
namespace {

using schema::PropertyId;
using Drawing = reference::Picture;  // of 2D; the other Picture is what a frame comes to

Vec vec(const std::array<double, 4>& p) { return {p[0], p[1], p[2]}; }
Vec vec(const schema::Vec3* v) { return v ? Vec{v->x(), v->y(), v->z()} : Vec{}; }

bool rigid(const Place& p) {
  const auto near = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
  return near(dot(p.x, p.x), 1) && near(dot(p.y, p.y), 1) && near(dot(p.z, p.z), 1) && near(dot(p.x, p.y), 0) &&
         near(dot(p.y, p.z), 0) && near(dot(p.z, p.x), 0) && p.determinant() > 0;
}

std::string name_of(const schema::Node& n, std::size_t index) {
  std::string s = n.key() ? n.key()->str() : n.label() ? n.label()->str() : n.type_name() ? n.type_name()->str() : "";
  return s.empty() ? "node " + std::to_string(index) : s;
}

/// A ParametricSurface as its expressions give it, in binary64 (Param 0 = u, Param 1 = v).
class Expression : public Formula {
 public:
  /// `lit`: of the same three first, with the slopes that it is lit by, where those are others.
  Expression(eval::Program program, std::optional<eval::Program> lit, double time, const std::vector<double>& reads, std::array<double, 4> domain, int value)
      : program_(std::move(program)), lit_(std::move(lit)), time_(time), reads_(reads), domain_(domain), value_(value) {}

  std::array<Vec, 3> moves(double u, double v) const override {
    const auto d = duals(program_, u, v);
    return {d[0], d[1], d[2]};
  }
  Vec point(double u, double v) const override {
    const std::array<double, 2> params{u, v};
    std::array<double, 4> out{};
    program_.evaluate({.time = time_, .params = params, .reads = reads_}, std::span<double>(out.data(), program_.output_count()));
    return {out[0], out[1], out[2]};
  }
  At at(double u, double v) const override {
    const auto d = duals(program_, u, v);
    // Its front is where S_u × S_v points.
    const Vec n = up(program_, d, u, v);
    At out{d[0], n, value_ < 0 ? 0 : value_ < 3 ? d[0][value_] : d[3].x};
    if (lit_) {
      const Vec m = up(*lit_, duals(*lit_, u, v), u, v);
      if (finite(m)) out.lit = dot(m, n) < 0 ? -m : m;
    }
    return out;
  }
  bool has(double u, double v) const override {
    const auto in = [](double x, double a, double b) { return x >= std::min(a, b) && x <= std::max(a, b); };
    return in(u, domain_[0], domain_[1]) && in(v, domain_[2], domain_[3]);
  }

 private:
  Vec up(const eval::Program& program, const std::array<Vec, 4>& d, double u, double v) const {
    Vec n = cross(d[1], d[2]);
    // A pole, where one of the two directions has no length: its limit from inside the domain.
    for (double step = 1e-7; step < 1e-2 && !(dot(n, n) > 1e-24 * std::pow(dot(d[1], d[1]) + dot(d[2], d[2]), 2)); step *= 10) {
      const auto in = duals(program, u + (0.5 * (domain_[0] + domain_[1]) - u) * step, v + (0.5 * (domain_[2] + domain_[3]) - v) * step);
      n = cross(in[1], in[2]);
      n = n / std::max(length(n), 1e-300);
    }
    return n / length(n);
  }
  std::array<Vec, 4> duals(const eval::Program& program, double u, double v) const {
    const std::array<double, 2> params{u, v};
    std::array<eval::Dual, 4> out;
    program.evaluate({.time = time_, .params = params, .reads = reads_}, std::span<eval::Dual>(out.data(), program.output_count()));
    return {Vec{out[0].v, out[1].v, out[2].v}, Vec{out[0].d[0], out[1].d[0], out[2].d[0]}, Vec{out[0].d[1], out[1].d[1], out[2].d[1]}, Vec{out[3].v, 0, 0}};
  }
  eval::Program program_;
  std::optional<eval::Program> lit_;
  double time_;
  std::vector<double> reads_;
  std::array<double, 4> domain_;
  int value_;  // 0 to 2 a coordinate, 3 the fourth output, -1 none
};

template <class F>
void each(std::size_t n, int threads, F&& f) {
  std::atomic<std::size_t> next = 0;
  std::vector<std::jthread> pool;
  for (int i = 0; i < std::max(1, threads); ++i)
    pool.emplace_back([&] {
      for (std::size_t k; (k = next++) < n;) f(k);
    });
}

/// Where a formula is cut: its lines of constant u and of constant v, as shares of their ranges from 0 to 1.
struct Cells {
  std::vector<double> u, v;
};
std::vector<double> even(std::size_t cells) {
  std::vector<double> at;
  for (std::size_t i = 0; i <= cells; ++i) at.push_back(double(i) / double(cells));
  return at;
}
/// The same with each cell in `parts` where `cut` says so.
template <class F>
std::vector<double> finer(const std::vector<double>& at, std::size_t parts, F&& cut) {
  std::vector<double> out{at[0]};
  for (std::size_t i = 1; i < at.size(); ++i) {
    for (std::size_t k = 1; cut(i - 1) && k < parts; ++k) out.push_back(at[i - 1] + (at[i] - at[i - 1]) * double(k) / double(parts));
    out.push_back(at[i]);
  }
  return out;
}

/// How far, in pixels, the straight sides and the middles of a formula's cells lie from it.
struct Departure {
  std::vector<double> u, v;  // the most of those between two lines of u, and of v, by the direction that is to be cut finer
  std::vector<std::array<float, 2>> cells;  // the same of each, row by row
  double most() const { return std::max(*std::max_element(u.begin(), u.end()), *std::max_element(v.begin(), v.end())); }
};
/// A cell in which it ends (a point is not finite, another is) lies as far off as it is large. `before`: what the coarser cells came
/// to, of which those that are left as they were are not looked at again.
Departure departure(const schema::ParametricSurface& s, const Formula& formula, const Place& place, const Camera& camera,
                                const Choices& choices, const Cells& cells, const std::pair<const Cells*, const Departure*>& before = {}) {
  const double u0 = s.u_min(), du = s.u_max() - s.u_min(), v0 = s.v_min(), dv = s.v_max() - s.v_min();
  const auto point = [&](double i, double j) { return place.point(formula.point(u0 + du * i, v0 + dv * j)); };
  const std::size_t nu = cells.u.size() - 1, nv = cells.v.size() - 1;
  // Of a metre at p. What no picture shows but by its shadow or in a mirror counts by how far off it is: right behind the eye a pixel
  // has no size.
  const double tall = camera.height * (.6 + std::fabs(camera.shift[1])), wide = camera.height * (.6 * choices.width / choices.height + std::fabs(camera.shift[0]));
  const auto pixels = [&](const Vec& p) {
    if (!camera.perspective) return choices.height / camera.height;
    const Vec to = p - camera.place.at;
    const double depth = -dot(to, camera.place.z);
    const bool seen = depth > 0 && std::fabs(dot(to, camera.place.x)) <= wide * depth && std::fabs(dot(to, camera.place.y)) <= tall * depth;
    return choices.height / (camera.height * std::max({camera.near, seen ? depth : length(to), 1e-9}));
  };
  // Which of the coarser cells each is, where it is one.
  const auto same = [](const std::vector<double>& now, const std::vector<double>* old) {
    std::vector<std::size_t> out(now.size() - 1, SIZE_MAX);
    for (std::size_t i = 0, k = 0; old && i + 1 < now.size(); ++i) {
      while (k + 2 < old->size() && (*old)[k + 1] <= now[i]) ++k;
      if ((*old)[k] == now[i] && (*old)[k + 1] == now[i + 1]) out[i] = k;
    }
    return out;
  };
  const std::vector<std::size_t> of_u = same(cells.u, before.first ? &before.first->u : nullptr), of_v = same(cells.v, before.first ? &before.first->v : nullptr);
  Departure out{.u = std::vector<double>(nu, 0), .v = std::vector<double>(nv, 0), .cells = std::vector<std::array<float, 2>>(nu * nv)};
  each(nv, choices.threads, [&](std::size_t j) {
    std::array<std::vector<std::optional<Vec>>, 2> corners;  // of this row's two lines
    for (auto& line : corners) line.resize(nu + 1);
    const auto corner = [&](std::size_t i, std::size_t up) -> const Vec& {
      std::optional<Vec>& p = corners[up][i];
      if (!p) p = point(cells.u[i], cells.v[j + up]);
      return *p;
    };
    for (std::size_t i = 0; i < nu; ++i) {
      std::array<float, 2>& off = out.cells[j * nu + i];
      if (of_u[i] != SIZE_MAX && of_v[j] != SIZE_MAX) {
        off = before.second->cells[of_v[j] * (before.first->u.size() - 1) + of_u[i]];
        continue;
      }
      const double x = cells.u[i], y = cells.v[j], x1 = cells.u[i + 1], y1 = cells.v[j + 1];
      const Vec a = corner(i, 0), b = corner(i + 1, 0), c = corner(i + 1, 1), d = corner(i, 1);
      const int there = finite(a) + finite(b) + finite(c) + finite(d);
      if (there < 4) {
        Vec some;
        double size = 0;
        for (const Vec* p : {&a, &b, &c, &d})
          if (finite(*p)) some = *p;
        for (const Vec* p : {&a, &b, &c, &d})
          if (finite(*p)) size = std::max(size, length(*p - some));
        if (there == 1) {  // about, by how it moves from its one corner
          const auto moves = finite(a) ? formula.moves(u0 + du * x, v0 + dv * y) : finite(b) ? formula.moves(u0 + du * x1, v0 + dv * y)
                             : finite(c) ? formula.moves(u0 + du * x1, v0 + dv * y1) : formula.moves(u0 + du * x, v0 + dv * y1);
          for (const double way : {length(place.direction(moves[1])) * std::fabs(du) * (x1 - x), length(place.direction(moves[2])) * std::fabs(dv) * (y1 - y)})
            if (std::isfinite(way)) size = std::max(size, way);
        }
        if (there && std::isfinite(size)) off[0] = off[1] = float(size * pixels(some));
        continue;
      }
      // Not at the middle alone, about which a bend may be even on both sides.
      const auto departs = [&](const Vec& p, const Vec& q, double pi, double pj, double qi, double qj) {
        double most = 0;
        for (const double f : {0.5, 0.21, 0.68}) {
          const Vec m = point(pi + (qi - pi) * f, pj + (qj - pj) * f), e = m - (p * (1 - f) + q * f);
          most = std::max(most, finite(e) ? length(e) * pixels(m) : length(p - q) * pixels(p));  // or it has a hole here
        }
        return most;
      };
      const double middle = departs(a, c, x, y, x1, y1), along_u = departs(a, b, x, y, x1, y), along_v = departs(a, d, x, y, x, y1);
      off = {float(std::max(along_u, along_u >= along_v ? middle : 0.)), float(std::max(along_v, along_v >= along_u ? middle : 0.))};
    }
  });
  for (std::size_t j = 0; j < nv; ++j)
    for (std::size_t i = 0; i < nu; ++i) out.u[i] = std::max(out.u[i], double(out.cells[j * nu + i][0])), out.v[j] = std::max(out.v[j], double(out.cells[j * nu + i][1]));
  return out;
}

/// A formula's triangles, close enough that none lies `kDeparture` of a pixel from it, or the package's grid. Returns how
/// far they do lie, in pixels, and in `cells` where it was cut.
constexpr double kDeparture = 0.01;
double take_formula(const schema::ParametricSurface& s, const Place& place, const Camera& camera, const Choices& choices, Cells& cells, Shape& body) {
  constexpr std::size_t kMost = std::size_t(1) << 22;  // corners
  // At least twice as fine as the engine's grid, on which a formula may be even.
  const std::size_t times = choices.grid ? 1 : 2;
  cells = {even((std::max(2u, s.u_samples()) - 1) * times), even((std::max(2u, s.v_samples()) - 1) * times)};
  double worst = 0;
  int rounds = 0;
  Cells coarser;
  Departure of_those;
  for (bool last = choices.grid;;) {
    Departure off = departure(s, *body.formula, place, camera, choices, cells, coarser.u.empty() ? std::pair<const Cells*, const Departure*>{} : std::pair<const Cells*, const Departure*>{&coarser, &of_those});
    worst = off.most();
    if (last) break;
    // Only where it is needed: a formula that ends round, as a square root does, asks for ever more there and nowhere else.
    Cells next{finer(cells.u, 2, [&](std::size_t i) { return off.u[i] > kDeparture; }), finer(cells.v, 2, [&](std::size_t j) { return off.v[j] > kDeparture; })};
    if (worst <= kDeparture || next.u.size() * next.v.size() > kMost || ++rounds == 40) {
      if (choices.finer == 1) break;
      const auto all = [](std::size_t) { return true; };
      cells = {finer(cells.u, std::size_t(choices.finer), all), finer(cells.v, std::size_t(choices.finer), all)}, last = true, coarser = {};
      continue;
    }
    coarser = std::exchange(cells, std::move(next)), of_those = std::move(off);
  }
  const std::size_t nu = cells.u.size() - 1, nv = cells.v.size() - 1;
  const double u0 = s.u_min(), du = s.u_max() - s.u_min(), v0 = s.v_min(), dv = s.v_max() - s.v_min();
  const std::size_t row = nu + 1;
  body.points.resize(row * (nv + 1)), body.places.resize(body.points.size());
  if (choices.grid) body.normals.resize(body.points.size()), body.values.resize(body.points.size());
  each(nv + 1, choices.threads, [&](std::size_t j) {
    for (std::size_t i = 0; i <= nu; ++i) {
      const double u = u0 + du * cells.u[i], v = v0 + dv * cells.v[j];
      const std::size_t k = j * row + i;
      body.places[k] = {u, v};
      const Formula::At at = body.formula->at(u, v);
      body.points[k] = at.point;
      if (choices.grid) body.normals[k] = finite(at.normal) ? at.lit_by() : Vec{}, body.values[k] = at.value;
    }
  });
  const bool turned = [&] {  // corners run counter-clockwise from the front, which is S_u × S_v's side
    return (du < 0) != (dv < 0);
  }();
  const auto add = [&](std::size_t a, std::size_t b, std::size_t c) {
    if (finite(body.points[a]) && finite(body.points[b]) && finite(body.points[c]))
      body.triangles.push_back({std::uint32_t(a), std::uint32_t(turned ? c : b), std::uint32_t(turned ? b : c)});
  };
  for (std::size_t j = 0; j < nv; ++j)
    for (std::size_t i = 0; i < nu; ++i) {
      const std::size_t a = j * row + i;
      add(a, a + 1, a + row + 1), add(a, a + row + 1, a + row);
    }
  for (Vec& p : body.points)
    if (!finite(p)) p = {};  // no triangle has it
  body.domain = {s.u_min(), s.u_max(), s.v_min(), s.v_max()};
  if (choices.grid) {  // what images need of the formula, by corner
    for (const auto& [u, v] : body.places) {
      const Vec along = body.formula->moves(u, v)[1] * du;
      body.uvs[0].push_back({(u - u0) / du, (v - v0) / dv}), body.tangents.push_back(finite(along) ? along : Vec{}), body.turns.push_back(turned ? -1 : 1);
    }
    body.formula.reset(), body.places.clear();
  }
  return worst;
}

std::shared_ptr<Shape> shape_of(const schema::MeshData& mesh) {
  auto shape = std::make_shared<Shape>();
  const auto threes = [](const auto* v, std::vector<Vec>& out) {
    if (v)
      for (std::uint32_t i = 0; i + 2 < v->size(); i += 3) out.push_back({double((*v)[i]), double((*v)[i + 1]), double((*v)[i + 2])});
  };
  const auto twos = [](const auto* v, std::vector<std::array<double, 2>>& out) {
    if (v)
      for (std::uint32_t i = 0; i + 1 < v->size(); i += 2) out.push_back({(*v)[i], (*v)[i + 1]});
  };
  twos(mesh.uvs(), shape->uvs[0]), twos(mesh.uvs2(), shape->uvs[1]);
  if (const auto* t = mesh.tangents())
    for (std::uint32_t i = 0; i + 3 < t->size(); i += 4) shape->tangents.push_back({(*t)[i], (*t)[i + 1], (*t)[i + 2]}), shape->turns.push_back((*t)[i + 3]);
  threes(mesh.positions(), shape->points), threes(mesh.normals(), shape->normals);
  if (const auto* c = mesh.colors()) {
    const std::uint32_t each = c->size() == shape->points.size() * 4 ? 4 : 3;
    for (std::uint32_t i = 0; i + each - 1 < c->size(); i += each) {
      shape->colors.push_back({(*c)[i], (*c)[i + 1], (*c)[i + 2]});
      if (each == 4) shape->alphas.push_back((*c)[i + 3]);
    }
  }
  if (const auto* t = mesh.indices())
    for (std::uint32_t i = 0; i + 2 < t->size(); i += 3) shape->triangles.push_back({(*t)[i], (*t)[i + 1], (*t)[i + 2]});
  return shape;
}

template <class Kept>
SurfaceImage image_of(const schema::SurfaceMap& map, const eval::EvaluatedPaint& paint, Kept&& kept, const eval::SceneEvaluator& evaluator) {
  if (paint.kind != eval::EvaluatedPaint::Kind::Image) throw Refused("an image pressed to a line on a surface");
  SurfaceImage out{.place = paint.place, .set = map.uv_set(), .nearest = paint.pixelated, .alpha = map.alpha(), .strength = map.strength()};
  using Kind = SurfaceImage::Kind;
  switch (map.kind()) {
    case schema::SurfaceMapKind::Color: out.kind = Kind::Color; break;
    case schema::SurfaceMapKind::MetalRoughness: out.kind = Kind::MetalRoughness; break;
    case schema::SurfaceMapKind::Normal: out.kind = Kind::Normal; break;
    case schema::SurfaceMapKind::Occlusion: out.kind = Kind::Occlusion; break;
    case schema::SurfaceMapKind::Emission: out.kind = Kind::Emission; break;
    case schema::SurfaceMapKind::Cut: out.kind = Kind::Cut; break;
    case schema::SurfaceMapKind::Specular: out.kind = Kind::Specular; break;
    case schema::SurfaceMapKind::Coat: out.kind = Kind::Coat; break;
    case schema::SurfaceMapKind::CoatNormal: out.kind = Kind::CoatNormal; break;
    case schema::SurfaceMapKind::Anisotropy: out.kind = Kind::Anisotropy; break;
    case schema::SurfaceMapKind::Sheen: out.kind = Kind::Sheen; break;
    case schema::SurfaceMapKind::Inside: throw Refused("an image of where on its skin light goes into a body");
    default: throw Refused("an image of a kind this renderer does not know");
  }
  const auto wrap = [](schema::Spread s) {
    return s == schema::Spread::Pad ? SurfaceImage::Wrap::Pad : s == schema::Spread::Reflect ? SurfaceImage::Wrap::Reflect : SurfaceImage::Wrap::Repeat;
  };
  out.wrap_u = wrap(paint.wrap_u), out.wrap_v = wrap(paint.wrap_v);
  std::shared_ptr<const Image>& image = kept(paint.image);
  if (!image) {
    const auto bytes = evaluator.resource(paint.image);
    if (!bytes) throw std::runtime_error("an image the package does not hold");
    const schema::ImageData& data = *flatbuffers::GetRoot<schema::ImageData>(bytes->data());
    if (!data.pixels()) throw Refused("a picture of numbers on a surface");
    image = std::make_shared<const Image>(Image{data.width(), data.height(), {data.pixels()->begin(), data.pixels()->end()}});
  }
  out.image = image;
  return out;
}

eval::PackageResources resources_of(const ir::Container& package) {
  return {.bytes = [&package](std::uint32_t r) { return package.resource(r); }, .count = std::uint32_t(package.resources.size())};
}

/// The package's shaders, with the values that `nodes` gives them at an instant.
struct Shaders {
  struct Kept {
    std::map<std::pair<std::uint32_t, std::string>, std::shared_ptr<const Code>> codes;  // by source and type
    std::map<std::uint32_t, std::shared_ptr<const eval::RowTable>> grids;                // by node
    struct Made {
      std::string by;  // the values that it was made with
      std::vector<std::shared_ptr<const void>> of;  // what those name by their place in memory
      std::shared_ptr<const Numbers> texture;
    };
    std::map<std::uint32_t, Made> made;  // by node, as at the last instant read
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::shared_ptr<const Numbers>, std::shared_ptr<const std::vector<double>>>> made_numbers;  // of a field's column: its texture as numbers
    std::map<ir::Hash, std::shared_ptr<const Numbers>> numbers;
  };
  const schema::ScenePackage& package;
  const std::vector<eval::EvaluatedNode>& nodes;
  const ir::Container& container;
  Kept& kept;
  std::map<ir::Hash, std::shared_ptr<const Image>>& images;
  Reading::Shaders& told;
  int threads;

  const schema::Shader& shader(std::uint32_t node) const { return *package.composition()->nodes()->Get(node)->kind_as_Shader(); }
  auto held(const schema::ResourceRef& r) const { return container.resource(r.index()); }
  const schema::BakedShader& built(const schema::Shader& shader) const {
    const schema::Baked* baked = package.baked();
    if (!baked || !baked->shaders() || !baked->shader_build()) throw Refused("a shader that the package does not hold built");
    for (const schema::BakedShader* b : *baked->shaders())
      if (b->source()->index() == shader.source()->index() && b->type_name()->str() == shader.type_name()->str()) return *b;
    throw std::runtime_error(shader.type_name()->str() + ": a shader that was not built");
  }

  /// What `node` says of a surface.
  std::shared_ptr<const Written> written(std::uint32_t node) {
    const schema::ShaderPoint point = shader(node).point();
    if (point != schema::ShaderPoint::PaintedSurface && point != schema::ShaderPoint::SurfaceMaterial) throw Refused("a surface whose shader is no material");
    return code(node).with(values(node));
  }
  /// What `node`, a Matter, says a body is made of. `matter` lacks the time and the seed.
  std::shared_ptr<const Written> made_of(std::uint32_t node, Matter matter) {
    const schema::Shader& s = shader(node);
    if (s.point() != schema::ShaderPoint::Matter) throw Refused("a body whose inside is a shader of another kind");
    if (built(s).reads() & eval::kGivesWay) throw Refused("a body that is seen into, by a shader that says how far light goes in it");
    const auto& all = *package.composition()->nodes();
    for (std::uint32_t i = node + 1; i < all.size(); ++i)
      if (const schema::ShaderValue* v = all.Get(i)->kind_as_ShaderValue(); v && all.Get(i)->parent() == std::int64_t(node) && v->field()->str() == "at.seconds") matter.seconds = nodes[i][PropertyId::ShaderElement][0];
    matter.seed = seed(s);
    return code(node).with(values(node), matter);
  }

  bool gives_way(std::uint32_t node) { return built(shader(node)).reads() & eval::kGivesWay; }
  bool asks_depth(std::uint32_t node) { return built(shader(node)).reads() & eval::kReadsDepth; }

  /// One number for a shader: by the page, of its source's hash and its type's name, each word's length before it.
  std::uint32_t seed(const schema::Shader& s) const {
    std::vector<std::uint8_t> bytes;
    const auto put = [&](const auto& what) { bytes.insert(bytes.end(), what.begin(), what.end()); };
    const auto word = [&](const std::string& what) {
      for (std::size_t k = 0; k < 8; ++k) bytes.push_back(std::uint8_t(std::uint64_t(what.size()) >> 8 * k));
      put(what);
    };
    word("palladion.scene.shader-seed.v1"), put(ir::blake3(held(*s.source())).bytes), word(s.type_name()->str());
    const ir::Hash hash = ir::blake3(bytes);
    std::uint32_t seed = 0;
    for (std::size_t k = 0; k < 4; ++k) seed |= std::uint32_t(hash.bytes[k]) << 8 * k;
    return seed;
  }

  const Code& code(std::uint32_t node) {
    const schema::Shader& s = shader(node);
    const schema::BakedShader& b = built(s);
    const std::string type = s.type_name()->str();
    const auto& files = *flatbuffers::GetRoot<schema::ShaderSource>(held(*s.source()).data())->files();
    const auto module = held(*package.baked()->shader_build()->module_());
    told.types.insert(type), told.module = ir::blake3(module).hex();
    for (const schema::ShaderFile* f : files)
      for (const char* function : {"resolved", "random", "random3", "noise", "encoded", "linear", "tangentNormal", "tones", "held", "power", "between"})
        if (std::regex_search(f->text()->str(), std::regex("\\b" + std::string(function) + "\\s*\\("))) told.shared.insert(function);
    std::shared_ptr<const Code>& code = kept.codes[{s.source()->index(), type}];
    if (code) return *code;
    using Type = Code::Field::Type;
    std::vector<Code::Field> fields;
    if (b.fields())
      for (const schema::ShaderField* f : *b.fields()) {
        if (f->name()->str().find('.') != std::string::npos) continue;  // of a Matter: what it looks at beside its Params
        unsigned axes = 0;
        const Type is = [&] {
          switch (f->type()) {
            case schema::ShaderFieldType::Float: return Type::Float;
            case schema::ShaderFieldType::Int: return Type::Int;
            case schema::ShaderFieldType::Uint: return Type::Uint;
            case schema::ShaderFieldType::Bool: return Type::Bool;
            case schema::ShaderFieldType::Texture: return Type::Texture;
            case schema::ShaderFieldType::TextureUint: return Type::Whole;
            case schema::ShaderFieldType::Sampler: return Type::Sampler;
            case schema::ShaderFieldType::Field1: axes = 1; return Type::Grid;
            case schema::ShaderFieldType::Field2: axes = 2; return Type::Grid;
            case schema::ShaderFieldType::Field3: axes = 3; return Type::Grid;
          }
          throw Refused("a shader with a field of a kind this renderer does not know");
        }();
        fields.push_back({is, f->name()->str(), f->size(), f->elements(), axes});
      }
    using Kind = Code::Kind;
    Kind kind = Kind::Material;
    Code::Texel texel;
    if (s.point() == schema::ShaderPoint::PaintedSurface) kind = Kind::Painted;
    if (s.point() == schema::ShaderPoint::Matter) kind = Kind::Matter;
    if (s.point() == schema::ShaderPoint::DataTexel) {
      kind = b.passes() ? Kind::Passes : Kind::Texel;
      texel = texel_of(s.format());
    }
    std::vector<Code::File> texts;
    for (const schema::ShaderFile* f : files) texts.push_back({f->path()->str(), f->text()->str()});
    code = std::make_shared<const Code>(flatbuffers::GetRoot<schema::ShaderSource>(module.data())->files()->Get(0)->text()->str(), texts, type, fields, kind, texel);
    return *code;
  }

  static Code::Texel texel_of(schema::TexelFormat format) {
    switch (format) {
      case schema::TexelFormat::Half: return {1, false, true};
      case schema::TexelFormat::Half2: return {2, false, true};
      case schema::TexelFormat::Half4: return {4, false, true};
      case schema::TexelFormat::Float: return {1, false, false};
      case schema::TexelFormat::Float2: return {2, false, false};
      case schema::TexelFormat::Float4: return {4, false, false};
      case schema::TexelFormat::Uint: return {1, true, false};
      case schema::TexelFormat::Uint2: return {2, true, false};
      case schema::TexelFormat::Uint4: return {4, true, false};
    }
    throw Refused("a texture of a format this renderer does not know");
  }

  /// The texture that `node`, a DataTexel, makes at this instant.
  std::shared_ptr<const Numbers> made(std::uint32_t node) {
    const schema::Shader& s = shader(node);
    Code::Values v = values(node);
    std::string by(reinterpret_cast<const char*>(v.numbers.data()), v.numbers.size() * sizeof(double));
    std::vector<std::shared_ptr<const void>> of;
    const auto names = [&](std::shared_ptr<const void> p) { by += std::to_string(reinterpret_cast<std::uintptr_t>(p.get())) + ",", of.push_back(std::move(p)); };
    for (const Code::Texture& t : v.textures) t.numbers ? names(t.numbers) : names(t.image);
    const bool grids = !v.grids.empty();  // a grid's moment is not looked into
    Kept::Made& at = kept.made[node];
    if (at.texture && !grids && at.by == by) return at.texture;
    at = {std::move(by), std::move(of), code(node).make(std::move(v), seed(s), s.width(), s.height(), threads)};
    return at.texture;
  }

  /// What a shader makes of a column of `node`, a SampledField, at this instant: its numbers row after row, each held to what the column says
  /// that it lies between.
  std::shared_ptr<const std::vector<double>> made_numbers(std::uint32_t node, std::uint32_t column) {
    const schema::SampledField& field = *package.composition()->nodes()->Get(node)->kind_as_SampledField();
    const schema::Column& c = *field.columns()->Get(column);
    const std::shared_ptr<const Numbers> texture = made(c.maker());
    auto& [of, numbers] = kept.made_numbers[{node, column}];
    if (of == texture) return numbers;
    const std::size_t width = c.width(), places = std::size_t(texture->width) * texture->height;
    std::size_t grid = 1;
    for (const schema::FieldAxis* a : *field.axes()) grid *= a->count();
    if (places != grid || texture->channels < width || texture->whole) throw std::runtime_error("numbers on a grid that a shader makes in another form than the grid's");
    auto out = std::make_shared<std::vector<double>>();
    for (std::size_t k = 0; k < places; ++k)
      for (std::size_t j = 0; j < width; ++j)
        out->push_back(std::clamp(double(std::bit_cast<float>(texture->words[k * texture->channels + j])), c.least()->Get(std::uint32_t(j)), c.greatest()->Get(std::uint32_t(j))));
    of = texture, numbers = std::move(out);
    return numbers;
  }

  /// A column of `node`, a SampledField, at the moment that its SampleTime says.
  std::shared_ptr<const Grid> grid(std::uint32_t node, std::uint32_t column) {
    const schema::SampledField& field = *package.composition()->nodes()->Get(node)->kind_as_SampledField();
    const schema::Column& c = *field.columns()->Get(column);
    auto out = std::make_shared<Grid>();
    for (const schema::FieldAxis* a : *field.axes())
      out->axes.push_back({std::int64_t(a->count()), a->past() == schema::Spread::Pad ? Grid::Axis::Past::Pad : a->past() == schema::Spread::Repeat ? Grid::Axis::Past::Repeat : Grid::Axis::Past::Reflect, a->first(), a->step()});
    out->width = c.width();
    switch (c.kind()) {
      case schema::ColumnKind::Number: break;
      case schema::ColumnKind::Whole: out->nearest = true; break;
      case schema::ColumnKind::Color: out->encoded = true; break;
      case schema::ColumnKind::Light: out->weighed = c.width() == 4; break;
      default: throw Refused("numbers on a grid of a kind this renderer does not know");
    }
    if (c.source() == schema::ColumnSource::Made) {
      out->now = [numbers = made_numbers(node, column)](std::size_t i) { return (*numbers)[i]; };
      return out;
    }
    std::shared_ptr<const eval::RowTable>& table = kept.grids[node];
    if (!table) table = std::make_shared<const eval::RowTable>(field, resources_of(container));
    const auto of = [&](std::uint32_t which, std::uint32_t k) -> Grid::Of { return [table, v = table->sample(which, k)](std::size_t i) { return v[i]; }; };
    const bool sampled = table->sampled(column);
    const eval::RowTable::Moment moment = sampled ? table->after(nodes[node][PropertyId::SampleTime][0]) : eval::RowTable::Moment{};
    out->now = of(column, moment.k);
    if (moment.share > 0 && !out->nearest) {
      out->next = of(column, moment.k + 1), out->share = moment.share, out->seconds = table->seconds(), out->between = Grid::Between::Mixed;
      const std::uint32_t change = field.flow() != UINT32_MAX ? field.flow() : c.rate();
      if (change != UINT32_MAX) out->from = of(change, moment.k), out->to = of(change, moment.k + 1), out->between = field.flow() != UINT32_MAX ? Grid::Between::Followed : Grid::Between::Cubic;
    }
    return out;
  }

  Code::Values values(std::uint32_t node) {
    const auto& all = *package.composition()->nodes();
    const schema::Shader& s = shader(node);
    const schema::BakedShader& b = built(s);
    const std::string type = s.type_name()->str();
    Code::Values values;
    if (!b.fields()) return values;
    for (const schema::ShaderField* f : *b.fields()) {
      const std::string name = f->name()->str();
      if (name.find('.') != std::string::npos) continue;
      const bool on_grid = f->type() == schema::ShaderFieldType::Field1 || f->type() == schema::ShaderFieldType::Field2 || f->type() == schema::ShaderFieldType::Field3;
      if (on_grid || f->type() == schema::ShaderFieldType::Texture || f->type() == schema::ShaderFieldType::TextureUint) {
        const schema::ShaderTexture* texture = nullptr;
        if (s.textures())
          for (const schema::ShaderTexture* t : *s.textures())
            if (t->field()->str() == name) texture = t;
        if (!texture) throw std::runtime_error(type + "." + name + ": no texture");
        if (on_grid) values.grids.push_back(grid(texture->node(), texture->column()));
        else if (texture->image()) values.textures.push_back(image(*texture->image(), f->color()));
        else if (all.Get(texture->node())->kind_as_Shader()) values.textures.push_back({.image = {}, .numbers = made(texture->node())});
        else throw Refused("a shader that reads a clip's frame");
      } else if (f->type() == schema::ShaderFieldType::Sampler) {
        const schema::ShaderSampler* sampler = nullptr;
        if (s.samplers())
          for (const schema::ShaderSampler* t : *s.samplers())
            if (t->field()->str() == name) sampler = t;
        if (!sampler) throw std::runtime_error(type + "." + name + ": no sampler");
        const auto wrap = [](schema::TextureWrap w) { return w == schema::TextureWrap::Clamp ? Code::Sampler::Wrap::Clamp : w == schema::TextureWrap::Repeat ? Code::Sampler::Wrap::Repeat : Code::Sampler::Wrap::Mirror; };
        values.samplers.push_back({sampler->smooth(), wrap(sampler->wrap_u()), wrap(sampler->wrap_v())});
      } else {
        const std::size_t first = values.numbers.size();
        values.numbers.resize(first + std::size_t(f->size()) * f->elements());
        std::size_t met = 0;
        for (std::uint32_t i = node + 1; i < all.size(); ++i) {
          const schema::ShaderValue* v = all.Get(i)->kind_as_ShaderValue();
          if (!v || all.Get(i)->parent() != std::int64_t(node) || v->field()->str() != name) continue;
          const bool clear = f->color() && f->size() == 3 && v->size() == 4;  // a colour of the scene's, whose alpha the field has no place for
          if ((v->size() != f->size() && !clear) || v->element() >= f->elements()) throw std::runtime_error(type + "." + name + ": a value of another size than its field");
          ++met;
          for (std::size_t k = 0; k < f->size(); ++k) {
            double x = nodes[i][PropertyId::ShaderElement][k];
            if (f->color() && k < 3) x = decode(x);
            if (f->range()) x = std::clamp(x, f->range()->x(), f->range()->y());
            values.numbers[first + v->element() * f->size() + k] = x;
          }
        }
        if (met != f->elements()) throw std::runtime_error(type + "." + name + ": not all of it is given");
      }
    }
    return values;
  }

  Code::Texture image(const schema::ResourceRef& ref, bool color) {
    const auto bytes = held(ref);
    const ir::Hash hash = ir::blake3(bytes);
    const schema::ImageData& data = *flatbuffers::GetRoot<schema::ImageData>(bytes.data());
    if (data.pixels()) {
      std::shared_ptr<const Image>& image = images[hash];
      if (!image) image = std::make_shared<const Image>(Image{data.width(), data.height(), {data.pixels()->begin(), data.pixels()->end()}});
      return {image, color};
    }
    std::shared_ptr<const Numbers>& numbers = kept.numbers[hash];
    if (!numbers) {  // each of 65535, or 16-bit floats
      Numbers n{.width = data.width(), .height = data.height(), .channels = data.channels(), .words = {}};
      const auto put = [&](double v) { n.words.push_back(std::bit_cast<std::uint32_t>(float(v))); };
      if (data.numbers())
        for (const std::uint16_t v : *data.numbers()) put(v / 65535.0);
      else if (data.halves())
        for (const std::uint16_t v : *data.halves()) put(eval::half_value(v));
      if (n.words.size() != std::size_t(n.width) * n.height * n.channels) throw std::runtime_error("a picture of numbers that lacks some");
      numbers = std::make_shared<const Numbers>(std::move(n));
    }
    return {.image = {}, .numbers = numbers};
  }
};

/// What makes it clear, of a package that knows such surfaces (ClearBody).
template <class Surface>
std::optional<Body::Clear> clear_of(const Surface& surface) {
  if constexpr (requires { surface.clear(); })
    if (const auto* c = surface.clear()) return Body::Clear{c->ior(), c->depth(), c->thin()};
  return {};
}
/// From a surface's own space to that of its body at rest, in metres.
Place at_rest(const schema::Surface& surface, const eval::EvaluatedNode& node) {
  const Vec size = vec(node[PropertyId::RestSize]);
  Place out{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
  if (surface.at_rest()) {
    const auto& r = *surface.at_rest();
    const auto column = [&](std::uint32_t k) { return Vec{r.Get(k), r.Get(k + 1), r.Get(k + 2)}; };
    out = {column(0), column(3), column(6), column(9)};
  }
  for (Vec* v : {&out.x, &out.y, &out.z, &out.at}) *v = *v * size;
  return out;
}

/// The mean over a whole image, as light and weighted by its alpha.
Vec mean_of(const Image& image) {
  Vec sum;
  double weight = 0;
  for (std::size_t i = 0; i + 3 < image.texels.size(); i += 4) {
    const double a = image.texels[i + 3] / 255.0;
    sum += decode(Vec{double(image.texels[i]), double(image.texels[i + 1]), double(image.texels[i + 2])} / 255) * a, weight += a;
  }
  return weight > 0 ? sum / weight : Vec{};
}

/// `nodes` as the material is.
Palette palette_of(const schema::ColorBy& by, double share, const schema::ScenePackage& package, std::uint32_t node, const std::vector<eval::EvaluatedNode>& nodes) {
  Palette p{.low = by.low(), .high = by.high(), .share = std::clamp(share, 0.0, 1.0)};
  const auto& all = *package.composition()->nodes();
  const schema::ColorScale* scale = by.scale() < all.size() ? all.Get(by.scale())->kind_as_ColorScale() : nullptr;
  if (by.scale() != 0xFFFFFFFFu && !scale) throw std::runtime_error("a surface coloured by a scale that is none");
  switch (scale ? scale->interpolation() : by.interpolation()) {
    case schema::Interpolation::Encoded: p.space = Palette::Space::Encoded; break;
    case schema::Interpolation::Linear: p.space = Palette::Space::Linear; break;
    case schema::Interpolation::OkLab: p.space = Palette::Space::OkLab; break;
  }
  if (scale) {
    const eval::EvaluatedNode& of = nodes[by.scale()];
    const auto held = [](const std::array<double, 4>& v) { return Vec{std::clamp(v[0], 0.0, 1.0), std::clamp(v[1], 0.0, 1.0), std::clamp(v[2], 0.0, 1.0)}; };
    p.low = of[PropertyId::ScaleRange][0], p.high = of[PropertyId::ScaleRange][1];
    p.scale = Palette::Scale{.by_ratio = scale->spacing() == schema::ScaleSpacing::Ratio, .none = of[PropertyId::Opacity][0] != 0 ? std::optional(held(of[PropertyId::FillColor])) : std::nullopt};
    for (std::uint32_t k = scale->stops() + 1; k < all.size(); ++k)
      if (all.Get(k)->parent() == std::int64_t(scale->stops()))
        p.stops.push_back({std::max(std::clamp(nodes[k][PropertyId::StopOffset][0], 0.0, 1.0), p.stops.empty() ? 0.0 : p.stops.back().place), held(nodes[k][PropertyId::FillColor])});
    if (p.stops.empty()) throw std::runtime_error("a surface coloured by a scale without colours");
    return p;
  }
  for (const schema::PaletteStop* s : *by.palette()) p.stops.push_back({s->place(), {s->color().x(), s->color().y(), s->color().z()}});
  if (by.automatic()) {
    const schema::ColorRange* found = nullptr;
    if (package.baked() && package.baked()->color_ranges())
      for (const schema::ColorRange* r : *package.baked()->color_ranges())
        if (r->node() == node) found = r;
    if (!found) throw std::runtime_error("an automatic colour range that the package does not hold");
    p.low = found->low(), p.high = found->high();
  }
  return p;
}

/// A view's overlay. The threads are for what is found of it once.
class Laid : public Over {
 public:
  Laid(Drawing picture, int threads) : overlay_(std::move(picture), {.tolerance_codes = 0.05, .threads = threads}), image_(overlay_.draw(Ground::Nothing)) {
    overlay_.nothing(0, 0);
  }
  const Drawing& picture() const { return overlay_.picture(); }
  Paint mean(int x, int y) const override {
    const double* v = &image_.rgba[at(x, y)];
    return {{v[0], v[1], v[2]}, v[3] > 1 - 1e-9 ? 1 : v[3], picture().above_white};
  }
  double error(int x, int y) const override {
    const float* e = &image_.error[at(x, y)];
    return double(std::max({e[0], e[1], e[2]}) + e[3]);
  }
  double alpha(double x, double y) const override { return overlay_.alpha(x, y); }
  Paint at(double x, double y) const override {
    const Rgba c = overlay_.at(x, y);
    return {{c.r, c.g, c.b}, c.a, picture().above_white};
  }

 private:
  std::size_t at(int x, int y) const { return (std::size_t(y) * std::size_t(image_.width) + std::size_t(x)) * 4; }
  Overlay overlay_;
  OverlayImage image_;
};

/// A card's picture, by the card's own coordinates.
class Drawn : public Sheet {
 public:
  Drawn(Drawing picture, P2 origin, double scale, int threads) : overlay_(std::move(picture), {.threads = threads}), origin_(origin), scale_(scale) {
    overlay_.nothing(0, 0);
  }
  bool is(const Drawing& picture, P2 origin, double scale) const { return origin == origin_ && scale == scale_ && picture == overlay_.picture(); }
  Paint at(double x, double y) const override {
    const Rgba c = overlay_.at(origin_.x + scale_ * x, origin_.y - scale_ * y);
    return {{c.r, c.g, c.b}, c.a, overlay_.picture().above_white};
  }

 private:
  Overlay overlay_;
  P2 origin_;
  double scale_;
};

/// How large a card is seen where it is seen largest: pixels to one of its units. 0: it is not in front of the camera.
double seen_scale(const reference::Card& card, const Place& place, const Camera& camera, const Choices& choices) {
  const auto along = [&](std::size_t k, double f) {
    const double from = (k ? -1 : 1) * (card.box[k] - (k ? card.origin.y : card.origin.x)), to = (k ? -1 : 1) * (card.box[k + 2] - (k ? card.origin.y : card.origin.x));
    return (from + (to - from) * f) / card.pixels_per_unit;
  };
  const double unit = std::max(length(place.x), length(place.y));
  double in_view = 0, in_front = 0;
  constexpr int kAcross = 32;
  for (int i = 0; i <= kAcross; ++i)
    for (int j = 0; j <= kAcross; ++j) {
      const Vec to = place.point({along(0, double(i) / kAcross), along(1, double(j) / kAcross), 0}) - camera.place.at;
      const double depth = -dot(to, camera.place.z), size = camera.height * (camera.perspective ? depth : 1) / 2;
      if (!(depth >= camera.near) || !(size > 0)) continue;
      const double pixels = unit * choices.height / (2 * size);
      in_front = std::max(in_front, pixels);
      if (std::fabs(dot(to, camera.place.y) + 2 * size * camera.shift[1]) <= 1.1 * size &&
          std::fabs(dot(to, camera.place.x) + 2 * size * camera.shift[0]) <= 1.1 * size * choices.width / choices.height)
        in_view = std::max(in_view, pixels);
    }
  return in_view > 0 ? in_view : in_front;
}

/// Each draw of a picture in a picture of its own.
std::vector<Drawing> parted(const Drawing& whole) {
  if (whole.groups.size() > 1) throw Refused("groups on a card lit path by path");
  std::vector<Drawing> out;
  for (Draw d : whole.draws) {
    Drawing one{.width = whole.width, .height = whole.height, .background = whole.background};
    const auto take = [&](std::uint32_t& region) { one.regions.push_back(whole.regions[region]), region = std::uint32_t(one.regions.size() - 1); };
    take(d.region);
    for (std::uint32_t& c : d.clips) take(c);
    one.draws = {std::move(d)};
    out.push_back(std::move(one));
  }
  return out;
}

/// The lowest x and y and the highest that a picture's shapes may cover, no more than `whole`.
std::array<double, 4> reach_of(const Drawing& picture, const std::array<double, 4>& whole) {
  std::array<double, 4> box{1e300, 1e300, -1e300, -1e300};
  for (const Draw& d : picture.draws) {
    const Region& r = picture.regions[d.region];
    const double grow = r.stroke ? r.half_width * std::max(1.5, r.miter_limit) : 0;  // a miter's tip, a square cap's corner
    const auto take = [&](P2 p) {
      box = {std::min(box[0], p.x - grow), std::min(box[1], p.y - grow), std::max(box[2], p.x + grow), std::max(box[3], p.y + grow)};
    };
    for (const Contour& c : r.contours) {
      take(c.start);
      for (const Segment& s : c.segments)
        for (int k = 0; k < s.degree; ++k) take(s.p[std::size_t(k)]);
    }
  }
  return {std::max(box[0], whole[0]), std::max(box[1], whole[1]), std::min(box[2], whole[2]), std::min(box[3], whole[3])};
}

}  // namespace

const std::map<std::string, std::string>& may_leave_out() {
  static const std::map<std::string, std::string> kinds = {
      {"overlay", "2D over the 3D view"},
      {"card", "2D in the world"},
      {"mirrored-card", "with --mirror neighbours: 2D in the world as surfaces mirror it"},
      {"mirrored-line", "with --mirror neighbours: lines and points in space as surfaces mirror them"},
      {"curve-in-space", "lines in the world that face the viewer"},
      {"fading-lines", "surfaces with lines whose own opacity is another than stated: the package does not say what of it fades the lines"},
      {"frame-effect", "shaders over the whole frame"},
      {"finish", "the bloom, halation, veil, grade, grain and exposure of the whole picture"},
      {"air", "light and mist in the air"},
  };
  return kinds;
}

namespace {
/// Whether node `i` says a property at all, itself or by a track.
bool says(const schema::Node& n, std::uint32_t i, const schema::Composition& scene, PropertyId id) {
  if (n.properties())
    for (const schema::Property* p : *n.properties())
      if (p->id() == id) return true;
  if (scene.tracks())
    for (const schema::Track* t : *scene.tracks())
      if (t->node() == i && t->property() == id && t->clips() && t->clips()->size()) return true;
  return false;
}
/// The node's own Opacity as it is stated, or none where that is a formula.
std::optional<double> stated_opacity(const schema::Node& n) {
  if (n.properties())
    for (const schema::Property* p : *n.properties())
      if (p->id() == PropertyId::Opacity) {
        const schema::Constant* c = p->value_as_Constant();
        return c && c->values() && c->values()->size() ? std::optional(c->values()->Get(0)) : std::nullopt;
      }
  return 1;
}

bool draws_flat(schema::NodeKind k) {
  return k == schema::NodeKind::Path2D || k == schema::NodeKind::Text || k == schema::NodeKind::Equation || k == schema::NodeKind::Glyph;
}
/// Of what draws in 2D.
bool shows_ink(const eval::EvaluatedNode& e) {
  return e.visible && e.geometry.kind != eval::NodeGeometry::Kind::None && eval::opacity_shows(e.opacity) &&
         (e.paints || eval::fill_shows(e[PropertyId::FillOpacity][0]) || eval::stroke_shows(eval::stroke_width(e), e[PropertyId::StrokeOpacity][0]));
}
/// Lays what the package's surfaces send on (SentLight) into `world` at an instant: `given` is the light of each lamp by its
/// node, lux or lumens times its colour; `scale` how much of the lamps' and the sky's counts; `far` comes evenly from far off.
void sent_on(World& world, const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& now, const std::vector<eval::EvaluatedNode>& then,
             const std::map<std::uint32_t, Vec>& given, double scale, const Vec& far) {
  std::string error;
  const auto sent = eval::held_sent_light(package, error);
  if (!error.empty()) throw std::runtime_error(error);
  if (!sent || sent->places.empty()) {
    world.fill.radiance += far * scale;
    return;
  }
  world.fill.reach = sent->near;
  // The numbers are of light over Rec. 2020's primaries.
  const bool srgb = world.primaries == Primaries::Srgb;
  const std::array<Vec, 3> sky = world.sky.as_three();
  const auto [one, next, share] = sent->between(evaluator.grid(), now.time);
  std::vector<Fill::Sent> sums(sent->places.size());
  for (std::size_t l = 0; l < sent->lights.size(); ++l) {
    using Of = eval::SentLight::Of;
    const auto [of, node] = sent->lights[l];
    Vec much;
    if (of == Of::Lamp) much = given.contains(node) ? given.at(node) * scale : Vec{};
    else if (of == Of::Overhead) much = sky[0] * scale;
    else if (of == Of::Horizon) much = sky[1] * scale;
    else if (of == Of::Ground) much = sky[2] * scale;
    else if (of == Of::Even) much = far * scale;
    else if (of == Of::Glow) much = {1, 1, 1};
    else if (of == Of::Shine) much = then[node].visible ? lit_in(world.primaries, vec(then[node][PropertyId::Emission])) : Vec{};
    else throw std::runtime_error("light sent on of a light that this renderer does not know");
    if (srgb && of != Of::Glow) much = to_rec2020(much);
    const std::array<double, 3> by{much.x, much.y, much.z};
    for (std::size_t p = 0; p < sums.size(); ++p)
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t k = 0; k < 5; ++k) sums[p][c][k] += by[c] * std::lerp(double(sent->at(one, l, p)[c][k]), double(sent->at(next, l, p)[c][k]), share);
  }
  for (std::size_t p = 0; p < sums.size(); ++p) {
    if (srgb)
      for (std::size_t k = 0; k < 5; ++k) {
        const Vec here = from_rec2020({sums[p][0][k], sums[p][1][k], sums[p][2][k]});
        sums[p][0][k] = here.x, sums[p][1][k] = here.y, sums[p][2][k] = here.z;
      }
    const auto& at = sent->places[p];
    world.fill.places.push_back({{at[0], at[1], at[2]}, sent->reaches[p], sums[p]});
  }
}

}  // namespace

void seen_within(World& world, const std::set<std::uint32_t>& around) {
  for (Body& b : world.bodies) b.double_sided = b.double_sided || around.contains(b.node);
}

bool has_solids(const ir::Container& package) {
  for (const schema::Node* n : *package.package()->composition()->nodes()) {
    if (const schema::Light* light = n->kind_as_Light(); light && light->picture() && !light->unseen()) return true;
    if (n->kind_type() == schema::NodeKind::Surface || n->kind_type() == schema::NodeKind::Density) return true;
    if (n->embedding() == schema::Embedding::PlanarInWorld || n->embedding() == schema::Embedding::Curve3D) return true;
  }
  return false;
}

std::optional<Finish> finish_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t opens, bool pq, bool flat) {
  const schema::Composition& scene = *package.package()->composition();
  if (!scene.nodes() || scene.finish() >= scene.nodes()->size() || !scene.nodes()->Get(scene.finish())->kind_as_FrameFinish()) return {};
  const eval::EvaluatedScene now = evaluator.evaluate(opens);
  const eval::EvaluatedNode& node = now.nodes[scene.finish()];
  std::string fault;
  const auto said = eval::finish_at([&](PropertyId id, std::size_t k) { return node[id][k]; }, opens, &fault);
  if (!fault.empty()) throw std::runtime_error("the finish's " + fault + " is no finite number");
  if (!said) {
    // On PQ a scene has the bend that has a finish at some time: whose words, at rest now, may move. And in one that has 3D as well what is
    // fixed to the frame lies over the picture in every frame, in those without 3D too.
    const schema::Node& words = *scene.nodes()->Get(scene.finish());
    pq = (pq || has_solids(package)) && ((words.properties() && std::any_of(words.properties()->begin(), words.properties()->end(), [](const auto* p) { return !p->value_as_Constant(); })) ||
                (scene.tracks() && std::any_of(scene.tracks()->begin(), scene.tracks()->end(), [&](const auto* t) { return t->node() == scene.finish(); })));
  }
  if (!said) return pq || eval::may_shine(scene) || eval::may_pass_white(scene) ? std::optional(Finish{}) : std::nullopt;
  const auto of = [&](const auto& n) {
    const auto vec = [](const auto& v) { return Vec{v[0], v[1], v[2]}; };
    Finish f{.exposure = n.exposure, .bloom = n.bloom, .bloom_from = n.bloom_from, .halation = n.halation, .contrast = n.contrast, .contrast_around = n.contrast_around,
             .saturation = n.saturation, .darks = vec(n.tint_darks), .lights = vec(n.tint_lights), .grain = n.grain};
    if constexpr (requires { n.glare; }) f.glare = n.glare;  // of the schema that states them
    if constexpr (requires { n.vignette; }) f.corners = n.vignette;
    if (flat && has_solids(package)) f.bloom_from = std::max(f.bloom_from, 1.0);
    return f;
  };
  return of(*said);
}

bool is_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> times) {
  const auto& nodes = *package.package()->composition()->nodes();
  for (const std::int64_t t : times) {
    const eval::EvaluatedScene now = evaluator.evaluate(t);
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      const eval::EvaluatedNode& e = now.nodes[i];
      if (const schema::Light* light = nodes.Get(i)->kind_as_Light(); light && light->picture() && !light->unseen() && e.visible) return false;
      if (nodes.Get(i)->kind_type() == schema::NodeKind::Surface || nodes.Get(i)->kind_type() == schema::NodeKind::Density || nodes.Get(i)->kind_type() == schema::NodeKind::Lines ? e.visible && eval::opacity_shows(e.opacity)
                                                                 : e.embedding != schema::Embedding::Screen && shows_ink(e))
        return false;
    }
  }
  return true;
}

struct Reader::Kept {
  /// Of a mesh whose points move, as it was at the last instant read.
  struct Moved {
    double along = -1;
    std::vector<float> bent;
    std::shared_ptr<const Shape> shape;
    std::map<std::uint32_t, std::shared_ptr<const ShapeAt>> samples;  // those beside that instant
    std::vector<std::uint8_t> divided;                                // the skin whose last stage divides faces, with that worked out
  };
  std::map<std::uint32_t, Moved> moves;  // by node
  std::shared_ptr<const Shape> moved(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::uint32_t node, const eval::NodeGeometry& now, const Choices& choices);
  std::map<ir::Hash, std::shared_ptr<const Image>> images;
  Shaders::Kept shaders;
  std::map<std::uint32_t, std::shared_ptr<const SkyPicture>> skies;  // by node
  std::optional<eval::Graph> graph;
  std::vector<eval::NodeFacts> facts;
  void open(const ir::Container& package) {
    graph = eval::package_graph(*package.package(), resources_of(package));
    std::string error;
    facts = eval::validate(*graph, error);
    if (!error.empty()) throw std::runtime_error(error);
    eval::find_made(*graph, facts);
  }
  std::optional<eval::RowTables> rows;
  std::map<std::pair<ir::Hash, std::uint32_t>, std::shared_ptr<const Shape>> meshes;  // the node where a colour reads its numbers, else ~0
  struct Traced {
    std::vector<double> inputs;
    std::shared_ptr<const Shape> shape;
    std::shared_ptr<const Formula> formula;  // also where the shape is the package's grid
    Cells cells;
    double departure = 0;
    std::vector<std::shared_ptr<const void>> made;  // the numbers that shaders made for it
  };
  eval::EvaluatedScene held;
  std::map<std::int64_t, eval::EvaluatedScene> moments;  // of the frame's shutter, which held lines are asked at
  std::optional<std::int64_t> held_at;
  std::map<std::uint32_t, Traced> formulas;  // by node, as it was at the last instant read
  struct Skinned {
    std::vector<std::pair<std::shared_ptr<const Shape>, Place>> of;
    std::shared_ptr<const Skin> skin;
  };
  std::map<std::shared_ptr<const Shape>, bool> closed;  // of clear bodies
  std::map<std::uint32_t, Skinned> skins;  // by the first node that bounds the body
  std::map<std::pair<std::uint32_t, std::size_t>, std::shared_ptr<const Drawn>> sheets;  // by node and part of it
  std::shared_ptr<const Laid> overlay, fixed;
};

std::shared_ptr<const Shape> Reader::Kept::moved(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::uint32_t node, const eval::NodeGeometry& now, const Choices& choices) {
  const schema::Surface& surface = *package.package()->composition()->nodes()->Get(node)->kind_as_Surface();
  Moved& kept = moves[node];
  const bool bends = now.bent != nullptr;
  if (kept.shape && (bends ? kept.bent == *now.bent : kept.along == now.along)) return kept.shape;
  const auto bytes = evaluator.resource(now.resource);
  if (!bytes) throw std::runtime_error("a mesh whose points move, which the package does not hold");
  const schema::ShapeMesh& mesh = *flatbuffers::GetRoot<schema::ShapeMesh>(bytes->data());
  const schema::ColorBy* by = surface.color_by();
  Posed posed;
  if (bends) {
    const auto held = package.resource(surface.source_as_SkinnedMesh()->skin()->index());
    const schema::SkinData* skin = flatbuffers::GetRoot<schema::SkinData>(held.data());
    if (const auto* stages = skin->stages(); stages && stages->size() && stages->Get(stages->size() - 1)->divide()) {
      if (kept.divided.empty()) kept.divided = eval::divided_skin(*skin).skin;
      skin = flatbuffers::GetRoot<schema::SkinData>(kept.divided.data());
    }
    std::vector<float> places;
    eval::pose_skin(*skin, *now.bent, places);
    for (std::size_t k = 0; k + 2 < places.size(); k += 3) posed.places.push_back({places[k], places[k + 1], places[k + 2]});
    if (posed.places.size() != mesh.points()) throw std::runtime_error("a skin of other points than its mesh");
    kept.bent = *now.bent;
  } else {
    const schema::SampledMesh& of = *surface.source_as_SampledMesh();
    const std::uint32_t first = std::uint32_t(now.along), last = first + 1 < of.samples()->size() && now.along > first ? first + 1 : first;
    std::map<std::uint32_t, std::shared_ptr<const ShapeAt>> beside;
    for (const std::uint32_t k : {first, last}) {
      if (const auto had = kept.samples.find(k); had != kept.samples.end()) beside[k] = had->second;
      if (beside[k]) continue;
      const schema::Blob& blob = *package.package()->blobs()->Get(of.samples()->Get(k)->points());
      static const char* hex = "0123456789abcdef";
      std::string name;
      for (const std::uint8_t b : *blob.digest()->bytes()) name += hex[b >> 4], name += hex[b & 15];
      const std::string path = choices.blobs + "/sha256/" + name.substr(0, 2) + "/" + name;
      std::ifstream file(path, std::ios::binary | std::ios::ate);
      if (!file) throw std::runtime_error("the points of a mesh that changes over time are not at " + path + " (--blobs)");
      std::vector<std::uint8_t> data(std::size_t(file.tellg()));
      if (data.size() != blob.size()) throw std::runtime_error(path + " is not of the size that the package says");
      file.seekg(0);
      if (!file.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()))) throw std::runtime_error("cannot read " + path);
      beside[k] = std::make_shared<const ShapeAt>(read_shape(data, mesh.points(), of.values() ? of.values()->size() : 0, by && by->value() == schema::SurfaceValue::Vertex ? by->of() : 0));
    }
    kept.samples = std::move(beside);
    posed = between(*kept.samples.at(first), *kept.samples.at(last), now.along - first, eval::FrameGrid::seconds(of.sample_step()), of.between() == schema::ShapeBetween::Carried);
  }
  if (by && by->value() != schema::SurfaceValue::Vertex) {
    posed.values.clear();
    for (const Vec& p : posed.places) posed.values.push_back(p[int(by->value())]);
  }
  kept.along = now.along;
  return kept.shape = shape_of(mesh, posed);
}

Reader::Reader(const ir::Container& package, const eval::SceneEvaluator& evaluator, const Choices& choices)
    : package_(package), evaluator_(evaluator), choices_(choices), kept_(std::make_unique<Kept>()) {}
Reader::~Reader() = default;

namespace {
Place after(const Place& a, const Place& b) { return {a.direction(b.x), a.direction(b.y), a.direction(b.z), a.point(b.at)}; }
}  // namespace

Reading Reader::at(std::int64_t flicks, std::optional<std::int64_t> opening) {
  const ir::Container& package = package_;
  const eval::SceneEvaluator& evaluator = evaluator_;
  const Choices& choices = choices_;
  Reading out;
  World& world = out.world;
  const schema::Composition& scene = *package.package()->composition();
  const auto& nodes = *scene.nodes();
  const eval::EvaluatedScene now = evaluator.evaluate(flicks);
  if (opening && opening != kept_->held_at) kept_->held = evaluator.evaluate(*opening), kept_->held_at = opening;
  const std::vector<eval::EvaluatedNode>& then = opening ? kept_->held.nodes : now.nodes;
  world.background = decode(vec(scene.background()));
  if (const std::uint32_t ground = scene.background_of(); ground < nodes.size()) {
    const auto& c = then[ground][PropertyId::FillColor];
    world.background = decode({c[0], c[1], c[2]});
  }
  switch (scene.look()) {
    case schema::Look::Film: world.look = "film-2"; break;  // the film page; "film" is the version before it
    case schema::Look::Vivid: world.look = "vivid"; break;
    case schema::Look::Soft: world.look = "soft"; break;
    default: throw std::runtime_error("a look this renderer does not know");
  }
  if (scene.generated() && scene.generated()->size()) out.undrawn["generated-video"].push_back("the composition's generated clips");

  std::vector<std::pair<std::uint32_t, std::size_t>> formulas;  // the node, and which body
  std::vector<std::size_t> deep;                                // bodies on whose faces it is asked how deep they lie
  std::vector<const schema::Light*> lamps;                      // by World::lamps
  std::vector<std::uint32_t> of_node;                           // by World::bodies: the surface's
  // What surfaces mirror of the light from all round, beside World's sky and fill, which are what their matte parts are given.
  Sky sky_mirrored;
  Vec fill_mirrored;
  bool weighed = false;  // one of them is other light
  std::vector<std::string> over, carded;                        // 2D that shows
  if (scene.effects())
    for (const std::uint32_t i : *scene.effects())
      if (now.nodes[i][PropertyId::Visible][0] != 0) out.undrawn["frame-effect"].push_back(name_of(*nodes.Get(i), i));
  const schema::Light* automatic = nullptr;
  std::optional<std::uint32_t> automatic_node;  // where it shows
  const std::int32_t eye = eval::scene_camera(scene);
  std::map<std::uint32_t, Vec> given;  // by lamps, their nodes: lux or lumens times colour, of which what is sent on is
  // Of the surfaces below a Copies: which, which of its children they are of, counted among those that are content, and the
  // number of their first copy among all bodies, which their nodes' come before.
  struct Below {
    std::uint32_t copies = ~0u, child = ~0u, first = 0;
  };
  std::vector<Below> below(nodes.size());
  {
    std::map<std::uint32_t, std::uint32_t> children;
    std::uint32_t next = nodes.size();
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      const schema::Node& n = *nodes.Get(i);
      if (n.parent() < 0) continue;
      const std::uint32_t up = std::uint32_t(n.parent());
      const auto defines = [&] {
        switch (n.kind_type()) {
          case schema::NodeKind::Surface:
          case schema::NodeKind::Lines:
          case schema::NodeKind::Group: return false;
          default: return true;
        }
      };
      if (nodes.Get(up)->kind_as_Copies()) {
        below[i].copies = up;
        if (!defines() && n.part() == schema::Part::Content) below[i].child = children[up]++;
      } else below[i].copies = below[up].copies, below[i].child = below[up].child;
      if (below[i].copies != ~0u && n.kind_as_Surface()) below[i].first = next, next += nodes.Get(nodes.Get(below[i].copies)->kind_as_Copies()->table())->kind_as_Table()->rows();
    }
    const bool lined = std::any_of(nodes.begin(), nodes.end(), [](const auto* n) { return n->kind_type() == schema::NodeKind::Lines; });
    if ((lined || !children.empty()) && !kept_->rows) {
      if (!kept_->graph) kept_->open(package);
      std::string error;
      kept_->rows = eval::RowTables::open(*package.package(), *kept_->graph, resources_of(package), error);
      if (!kept_->rows) throw std::runtime_error(error);
    }
  }
  /// Where a copy of a node below a Copies stands: the child that the row names, sized, turned and put at its place in the space of
  /// the Copies. None where the row is not there. `from`: the node in the space of the Copies.
  const auto copied = [&](std::uint32_t i, std::uint32_t row, const Place& in, const Place& from, const eval::RowTables::Instant& at) -> std::optional<Place> {
    const schema::Copies& c = *nodes.Get(below[i].copies)->kind_as_Copies();
    const eval::RowTables& tables = *kept_->rows;
    // The column's numbers there, or what is given where there is no column. False where the row is not there.
    const auto of = [&](std::uint32_t column, std::span<double> to) { return column == eval::kNone || tables.value(c.table(), column, row, at, to); };
    double which = 0, shown = 1;
    std::array<double, 3> place{}, size{1, 1, 1};
    std::array<double, 4> turn{0, 0, 0, 1};
    const std::uint32_t sizes = c.size() == eval::kNone ? 3 : tables.width(c.table(), c.size());
    if (!of(c.which(), {&which, 1}) || !of(c.shown(), {&shown, 1}) || !of(c.place(), place) || !of(c.turn(), turn) || !of(c.size(), std::span(size).first(sizes))) return {};
    if (sizes == 1) size[1] = size[2] = size[0];
    if (!(shown != 0) || std::round(which) != below[i].child) return {};
    const Vec axis{turn[0], turn[1], turn[2]};
    const auto turned = [&](const Vec& v) { return v + cross(axis, cross(axis, v) + v * turn[3]) * 2.0; };
    return after(after(in, {turned({size[0], 0, 0}), turned({0, size[1], 0}), turned({0, 0, size[2]}), {place[0], place[1], place[2]}}), from);
  };
  /// The way back from the world into the space of a Copies, which there is none of where that is flat.
  const auto back_of = [](const Place& in) -> std::optional<Place> {
    const Place back = in.inverse();
    const double much = std::fabs(in.determinant()), sides = length(in.x) * length(in.y) * length(in.z);
    if (!finite(back.x) || !finite(back.y) || !finite(back.z) || !(much > 1e-9 * sides)) return {};
    return back;
  };
  std::vector<std::uint32_t> lined;  // Lines that show
  const eval::RowTables::Instant instant{flicks, now.reads}, opened{opening.value_or(flicks), opening ? std::span<const double>(kept_->held.reads) : std::span<const double>(now.reads)};
  // What takes parts of solids away: by its node, its place among the world's, or none where it takes nothing.
  std::map<std::uint32_t, std::uint32_t> cutters;
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (const schema::Cutter* c = nodes.Get(i)->kind_as_Cutter(); c && now.nodes[i].visible) {
      const Place place = Place::of(now.nodes[i].world);
      if (!(std::fabs(place.determinant()) > 0)) continue;
      using Of = Cutter::Shape;
      const Of shape = c->shape() == schema::CutterShape::HalfSpace ? Of::HalfSpace
                       : c->shape() == schema::CutterShape::Box     ? Of::Box
                       : c->shape() == schema::CutterShape::Ball    ? Of::Ball
                                                                    : Of::Cylinder;
      cutters[i] = std::uint32_t(world.cutters.size()), world.cutters.push_back({shape, place});
    }
  std::vector<std::set<std::uint32_t>> cut_by(nodes.size());  // of these, by a node and all above it
  std::map<std::uint32_t, int> body_of;                      // by the node of a body's first surface, of the world's: that which its faces look like
  std::map<std::uint32_t, std::vector<std::size_t>> faded;   // likewise: of its sides that have faded away before one was drawn
  std::set<std::uint32_t> together;                          // the nodes that others bound a body with
  for (const schema::Node* n : nodes)
    if (const schema::Surface* s = n->kind_as_Surface(); s && s->body_with() != 0xFFFFFFFFu) together.insert(s->body_with());
  const auto states = [&](std::uint32_t i, PropertyId id) {
    if (nodes.Get(i)->properties())
      for (const schema::Property* p : *nodes.Get(i)->properties())
        if (p->id() == id) return true;
    if (scene.tracks())
      for (const schema::Track* t : *scene.tracks())
        if (t->node() == i && t->property() == id) return true;
    return false;
  };
  std::vector<char> grouped(nodes.size(), 0);  // under a picture of its own: a blend mode, a mask, a clip, a LayerOpacity
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const schema::Node& node = *nodes.Get(i);
    const eval::EvaluatedNode& e = now.nodes[i];
    const std::string name = name_of(node, i);
    const auto refuse = [&](const char* kind) { out.undrawn[kind].push_back(name); };
    grouped[i] = (node.parent() >= 0 && grouped[std::size_t(node.parent())]) || node.blend() != schema::BlendMode::Normal || node.isolate() ||
                 node.part() != schema::Part::Content || e[PropertyId::LayerOpacity][0] != 1;
    if (node.parent() >= 0) cut_by[i] = cut_by[std::size_t(node.parent())];
    if (node.cut_by())
      for (const std::uint32_t c : *node.cut_by())
        if (const auto of = cutters.find(c); of != cutters.end()) cut_by[i].insert(of->second);
    const Place place = Place::of(e.world);
    if (node.kind_type() == schema::NodeKind::Camera && std::int32_t(i) == eye) {
      if (!rigid(place)) throw std::runtime_error(name + ": a camera whose transform is not rigid");
      Camera& c = world.camera;
      c.place = place;
      c.perspective = node.kind_as_Camera()->projection() == schema::Projection::Perspective;
      c.height = c.perspective ? 2 * std::tan(e[PropertyId::VerticalFov][0] / 2) : e[PropertyId::OrthoHeight][0];
      c.pixel = 1.0 / std::max(choices.height, 1);
      c.near = e[PropertyId::NearClip][0], c.far = e[PropertyId::FarClip][0], c.ev100 = then[i][PropertyId::ExposureEv100][0];
      if (c.perspective) c.aperture = e[PropertyId::Aperture][0], c.focus = e[PropertyId::FocusDistance][0];
      for (std::size_t k = 0; k < 2; ++k) c.shift[k] = e[PropertyId::LensShift][k] / scene.frame_size()->y();
    }
    const bool surface_node = node.kind_type() == schema::NodeKind::Surface || node.kind_type() == schema::NodeKind::Lines;
    // What the opening's values are held of shows as it did then: a surface, and a card's drawings.
    const eval::EvaluatedNode& shown = surface_node || e.embedding != schema::Embedding::Screen ? then[i] : e;
    if (!(surface_node || draws_flat(node.kind_type()) ? shown : e).visible) continue;
    switch (node.kind_type()) {
      case schema::NodeKind::Group:
      case schema::NodeKind::FlexContainer:
      case schema::NodeKind::GridContainer:
      case schema::NodeKind::Tracker:
      case schema::NodeKind::Camera: break;
      case schema::NodeKind::LinearGradient:
      case schema::NodeKind::RadialGradient:
      case schema::NodeKind::GradientStop:
      case schema::NodeKind::StopList:
      case schema::NodeKind::SoftPicture:
      case schema::NodeKind::ImagePaint:
      case schema::NodeKind::FieldPaint:
      case schema::NodeKind::FieldSet:
      case schema::NodeKind::Form:
      case schema::NodeKind::FormLamp:
      case schema::NodeKind::FormPaint:
      case schema::NodeKind::FormLight:
      case schema::NodeKind::RestMesh:
      case schema::NodeKind::Edge:
      case schema::NodeKind::EdgePlace:
      case schema::NodeKind::Table:
      case schema::NodeKind::SampledField:
      case schema::NodeKind::ColorScale:
      case schema::NodeKind::Footage:
      case schema::NodeKind::Cutter:
      case schema::NodeKind::Inside:
      case schema::NodeKind::Rig:
      case schema::NodeKind::Shader:
      case schema::NodeKind::ShaderValue: break;  // definitions, which draw nothing by themselves
      case schema::NodeKind::FrameFinish:
        if (!choices.finished && eval::finish_at([&](PropertyId id, std::size_t k) { return shown[id][k]; }, flicks)) refuse("finish");
        break;
      case schema::NodeKind::Path2D:
      case schema::NodeKind::Text:
      case schema::NodeKind::Equation:
      case schema::NodeKind::Glyph: {
        const bool inked = shows_ink(shown);
        if (inked && e.embedding == schema::Embedding::Curve3D) refuse("curve-in-space");
        else if (inked) (e.embedding == schema::Embedding::Screen ? over : carded).push_back(name);
        break;
      }
      case schema::NodeKind::Light: {
        const schema::Light& light = *node.kind_as_Light();
        const auto of = [&](PropertyId id) { return lit_in(choices.primaries, vec(e[id])); };
        const Vec color = of(PropertyId::LightColor);
        const double strength = e[PropertyId::Illuminance][0];
        const double matte = std::max(e[PropertyId::LightDiffuse][0], 0.0), glint = std::max(e[PropertyId::LightSpecular][0], 0.0);
        const auto lies_in = [&](const Vec& overhead, const Vec& horizon, const Vec& ground) {
          for (const auto& [sky, much] : {std::pair{&world.sky, matte}, std::pair{&sky_mirrored, glint}})
            sky->overhead += overhead * (strength * much), sky->horizon += horizon * (strength * much), sky->ground += ground * (strength * much);
          weighed = weighed || matte != glint;
        };
        const auto shines = [&](const Lamp& lamp) {
          lamps.push_back(&light), world.lamps.push_back(lamp);
          given[i] = color * (matte * (lamp.kind == Lamp::Kind::Sun ? lamp.lux : lamp.lumens));
        };
        Lamp lamp{.name = name, .color = color, .casts_shadows = light.casts_shadows(), .diffuse = matte, .specular = glint};
        switch (light.kind()) {
          case schema::LightKind::Directional:
            lamp.to = unit(place.z), lamp.lux = strength, lamp.across = light.angular_size();
            if (lamp.lux > 0) shines(lamp);
            break;
          case schema::LightKind::Rectangle:
            lamp.kind = Lamp::Kind::Panel;
            lamp.middle = place.at, lamp.right = place.x * light.width(), lamp.up = place.y * light.height();
            lamp.way = -unit(place.z), lamp.lumens = e[PropertyId::Power][0], lamp.two_sided = light.two_sided();
            if (lamp.lumens > 0) shines(lamp);
            break;
          case schema::LightKind::Ball: {
            lamp.kind = Lamp::Kind::Ball, lamp.middle = place.at, lamp.way = -unit(place.z), lamp.lumens = e[PropertyId::Power][0];
            lamp.radius = std::max(e[PropertyId::LampRadius][0], 0.0) * std::cbrt(std::fabs(place.determinant()));
            lamp.angle = std::clamp(e[PropertyId::ConeAngle][0], 0.0, 2 * kPi), lamp.softness = std::clamp(e[PropertyId::ConeSoftness][0], 0.0, 1.0);
            if (lamp.lumens > 0) shines(lamp);
            break;
          }
          case schema::LightKind::Environment: {
            if (!light.picture()) {
              lies_in(color, color, color);
              break;
            }
            // Of its transform the turn alone counts.
            const Vec x = unit(place.x), y = unit(place.y), z = unit(place.z);
            if (!(finite(x) && finite(y) && finite(z)) || std::fabs(dot(x, y)) > 1e-6 || std::fabs(dot(y, z)) > 1e-6 || std::fabs(dot(z, x)) > 1e-6 || !(dot(cross(x, y), z) > 0)) {
              refuse("picture as the sky whose node is mirrored or sheared");
              break;
            }
            std::shared_ptr<const SkyPicture>& picture = kept_->skies[i];
            if (!picture) {
              const schema::ImageData& data = *flatbuffers::GetRoot<schema::ImageData>(package.resource(light.picture()->index()).data());
              if (!data.halves() || data.channels() != 3) throw Refused("a picture as the sky that is none of light");
              std::vector<float> colors;
              for (const std::uint16_t v : *data.halves()) colors.push_back(eval::half_value(v));
              std::vector<SkyPicture::Cap> caps;
              if (light.caps())
                for (const schema::SkyCap* c : *light.caps()) caps.push_back({vec(&c->direction()), c->half_angle(), c->level()});
              picture = std::make_shared<const SkyPicture>(data.width(), data.height(), std::move(colors), caps);
            }
            const Vec own = vec(e[PropertyId::LightColor]) * strength;
            if (largest(own) > 0) {
              world.sky.pictures.push_back({picture, x, y, z, own * matte, choices.primaries}), sky_mirrored.pictures.push_back({picture, x, y, z, own * glint, choices.primaries});
              weighed = weighed || matte != glint;
            }
            if (!light.unseen()) world.behind.push_back({picture, x, y, z, own, choices.primaries});
            break;
          }
          case schema::LightKind::Sky:
            lies_in(color, of(PropertyId::HorizonColor), of(PropertyId::GroundColor));
            break;
          case schema::LightKind::Fill:
            if (light.automatic()) automatic_node = i;
            else if (choices.all_light) {
              if (largest(color * strength) > 0) out.stated_fills.push_back(name);
            } else world.fill.radiance += color * (strength * matte), fill_mirrored += color * (strength * glint), weighed = weighed || matte != glint;
            break;
          default: refuse("light of a kind this renderer does not know");
        }
        break;
      }
      case schema::NodeKind::Surface: {
        const schema::Surface& surface = *node.kind_as_Surface();
        const eval::EvaluatedNode& m = then[i];  // its material
        // Lines cover by themselves on a surface that is stated to be see-through, and fade with one that fades.
        const double fade = surface.lines() && node.parent() >= 0 ? then[std::size_t(node.parent())].opacity : 1;
        // One that has faded away still bounds the body that it is a side of, where that is cut.
        const bool gone = !eval::opacity_shows(surface.lines() ? fade : m.opacity);
        // The first of those that bound a body together; the first of them that is drawn stands for it.
        const std::uint32_t leader = surface.body() ? i : surface.body_with();
        if (gone && (cut_by[i].empty() || !together.contains(leader))) break;
        if (const double own = m[PropertyId::Opacity][0]; surface.lines() && own < 1 && own != stated_opacity(node)) {
          out.undrawn["fading-lines"].push_back(name);
          break;
        }
        bool drawn = true;
        const auto not_drawn = [&](const char* kind) { refuse(kind), drawn = false; };
        if (grouped[i]) not_drawn("surface in a group that shows as one picture");
        if (!cut_by[i].empty() && below[i].copies != ~0u) not_drawn("copies that a cutter cuts open");
        if (surface.source_type() > schema::SurfaceSource::SkinnedMesh) not_drawn("surface of a kind this renderer does not know");
        const bool formula = e.geometry.kind == eval::NodeGeometry::Kind::Kernel, moving = e.geometry.kind == eval::NodeGeometry::Kind::Shape;
        if (moving && below[i].copies != ~0u) not_drawn("copies of a mesh whose points move");
        if (!formula && !moving && e.geometry.kind != eval::NodeGeometry::Kind::Mesh) not_drawn("surface of a kind this renderer does not know");
        if (moving && !cut_by[i].empty()) not_drawn("mesh whose points move that a cutter cuts open");
        // Where a point of it lay at rest is said nowhere, which such a material may ask.
        if (moving && surface.shader() < nodes.size() && nodes.Get(surface.shader())->kind_as_Shader() && nodes.Get(surface.shader())->kind_as_Shader()->point() == schema::ShaderPoint::Matter)
          not_drawn("mesh whose points move, of a material that is told where it lies at rest");
        const bool layered = m[PropertyId::Coat][0] > 0 || m[PropertyId::Anisotropy][0] > 0 || largest(vec(m[PropertyId::Sheen])) > 0 || surface.strand();
        if (surface.strand() && world.surfaces != Surfaces::Defined) not_drawn("hair, whose matte part and mirror are not drawn apart");
        if (surface.inside() != 0xFFFFFFFFu && !gone) {  // by its skin already, cut or not
          const schema::Inside& inside = *nodes.Get(surface.inside())->kind_as_Inside();
          bool way = false;
          if (inside.shader() != 0xFFFFFFFFu) try {
              way = Shaders{*package.package(), then, package, kept_->shaders, kept_->images, out.shaders, choices.threads}.gives_way(inside.shader());
            } catch (const Refused& e) {
              not_drawn(e.what());
            }
          for (std::uint32_t k = surface.inside() + 1; k < nodes.size(); ++k)
            if (const schema::ShaderValue* v = nodes.Get(k)->kind_as_ShaderValue(); v && nodes.Get(k)->parent() == std::int64_t(surface.inside()) && v->field()->str() == "way")
              way = way || largest(vec(then[k][PropertyId::ShaderElement])) > 0;
          if (way) not_drawn("body that is seen into");
        }
        if (layered && surface.shader() != UINT32_MAX) not_drawn("coat, sheen, drawn-out gloss or hair of a material that is a package's shader");
        if (!drawn) break;
        Body body{.name = name,
                  .color = vec(m[PropertyId::BaseColor]),
                  .metalness = m[PropertyId::Metalness][0],
                  .roughness = m[PropertyId::Roughness][0],
                  .emission = vec(m[PropertyId::Emission]),
                  .double_sided = surface.double_sided(),
                  .casts_shadows = surface.casts_shadows(),
                  .specular = m[PropertyId::Specular][0],
                  .lights_others = surface.lights_others()};
        body.opacity = m.opacity, body.fade = fade, body.cut = surface.cut();
        body.coat = m[PropertyId::Coat][0], body.coat_roughness = m[PropertyId::CoatRoughness][0];
        body.anisotropy = m[PropertyId::Anisotropy][0], body.anisotropy_turn = m[PropertyId::AnisotropyTurn][0];
        body.sheen = vec(m[PropertyId::Sheen]), body.sheen_roughness = m[PropertyId::SheenRoughness][0];
        body.strand = surface.strand(), body.scale_tilt = surface.scale_tilt();
        for (std::uint32_t k = 0; surface.maps() && k < surface.maps()->size(); ++k)
          body.images.push_back(image_of(*surface.maps()->Get(k), m.paints->maps.at(k), [&](const ir::Hash& h) -> std::shared_ptr<const Image>& { return kept_->images[h]; }, evaluator));
        body.rest = at_rest(surface, m);
        bool asks_depth = false;
        std::uint32_t reads = 0;
        body.display_referred = e.domain == schema::RadiometricDomain::DisplayReferred;
        if (surface.shader() != UINT32_MAX) {
          try {
            Shaders shaders{*package.package(), then, package, kept_->shaders, kept_->images, out.shaders, choices.threads};
            const schema::Shader& shader = shaders.shader(surface.shader());
            reads = shaders.built(shader).reads(), body.looks_at_base = reads & eval::kUsesBase;
            if (shader.point() == schema::ShaderPoint::Matter) {
              const bool on_faces = !cut_by[i].empty() && leader != 0xFFFFFFFFu && (body.looks_at_base || !(states(i, PropertyId::CutColor) || surface.inside() != 0xFFFFFFFFu));
              body.written = shaders.made_of(surface.shader(), {.rest = body.rest, .light = body.emission, .metalness = body.metalness, .roughness = body.roughness});
              asks_depth = on_faces && shaders.asks_depth(surface.shader());
            } else body.written = shaders.written(surface.shader());
          } catch (const Refused& e) {
            out.undrawn[e.what()].push_back(name);
            break;
          }
        }
        body.clear = clear_of(surface);
        if (body.clear && !cut_by[i].empty()) not_drawn("clear body that a cutter cuts open");
        if (body.clear && grouped[i]) not_drawn("clear body in a group that shows as one picture");
        if (!drawn) break;
        const schema::ColorBy* by = surface.color_by();
        if (by) body.palette = palette_of(*by, m[PropertyId::ColorByShare][0], *package.package(), i, then);
        body.node = i, body.place = place;
        body.cut_by.assign(cut_by[i].begin(), cut_by[i].end()), body.solid = leader != 0xFFFFFFFFu && !gone && !body_of.contains(leader);
        if (const auto first = body_of.find(leader); first != body_of.end()) body.with = first->second;
        else if (gone) faded[leader].push_back(world.bodies.size());
        if (body.solid) {
          Vec colors{1, 1, 1}, glows{1, 1, 1};
          for (const SurfaceImage& image : body.images) {
            if (image.kind == SurfaceImage::Kind::Color) colors = mean_of(*image.image);
            if (image.kind == SurfaceImage::Kind::Emission) glows = mean_of(*image.image);
          }
          body.cut_color = body.color * colors, body.cut_emission = body.emission * glows;
          const auto stated = [&](const Vec& c) { body.cut_color = c, body.cut_emission = c * largest(body.cut_emission), body.cut_stated = true; };
          if (states(i, PropertyId::CutColor)) stated(vec(m[PropertyId::CutColor]));
          if (surface.inside() != 0xFFFFFFFFu && !body.cut_by.empty()) {
            const schema::Inside& inside = *nodes.Get(surface.inside())->kind_as_Inside();
            std::optional<Vec> light;
            for (std::uint32_t k = surface.inside() + 1; k < nodes.size(); ++k) {
              const schema::ShaderValue* v = nodes.Get(k)->kind_as_ShaderValue();
              if (!v || nodes.Get(k)->parent() != std::int64_t(surface.inside())) continue;
              const Vec value = vec(then[k][PropertyId::ShaderElement]);
              if (v->field()->str() == "color") stated(value);
              else if (v->field()->str() == "light") light = value;
              else if (v->field()->str() != "way") throw std::runtime_error(name + ": an inside's value of a name that there is none of: " + v->field()->str());
            }
            if (inside.shader() != 0xFFFFFFFFu) {
              const bool by_image = std::any_of(body.images.begin(), body.images.end(), [](const SurfaceImage& of) { return of.kind == SurfaceImage::Kind::Emission; });
              try {
                Shaders shaders{*package.package(), then, package, kept_->shaders, kept_->images, out.shaders, choices.threads};
                asks_depth = asks_depth || shaders.asks_depth(inside.shader());
                body.matter = shaders.made_of(
                    inside.shader(), {.rest = body.rest, .light = light ? *light : by_image || body.written ? Vec{} : body.emission, .metalness = body.metalness, .roughness = body.roughness});
              } catch (const Refused& e) {
                not_drawn(e.what());
              }
            } else if (light) body.cut_emission = body.inside_light = *light;
            if (!drawn) break;
          }
          body_of[leader] = int(world.bodies.size());
          if (asks_depth) deep.push_back(world.bodies.size());
          for (const std::size_t k : faded[leader]) world.bodies[k].with = body_of[leader];
        }
        if (const schema::SurfaceLines* l = surface.lines(); l && formula) {
          if (choices.grid) throw Refused("--grid, of a surface with lines");
          const double height = scene.frame_size()->y();
          body.lines = SurfaceLines{.count = {l->u(), l->v()}, .from = e[PropertyId::TrimStart][0], .to = e[PropertyId::TrimEnd][0], .color = decode(vec(l->color())),
                                    .opacity = l->opacity(), .width = l->width() / height, .pixel = 1.0 / choices.height};
        }
        if (gone) body.opacity = 0, body.lines.reset();
        if (formula) formulas.push_back({i, world.bodies.size()});  // once the camera is known
        else if (moving) {
          body.shape = kept_->moved(package, evaluator, i, e.geometry, choices);
          if (by && !body.shape->colors.empty()) throw Refused("a palette on a mesh with colours of its corners");
          if (reads & eval::kReadsValue && body.shape->values.empty()) not_drawn("material that reads a number at each point, on a mesh that has none");
          if (reads & eval::kReadsColor && body.shape->colors.empty()) not_drawn("material that reads a colour at each corner, on a mesh that has none");
          if (!drawn) break;
        } else {
          const bool numbers = by && by->value() != schema::SurfaceValue::Vertex;
          std::shared_ptr<const Shape>& kept = kept_->meshes[{e.geometry.resource, by ? i : ~0u}];
          if (!kept) {
            const auto bytes = evaluator.resource(e.geometry.resource);
            if (!bytes) throw std::runtime_error(name + ": a mesh the package does not hold");
            const schema::MeshData& mesh = *flatbuffers::GetRoot<schema::MeshData>(bytes->data());
            auto shape = shape_of(mesh);
            // The format refuses the two together, and does not say how they would mix.
            if (by && !shape->colors.empty()) throw Refused("a palette on a mesh with colours of its corners");
            if (by || (mesh.values() && mesh.values()->size()))  // a coordinate in the surface's own space, or the mesh's numbers, which a shader reads too
              for (std::uint32_t k = 0; k < shape->points.size(); ++k)
                shape->values.push_back(numbers ? shape->points[k][int(by->value())] : (*mesh.values())[k]);
            kept = std::move(shape);
          }
          body.shape = kept;
        }
        if (!formula) {
          const std::shared_ptr<const Shape>& kept = body.shape;
          if ((body.anisotropy > 0 || body.strand) && kept->tangents.size() != kept->points.size()) {
            refuse(body.strand ? "hair on a mesh without tangents" : "gloss drawn out one way on a mesh without tangents");
            break;
          }
        }
        if (below[i].copies == ~0u) {
          world.bodies.push_back(std::move(body)), of_node.push_back(i);
          break;
        }
        if (formula) {
          formulas.pop_back(), refuse("copies of a surface given by a formula");
          break;
        }
        // One for each row that is there.
        const schema::Copies& c = *nodes.Get(below[i].copies)->kind_as_Copies();
        const Place in = Place::of(now.nodes[below[i].copies].world);
        const std::optional<Place> back = back_of(in);
        const eval::RowTables& tables = *kept_->rows;
        const std::uint32_t rows = nodes.Get(c.table())->kind_as_Table()->rows();
        if (!back) {
          refuse("copies that are pressed flat");
          break;
        }
        const Place from = after(*back, place);
        for (std::uint32_t row = 0; row < rows; ++row) {
          const std::optional<Place> stands = copied(i, row, in, from, instant);
          if (!stands) continue;
          Body one = body;
          one.name += " row " + std::to_string(row), one.node = below[i].first + row, one.of = i, one.row = row;
          one.place = *stands;
          bool there = true;
          const auto own = [&](PropertyId id, auto&& take) {
            const std::uint32_t column = tables.own(i, id);
            if (column == eval::kNone) return;
            std::array<double, 4> v{};
            // As the shutter opens, or now of a row that comes in while it is open.
            const auto to = std::span(v).first(tables.width(c.table(), column));
            if (tables.value(c.table(), column, row, opened, to) || tables.value(c.table(), column, row, instant, to)) take(v);
            else there = false;
          };
          own(PropertyId::BaseColor, [&](const auto& v) { one.color = vec(v); });
          own(PropertyId::Emission, [&](const auto& v) { one.emission = vec(v); });
          own(PropertyId::Metalness, [&](const auto& v) { one.metalness = v[0]; });
          own(PropertyId::Roughness, [&](const auto& v) { one.roughness = v[0]; });
          if (there) world.bodies.push_back(std::move(one)), of_node.push_back(i);
        }
        break;
      }
      case schema::NodeKind::Density: {
        const schema::Density& d = *node.kind_as_Density();
        if (choices.leave_out.contains("air")) {
          refuse("air");
          break;
        }
        if (grouped[i]) {
          refuse("light or mist in a group that shows as one picture");
          break;
        }
        const double strength = std::max(e[PropertyId::Strength][0], 0.0), opacity = std::clamp(double(e.opacity), 0.0, 1.0);
        using Kind = Density::Kind;
        Density air{.name = name, .place = place, .covers = d.covers(), .display_referred = e.domain == schema::RadiometricDomain::DisplayReferred,
                    .color = vec(e[PropertyId::LightColor]), .core = d.core(), .height = d.height()};
        if (!air.display_referred) air.color = lit_in(choices.primaries, air.color);
        switch (d.kind()) {
          case schema::DensityKind::Ball: air.kind = Kind::Ball; break;
          case schema::DensityKind::Halo: air.kind = Kind::Halo; break;
          case schema::DensityKind::Haze: air.kind = Kind::Haze, air.covers = true; break;
          case schema::DensityKind::Cone: air.kind = Kind::Cone; break;
          case schema::DensityKind::Shaft: air.kind = Kind::Shaft; break;
          default: refuse("light or mist of a kind this renderer does not know"); continue;
        }
        air.amount = strength * (air.covers && air.kind != Kind::Haze ? -std::log1p(-std::min(opacity, 0.9999)) : opacity);
        air.node = i;
        if (air.amount > 0) world.air.push_back(air);
        break;
      }
      case schema::NodeKind::Copies: break;  // its surfaces bring one for each row
      case schema::NodeKind::Lines: {
        const schema::Lines& lines = *node.kind_as_Lines();
        const bool drawn = e.domain == schema::RadiometricDomain::DisplayReferred;
        if (!eval::opacity_shows(shown.opacity * (drawn ? shown[PropertyId::StrokeOpacity][0] : 1))) break;
        if (grouped[i]) refuse("lines in a group that shows as one picture");
        else if (lines.casts_shadows()) refuse("lines in space that cast shadows");
        else if (!drawn && says(node, i, scene, PropertyId::BaseColor) && largest(vec(shown[PropertyId::BaseColor])) > 0) refuse("lines in space that lamps light");
        else {
          lined.push_back(i);
          if (choices.mirror_steps || choices.all_light) out.undrawn["mirrored-line"].push_back(name);
        }
        break;
      }
      default: refuse("node of a kind this renderer does not know");
    }
  }
  const auto flat = [&](const char* kind, const std::vector<std::string>& shown, auto&& take) {
    if (shown.empty()) return;
    if (choices.leave_out.contains(kind)) {
      out.undrawn[kind] = shown;
      return;
    }
    try {
      take();
    } catch (const Refused& e) {
      out.undrawn[kind].push_back(e.what());
    }
  };
  flat("overlay", over, [&] {
    Drawing picture = screen_picture(package, evaluator, now, choices.width, choices.height);
    if (picture.draws.empty()) return;
    out.traced += picture.traced.size();
    if (!picture.traced.empty()) out.traced_departure = std::max(out.traced_departure, choices.height * 0x1p-16);
    const auto laid = [&](std::shared_ptr<const Laid>& kept, Drawing&& picture) -> std::shared_ptr<const Over> {
      if (picture.draws.empty()) return nullptr;
      if (!kept || !(kept->picture() == picture)) kept = std::make_shared<const Laid>(std::move(picture), choices.threads);
      return kept;
    };
    if (choices.under_finish && scene.finish() < nodes.size() && nodes.Get(scene.finish())->kind_as_FrameFinish()) {
      const auto* over = nodes.Get(scene.finish())->kind_as_FrameFinish()->over();
      const auto fixed = [&](std::size_t k) {
        for (std::int64_t i = picture.draws[k].node; over && i >= 0; i = nodes.Get(std::uint32_t(i))->parent())
          if (std::find(over->begin(), over->end(), std::uint32_t(i)) != over->end()) return true;
        return false;
      };
      const std::size_t from = eval::over_finish(picture.draws.size(), fixed, [&](auto&& take) {
        for (std::uint32_t g = 1; g < picture.groups.size(); ++g) {
          std::size_t first = picture.draws.size(), last = 0;
          for (std::size_t k = 0; k < picture.draws.size(); ++k)
            for (std::uint32_t in = picture.draws[k].group; in; in = picture.groups[in].parent)
              if (in == g) first = std::min(first, k), last = k + 1;
          if (first < last) take(first, last);
        }
      });
      // What is fixed to the frame ends at white; what lies under the finish does not.
      Drawing above = std::exchange(picture, screen_picture(package, evaluator, now, choices.width, choices.height, true));
      if (above.draws.size() != picture.draws.size()) throw std::logic_error("a picture that is not held at white has other drawings");
      above.draws.erase(above.draws.begin(), above.draws.begin() + std::ptrdiff_t(from)), picture.draws.resize(from);
      out.fixed = laid(kept_->fixed, std::move(above));
    }
    out.overlay = laid(kept_->overlay, std::move(picture));
  });
  flat("card", carded, [&] {
    if (eye < 0) throw std::runtime_error("a scene with cards and no camera");
    const eval::EvaluatedScene& drawings = opening ? kept_->held : now;
    // Their boxes tell how large each is seen; then each is drawn four times as large, so that its chords cannot show.
    std::map<double, std::vector<std::uint32_t>> scales;
    const bool mirrors = choices.mirror_steps || choices.all_light || std::ranges::any_of(world.bodies, [](const Body& b) { return b.clear.has_value(); });
    for (const reference::Card& c : cards(package, evaluator, drawings, 1, choices.under_finish)) {
      if (!choices.cards_mirror && mirrors) out.undrawn["mirrored-card"].push_back(name_of(*nodes.Get(c.node), c.node));  // also behind the camera
      const double seen = seen_scale(c, Place::of(now.nodes[c.node].world), world.camera, choices);
      if (!(seen > 0) || !std::isfinite(seen)) {
        // Mirrors may show what the camera doesn't: as finely as any is drawn.
        if (mirrors) scales[std::exp2(std::floor(std::log2(8192 / (std::max(c.box[2] - c.box[0], c.box[3] - c.box[1]) + 1))))].push_back(c.node);
        continue;
      }
      if (const double unit = std::max(length(Place::of(now.nodes[c.node].world).x), length(Place::of(now.nodes[c.node].world).y)); !c.picture.traced.empty()) {
        out.traced += c.picture.traced.size();  // each within that share of the frame's height, in metres of the world
        out.traced_departure = std::max(out.traced_departure, scene.frame_size()->y() * 0x1p-16 * seen / unit);
      }
      const double size = std::max(c.box[2] - c.box[0], c.box[3] - c.box[1]) + 1;
      const double scale = std::exp2(std::min(std::ceil(std::log2(4 * seen)), std::floor(std::log2(8192 / size))));
      scales[scale].push_back(c.node);
      out.chords = std::max(out.chords, 0.0005 * seen / scale);
    }
    std::map<std::pair<std::uint32_t, std::size_t>, std::shared_ptr<const Drawn>> sheets;
    std::map<std::uint32_t, std::vector<scene::Card>> found;
    for (const auto& [scale, these] : scales)
      for (reference::Card& c : cards(package, evaluator, drawings, scale, choices.under_finish)) {
        if (std::find(these.begin(), these.end(), c.node) == these.end()) continue;
        std::vector<Drawing> parts;
        if (choices.card_paths) parts = parted(c.picture);
        else parts.push_back(std::move(c.picture));
        for (std::size_t k = 0; k < parts.size(); ++k) {
          const auto box = parts.size() == 1 ? c.box : reach_of(parts[k], c.box);
          const std::pair key{c.node, k};
          const auto before = kept_->sheets.find(key);
          sheets[key] = before != kept_->sheets.end() && before->second->is(parts[k], c.origin, scale)
                            ? before->second
                            : std::make_shared<const Drawn>(std::move(parts[k]), c.origin, scale, choices.threads);
          found[c.node].push_back({.name = name_of(*nodes.Get(c.node), c.node),
                                   .node = c.node,
                                   .sheet = sheets[key],
                                   .box = {(box[0] - c.origin.x) / scale, (c.origin.y - box[3]) / scale, (box[2] - c.origin.x) / scale,
                                           (c.origin.y - box[1]) / scale},
                                   .place = Place::of(now.nodes[c.node].world),
                                   .display_referred = c.display_referred});
        }
      }
    kept_->sheets = std::move(sheets);
    for (auto& [node, some] : found) world.cards.insert(world.cards.end(), some.begin(), some.end());
    // Drawings mirror and annotations do not, and nothing in a package tells which of them a card is.
    if (!choices.cards_mirror && mirrors)
      for (scene::Card& c : world.cards) c.mirrored = false;
  });
  // One that shuts the camera in is seen from within.
  for (std::size_t b = 0; b < world.bodies.size() && eye >= 0; ++b) {
    const std::uint32_t node = of_node[b];
    const schema::Surface& surface = *nodes.Get(node)->kind_as_Surface();
    if (!surface.closed() || surface.double_sided() || below[node].copies != ~0u) continue;
    eval::Bounds box = now.nodes[node].local_bounds;
    if (const auto* whole = surface.closed_box(); whole && whole->size() == 6)
      for (std::uint32_t k = 0; k < 3; ++k) box.min[k] = whole->Get(k), box.max[k] = whole->Get(k + 3);
    const eval::EvaluatedNode& c = now.nodes[std::size_t(eye)];
    const auto from = eval::eye_box(c, c.world, nodes.Get(std::uint32_t(eye))->kind_as_Camera()->projection(), {scene.frame_size()->x(), scene.frame_size()->y()});
    if (eval::holds_eye(box, now.nodes[node].world, from)) out.around_the_eye.insert(world.bodies[b].node);
  }
  if (eye < 0 && !(world.bodies.empty() && world.air.empty() && lined.empty())) throw std::runtime_error("a scene with surfaces and no camera");
  for (const std::uint32_t i : lined) {
    const schema::Lines& of = *nodes.Get(i)->kind_as_Lines();
    const eval::RowTables& tables = *kept_->rows;
    const eval::EvaluatedNode& look = then[i];
    const std::uint32_t rows = nodes.Get(of.table())->kind_as_Table()->rows(), copies = below[i].copies;
    const bool in_picture = of.width_in() == schema::LineWidth::Frame;
    Line made;
    made.name = name_of(*nodes.Get(i), i), made.node = i, made.in_picture = in_picture, made.covers = of.covers();
    made.cap = of.cap() == schema::LineCap::Butt ? Line::Cap::Butt : of.cap() == schema::LineCap::Square ? Line::Cap::Square : Line::Cap::Round;
    made.display_referred = now.nodes[i].domain == schema::RadiometricDomain::DisplayReferred;
    made.times = made.display_referred ? decode(vec(look[PropertyId::StrokeColor])) : vec(look[PropertyId::Emission]);
    made.encoded = of.color() != eval::kNone && tables.kind(of.table(), of.color()) == schema::ColumnKind::Color;
    const double opacity = look.opacity * (made.display_referred ? look[PropertyId::StrokeOpacity][0] : 1);

    // Seen for a share of the shutter about its middle, it stands where it does at a moment that much nearer to that. And with a
    // limit to its smear its poses in the picture stay about the middle one.
    struct Moment {
      const eval::EvaluatedScene* scene;
      eval::RowTables::Instant at;
      Camera camera;
    };
    const auto moment = [&](std::int64_t t) -> Moment {
      const eval::EvaluatedScene* s = &now;
      if (t != flicks) {
        const auto [it, fresh] = kept_->moments.try_emplace(t);
        if (fresh) it->second = evaluator.evaluate(t);
        s = &it->second;
      }
      const eval::EvaluatedNode& c = s->nodes[std::size_t(eye)];
      Camera camera = world.camera;
      camera.place = Place::of(c.world), camera.height = camera.perspective ? 2 * std::tan(c[PropertyId::VerticalFov][0] / 2) : c[PropertyId::OrthoHeight][0];
      for (std::size_t k = 0; k < 2; ++k) camera.shift[k] = c[PropertyId::LensShift][k] / scene.frame_size()->y();
      return {s, {t, s->reads}, camera};
    };
    const auto& shutter = choices.shutter;
    const double share = std::clamp(look[PropertyId::MotionBlur][0], 0.0, 1.0), middle = shutter ? (double((*shutter)[0]) + double((*shutter)[1])) / 2 : double(flicks);
    const auto nearer = [&](double t) { return std::int64_t(std::llround(middle + share * (t - middle))); };
    const std::int64_t seen_at = shutter ? nearer(double(flicks)) : flicks;
    const bool held = shutter && of.most_smear() > 0;
    if (kept_->moments.size() > 64) kept_->moments.clear();  // not later: what is gathered here points into them
    std::vector<Moment> moments{moment(seen_at)};
    if (held)
      for (const double t : {middle, double((*shutter)[0]), double((*shutter)[1])}) moments.push_back(moment(nearer(t)));

    struct Pose {
      bool there = false;
      Vec world;
      double x = 0, y = 0, deep = 0;  // in the picture, in its heights
    };
    std::uint32_t number = 0;  // of the node's lines, its copies' too
    for (std::uint32_t copy = 0; copy < (copies == ~0u ? 1 : nodes.Get(nodes.Get(copies)->kind_as_Copies()->table())->kind_as_Table()->rows()); ++copy) {
      const auto stands = [&](const Moment& m) -> std::optional<Place> {
        const Place own = Place::of(m.scene->nodes[i].world);
        if (copies == ~0u) return own;
        const Place in = Place::of(m.scene->nodes[copies].world);
        const std::optional<Place> back = back_of(in);
        if (!back) throw Refused("lines whose copies are pressed flat");
        return copied(i, copy, in, after(*back, own), m.at);
      };
      std::vector<std::vector<Pose>> poses;
      double grown = 1;
      for (const Moment& m : moments) {
        const std::optional<Place> place = stands(m);
        if (&m == &moments[0] && place) grown = std::cbrt(std::fabs(place->determinant()));
        std::vector<Pose> all(rows);
        for (std::uint32_t row = 0; row < rows && place; ++row) {
          std::array<double, 3> at{};
          double shown = 1;
          if (!tables.value(of.table(), of.place(), row, m.at, at)) continue;
          if (of.shown() != eval::kNone && (!tables.value(of.table(), of.shown(), row, m.at, {&shown, 1}) || shown == 0)) continue;
          Pose& p = all[row];
          p.there = true, p.world = place->point({at[0], at[1], at[2]});
          const Vec in = p.world - m.camera.place.at;
          p.deep = -dot(in, m.camera.place.z);
          const double size = m.camera.height * (m.camera.perspective ? p.deep : 1);
          p.x = dot(in, m.camera.place.x) / size + m.camera.shift[0], p.y = dot(in, m.camera.place.y) / size + m.camera.shift[1];
        }
        poses.push_back(std::move(all));
      }
      const std::vector<Pose>& here = poses[0];
      // What a row says as the shutter opens, or now of one that comes in while it is open.
      const auto says = [&](std::uint32_t column, std::uint32_t row, std::span<double> to) { return column == eval::kNone || tables.value(of.table(), column, row, opened, to) || tables.value(of.table(), column, row, instant, to); };
      const auto line_of = [&](std::uint32_t row) {
        double v = 0;
        says(of.line(), row, {&v, 1});
        return v;
      };
      const auto point = [&](std::uint32_t row, std::uint32_t first, std::uint32_t last, bool closed) {  // of the part from `first` to `last`
        Line::Point p;
        double width = 1, light = 1;
        std::array<double, 4> color{1, 1, 1, 1};
        says(of.width(), row, {&width, 1}), says(of.light(), row, {&light, 1});
        if (of.color() != eval::kNone) says(of.color(), row, std::span(color).first(tables.width(of.table(), of.color())));
        p.width = width * look[PropertyId::StrokeWidth][0] * look.stroke_scale * (in_picture ? 1 / scene.frame_size()->y() : grown);
        p.color = made.encoded ? decode(vec(color)) : vec(color), p.opacity = color[3] * opacity, p.much = light;
        const Pose& now_ = here[row];
        double x = now_.x, y = now_.y;
        if (held && poses[1][row].there && poses[2][row].there && poses[3][row].there) {
          const Pose &mid = poses[1][row], &from = poses[2][row], &to = poses[3][row];
          const bool perspective = world.camera.perspective;
          double dx = to.x - from.x, dy = to.y - from.y, across = std::hypot(dx, dy);
          const std::uint32_t left = row > first ? row - 1 : closed ? last : row, right = row < last ? row + 1 : closed ? first : row;
          const std::uint32_t before = poses[1][left].there ? left : row, next = poses[1][right].there ? right : row;
          const double tx = poses[1][next].x - poses[1][before].x, ty = poses[1][next].y - poses[1][before].y, along = std::hypot(tx, ty);
          if (!of.dots() && along > 0) across = std::fabs(dx * ty - dy * tx) / along;
          const double wide = std::max(in_picture ? p.width : p.width / (moments[1].camera.height * (perspective ? mid.deep : 1)), world.camera.pixel);
          if (const double f = of.most_smear() * wide / across; f < 1 && (!perspective || std::min({mid.deep, from.deep, to.deep, now_.deep}) > 0)) x = mid.x + f * (x - mid.x), y = mid.y + f * (y - mid.y);
        }
        p.at = now_.world;
        if (x != now_.x || y != now_.y || seen_at != flicks) {
          // Where this instant's camera has that place of the picture, as deep.
          const double size = world.camera.height * (world.camera.perspective ? now_.deep : 1);
          p.at = world.camera.place.point({(x - world.camera.shift[0]) * size, (y - world.camera.shift[1]) * size, -now_.deep});
        }
        if (!in_picture) p.width *= world.camera.height / moments[0].camera.height;  // as wide in the picture as at the moment it is seen at
        return p;
      };
      const eval::EvaluatedNode& moves = moments[0].scene->nodes[i];
      for (std::uint32_t first = 0; first < rows;) {
        if (!here[first].there) {
          ++first;
          continue;
        }
        // The rows that hang together from here on; each part is a line of its own.
        std::uint32_t last = first;
        if (!of.dots())
          while (last + 1 < rows && here[last + 1].there && line_of(last + 1) == line_of(first)) ++last;
        const bool whole = (first == 0 || line_of(first - 1) != line_of(first)) && (last + 1 == rows || line_of(last + 1) != line_of(last));
        const std::uint32_t many = last - first + 1, start_row = first;
        first = last + 1;
        double from = moves[PropertyId::TrimStart][0], to = moves[PropertyId::TrimEnd][0];
        if (of.start() != eval::kNone) tables.value(of.table(), of.start(), start_row, moments[0].at, {&from, 1});
        if (of.end() != eval::kNone) tables.value(of.table(), of.end(), start_row, moments[0].at, {&to, 1});
        from = std::clamp(from, 0.0, 1.0), to = std::clamp(to, 0.0, 1.0);
        if (!(to > from)) continue;
        Line line = made;
        line.row = number++;
        if (many == 1) {
          line.dot = true, line.points = {point(start_row, start_row, start_row, false)};
          world.lines.push_back(std::move(line));
          continue;
        }
        const bool closed = of.closed() && whole && many > 2;
        std::vector<double> at;
        std::vector<Line::Point> points;
        for (std::uint32_t k = 0; k < many; ++k) {
          double v = double(k) / (closed ? many : many - 1);
          if (of.along() != eval::kNone) says(of.along(), start_row + k, {&v, 1});
          at.push_back(v), points.push_back(point(start_row + k, start_row, last, closed));
        }
        if (closed && from <= 0 && to >= 1) line.closed = true, line.points = std::move(points);
        else {
          if (closed) at.push_back(1), points.push_back(points.front());
          for (std::size_t k = 0; k + 1 < points.size(); ++k) {
            if (at[k + 1] < from || at[k] > to) continue;
            const double width = at[k + 1] - at[k], a = width > 0 ? std::max(0.0, (from - at[k]) / width) : 0, b = width > 0 ? std::min(1.0, (to - at[k]) / width) : 1;
            if (!(b > a)) continue;
            if (line.points.empty()) line.points.push_back(a > 0 ? between(line, points[k], points[k + 1], a) : points[k]);
            line.points.push_back(b < 1 ? between(line, points[k], points[k + 1], b) : points[k + 1]);
          }
          if (line.points.size() < 2) continue;
        }
        world.lines.push_back(std::move(line));
      }
    }
  }
  for (const auto& [node, at] : formulas) {
    const schema::Surface& surface = *nodes.Get(node)->kind_as_Surface();
    const schema::ParametricSurface& p = *surface.source_as_ParametricSurface();
    const schema::ColorBy* by = surface.color_by();
    if (!kept_->graph) kept_->open(package);
    const bool numbered = by && by->value() == schema::SurfaceValue::Formula;
    std::vector<std::uint32_t> outputs{p.x(), p.y(), p.z()};
    if (numbered) outputs.push_back(by->formula());
    // Of numbers that a shader makes, those of this instant stand in their place.
    const bool reads_made = std::ranges::any_of(outputs, [&](std::uint32_t k) { return kept_->facts[k].made; });
    std::vector<std::shared_ptr<const void>> made;
    const eval::Graph* graph = &*kept_->graph;
    std::span<const eval::NodeFacts> facts = kept_->facts;
    std::optional<GridsMade> grids;
    if (reads_made) try {
        Shaders shaders{*package.package(), now.nodes, package, kept_->shaders, kept_->images, out.shaders, choices.threads};
        grids.emplace(*kept_->graph, outputs, *package.package(), [&](std::uint32_t field, std::uint32_t column) { return shaders.made_numbers(field, column); });
        graph = &grids->graph, facts = grids->facts, outputs = grids->outputs, made = grids->read;
      } catch (const Refused& e) {
        out.undrawn[e.what()].push_back(world.bodies[at].name);
        world.bodies[at].shape = std::make_shared<Shape>();
        continue;
      }
    Reader::Kept::Traced& kept = kept_->formulas[node];
    std::vector<double> inputs = evaluator.surface_inputs(node, now);
    if (kept.shape && inputs == kept.inputs && made == kept.made && !(numbered && (kept_->facts[by->formula()].has_time || kept_->facts[by->formula()].has_read))) {
      // The same surface, but perhaps larger or nearer than when it was cut.
      const double off = departure(p, *(kept.shape->formula ? kept.shape->formula : kept.formula), world.bodies[at].place, world.camera, choices, kept.cells).most();
      if (choices.grid || off <= std::max(kDeparture, kept.departure)) {
        out.departure = std::max(out.departure, off);
        world.bodies[at].shape = kept.shape;
        continue;
      }
    }
    std::string error;
    auto program = eval::Program::compile(*graph, outputs, 2, error, facts);
    if (!program) throw std::runtime_error(world.bodies[at].name + ": " + error);
    auto shape = std::make_shared<Shape>();
    std::optional<eval::Program> lit;
    if (const Smoothed smooth(*graph, facts, std::span(outputs).first(3)); !smooth.outputs.empty()) {
      lit = eval::Program::compile(smooth.graph, smooth.outputs, 2, error, smooth.facts);
      if (!lit) throw std::runtime_error(world.bodies[at].name + ": " + error);
    }
    shape->formula = std::make_shared<Expression>(std::move(*program), std::move(lit), eval::FrameGrid::seconds(flicks), now.reads,
                                                  std::array{p.u_min(), p.u_max(), p.v_min(), p.v_max()}, by ? int(by->value()) : -1);
    const auto formula = shape->formula;
    Cells cells;
    const double off = take_formula(p, world.bodies[at].place, world.camera, choices, cells, *shape);
    out.departure = std::max(out.departure, off);
    kept = {std::move(inputs), shape, formula, std::move(cells), off, std::move(made)};
    world.bodies[at].shape = shape;
  }
  out.formulas = formulas.size();
  for (const std::size_t first : deep) {
    Reader::Kept::Skinned made;
    for (std::size_t k = 0; k < world.bodies.size(); ++k)
      if (k == first || world.bodies[k].with == int(first)) made.of.push_back({world.bodies[k].shape, world.bodies[k].rest});
    Reader::Kept::Skinned& kept = kept_->skins[world.bodies[first].node];
    if (!kept.skin || kept.of != made.of) {
      std::vector<Triangle> all;
      for (const auto& [shape, rest] : made.of) {
        const bool turned = rest.determinant() < 0;  // its front stays its front
        for (const auto& t : shape->triangles) {
          const Vec a = rest.point(shape->points[t[0]]), b = rest.point(shape->points[t[1]]), c = rest.point(shape->points[t[2]]);
          all.push_back({a, turned ? c : b, turned ? b : c, 0, std::uint32_t(all.size())});
        }
      }
      try {
        made.skin = std::make_shared<const Skin>(std::move(all), choices.threads);
      } catch (const std::runtime_error& e) {
        throw Refused(world.bodies[first].name + ": how deep a place lies in " + e.what());
      }
      kept = std::move(made);
    }
    world.bodies[first].skin = kept.skin;
  }
  // Whether a node is `above`, or lies below it.
  const auto below_of = [&](std::uint32_t node, std::uint32_t above) {
    for (std::int64_t k = node; k >= 0; k = nodes.Get(std::uint32_t(k))->parent())
      if (k == above) return true;
    return false;
  };
  const auto things = [&](const schema::Things& t) {
    if (!t.only() && !t.but()) return Things{};
    const auto among = [&](std::uint32_t node) {
      const auto one_of = [&](const auto* list) { return std::any_of(list->begin(), list->end(), [&](std::uint32_t above) { return below_of(node, above); }); };
      return (!t.only() || one_of(t.only())) && !(t.but() && one_of(t.but()));
    };
    Things out{.all = false};
    for (std::uint32_t b = 0; b < of_node.size(); ++b)
      if (among(of_node[b])) out.bodies.push_back(b);
    for (std::uint32_t c = 0; c < world.cards.size(); ++c)
      if (among(world.cards[c].node)) out.cards.push_back(c);
    for (std::uint32_t a = 0; a < world.air.size(); ++a)
      if (among(world.air[a].node)) out.air.push_back(a);
    return out;
  };
  for (std::size_t b = 0; b < world.bodies.size(); ++b)
    if (Body& body = world.bodies[b]; body.written && body.written->painted())
      if (const auto* named = nodes.Get(nodes.Get(of_node[b])->kind_as_Surface()->shader())->kind_as_Shader()->lamps())
        for (const std::uint32_t node : *named) {
          const auto at = std::find(lamps.begin(), lamps.end(), nodes.Get(node)->kind_as_Light());
          body.told_of.push_back(at == lamps.end() ? ~0u : std::uint32_t(at - lamps.begin()));
        }
  for (std::size_t k = 0; k < lamps.size(); ++k) {
    const schema::Light& light = *lamps[k];
    Lamp& lamp = world.lamps[k];
    if (light.lights()) lamp.lights = things(*light.lights());
    lamp.casts = light.casts() ? things(*light.casts()) : lamp.lights, lamp.housed = light.stands_in() != UINT32_MAX;
    for (std::uint32_t b = 0; b < of_node.size() && light.stands_in() != UINT32_MAX; ++b)
      if (below_of(of_node[b], light.stands_in())) lamp.stands_in.push_back(b);
    for (std::uint32_t a = 0; a < world.air.size() && light.stands_in() != UINT32_MAX; ++a)
      if (below_of(world.air[a].node, light.stands_in())) lamp.stands_in_air.push_back(a), world.air[a].pictures = true;
  }
  // What is not drawn beside a clear body, and what no clear body is.
  const bool clears = std::ranges::any_of(world.bodies, [](const Body& b) { return b.clear.has_value(); });
  if (clears) {
    for (const Body& b : world.bodies) {
      if (b.strand) out.undrawn["hair beside a clear body"].push_back(b.name);
      if (b.written && b.written->painted()) out.undrawn["painted surface beside a clear body"].push_back(b.name);
      if (!b.clear || b.clear->thin) continue;
      const auto [it, first] = kept_->closed.try_emplace(b.shape, true);
      if (first) it->second = closed(*b.shape);
      if (!it->second) out.undrawn["clear body with an open edge, and not thin"].push_back(b.name);
    }
    for (const Line& l : world.lines) out.undrawn["line beside a clear body"].push_back(l.name);
    for (const Density& d : world.air)
      if (d.spreads()) out.undrawn["mist that spreads light beside a clear body"].push_back(d.name);
    // No mist is in a clear body, and a way through one that doesn't turn it isn't asked where it is in that.
    for (const Body& b : world.bodies)
      if (!world.air.empty() && b.clear && !b.clear->thin && std::fabs(b.clear->index - 1) < 1e-6) out.undrawn["clear body that bends nothing, in a mist"].push_back(b.name);
  }
  world.all_light = choices.all_light, world.primaries = choices.primaries;
  // A sky or an environment that casts sends light on though no fill asks for it. And under suns with nothing else about them an
  // automatic fill has a little light of its own, from far off. What a scene has counts here whether it shows at the instant or not.
  bool skies = false, casts = false, stated = false;
  for (const schema::Node* n : nodes)
    if (const schema::Light* l = n->kind_as_Light()) {
      const bool sky = l->kind() == schema::LightKind::Sky || l->kind() == schema::LightKind::Environment, fill = l->kind() == schema::LightKind::Fill;
      skies = skies || sky, casts = casts || (sky && l->casts_shadows()), stated = stated || (fill && !l->automatic());
      if (fill && l->automatic()) automatic = l;
    }
  const eval::EvaluatedNode* own = automatic_node ? &now.nodes[*automatic_node] : nullptr;
  const double scale = automatic ? own ? (*own)[PropertyId::Illuminance][0] : 0 : casts ? 1 : 0;
  Vec far;
  if (automatic && !skies && !stated) {
    double suns = 0;
    for (const Lamp& l : world.lamps)
      if (l.kind == Lamp::Kind::Sun) suns += luminance(l.color, choices.primaries) * l.lux * l.diffuse;
    far = lit_in(choices.primaries, {0.70, 1.036, 1.53}) * (suns / 8 / kPi);
  }
  if (choices.all_light) {
    for (Sky* sky : {&world.sky, &sky_mirrored}) sky->overhead += far * scale, sky->horizon += far * scale, sky->ground += far * scale;
  } else {
    const Vec stated_light = world.fill.radiance;
    sent_on(world, package, evaluator, now, then, given, scale, far);
    fill_mirrored += world.fill.radiance - stated_light;
    // A sky that casts nothing is everywhere, while nothing else comes from all round.
    const auto shines = [](const Fill::Place& p) { return p.sent != Fill::Sent{}; };
    world.sky_kept_off = casts || largest(world.fill.radiance) > 0 || largest(fill_mirrored) > 0 || std::any_of(world.fill.places.begin(), world.fill.places.end(), shines);
  }
  if (weighed) world.sky_mirrored = sky_mirrored, world.fill_mirrored = fill_mirrored;
  if (choices.fill_reach) world.fill.reach = *choices.fill_reach;
  seen_within(world, out.around_the_eye);
  world.fill.whole = choices.fill_whole, world.steps = choices.mirror_steps;
  return out;
}

}  // namespace palladion::reference::scene
