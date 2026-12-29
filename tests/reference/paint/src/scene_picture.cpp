#include "palladion/reference/scene_picture.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <utility>

#include "palladion_vector.h"

#include "palladion/eval/finish.h"
#include "standing.h"

namespace palladion::reference {
namespace {

namespace S = schema;

using Affine = std::array<double, 6>;  // x' = a x + c y + e, y' = b x + d y + f

Affine times(const Affine& p, const Affine& q) {  // p after q
  return {p[0] * q[0] + p[2] * q[1], p[1] * q[0] + p[3] * q[1], p[0] * q[2] + p[2] * q[3],
          p[1] * q[2] + p[3] * q[3], p[0] * q[4] + p[2] * q[5] + p[4], p[1] * q[4] + p[3] * q[5] + p[5]};
}
P2 on(const Affine& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
std::optional<Affine> inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  if (!(std::fabs(det) > 0) || !std::isfinite(det)) return std::nullopt;
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return Affine{l[0], l[1], l[2], l[3], -o.x, -o.y};
}
// The most and the least that a matrix's linear part stretches a length by.
std::pair<double, double> stretches(const Affine& m) {
  const double p = std::hypot(m[0] + m[3], m[1] - m[2]), q = std::hypot(m[0] - m[3], m[1] + m[2]);
  return {0.5 * (p + q), 0.5 * std::fabs(p - q)};
}
// What a matrix does to a point of the drawing's plane; z orders nothing.
Affine flat(const eval::Mat4& m) { return {m[0], m[1], m[4], m[5], m[12], m[13]}; }

eval::Mat4 product(const eval::Mat4& a, const eval::Mat4& b) {
  eval::Mat4 c{};
  for (std::size_t j = 0; j < 4; ++j)
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t k = 0; k < 4; ++k) c[j * 4 + i] += a[k * 4 + i] * b[j * 4 + k];
  return c;
}

/// A path's points in the node's own units, with the runs that its unfinite points leave (the definition page).
struct Run {
  std::vector<P2> points;     // those of `degrees`, after the first
  std::vector<int> degrees;
  bool closed = false;
  std::vector<double> widths{};  // the share of the stroke's width at each point
};
bool finite(P2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// `widths`: one for each point, or none.
template <class Verbs, class Points>
std::vector<Run> runs_of(const Verbs& verbs, std::size_t verb_count, const Points& points, std::size_t point_count,
                         const std::vector<double>& widths = {}) {
  struct Fat {
    P2 p;
    double width;
  };
  std::vector<Run> out;
  Run run;                    // being made; its first point is the pen where it began
  bool open = false;          // `run` holds its first point
  std::optional<Fat> pen, start;
  std::size_t first_run = 0;  // of this subpath, in `out`
  bool gap = false;           // a segment of this subpath is left out
  std::size_t at = 0;
  const auto next = [&]() -> Fat {
    if (at + 2 > point_count || (!widths.empty() && at / 2 >= widths.size())) throw Refused("a path with fewer points than its verbs ask");
    const float x = float(points[at]), y = float(points[at + 1]);  // the definition's points have 32 bits
    const float width = widths.empty() ? 1 : float(widths[at / 2]);
    at += 2;
    return {{double(x), double(y)}, double(width)};
  };
  const auto finish = [&] {
    if (open) out.push_back(std::move(run));
    run = {};
    open = false;
  };
  const auto begin = [&](const Fat& a) {
    run.points.push_back(a.p);
    run.widths.push_back(a.width);
    open = true;
  };
  const auto draw = [&](int degree, const std::vector<Fat>& to) {
    if (!open) begin(*pen);
    for (const Fat& a : to) run.points.push_back(a.p), run.widths.push_back(a.width);
    run.degrees.push_back(degree);
    pen = to.back();
  };
  for (std::size_t v = 0; v < verb_count; ++v) {
    const int verb = int(verbs[v]);
    if (verb == int(S::PathVerb::MoveTo)) {
      // A move that nothing follows draws nothing, but one that is a whole subpath may be a dot: it stays a run of one point.
      finish();
      const Fat p = next();
      pen = start = finite(p.p) ? std::optional(p) : std::nullopt;
      first_run = out.size();
      gap = false;
      if (pen) begin(p);
    } else if (verb == int(S::PathVerb::Close)) {
      if (!gap) {
        if (open) run.closed = true;
        finish();
      } else if (start && pen) {
        // The line back to the start, and the first run joined on behind it. The start's run is there unless the first
        // segment was left out.
        if (!open) begin(*pen);
        if (!(pen->p == start->p)) draw(1, {*start});
        if (first_run < out.size() && out[first_run].points.front() == start->p && !out[first_run].degrees.empty() &&
            pen->width == start->width) {
          const Run head = out[first_run];
          run.points.insert(run.points.end(), head.points.begin() + 1, head.points.end());
          run.widths.insert(run.widths.end(), head.widths.begin() + 1, head.widths.end());
          run.degrees.insert(run.degrees.end(), head.degrees.begin(), head.degrees.end());
          out.erase(out.begin() + std::ptrdiff_t(first_run));
        }
        finish();
      } else {
        finish();
      }
      pen = start;
      first_run = out.size();
      gap = false;
    } else {
      const int degree = verb == int(S::PathVerb::LineTo) ? 1 : verb == int(S::PathVerb::QuadTo) ? 2 : 3;
      std::vector<Fat> to;
      for (int k = 0; k < degree; ++k) to.push_back(next());
      if (pen && std::all_of(to.begin(), to.end(), [](const Fat& a) { return finite(a.p); })) {
        draw(degree, to);
      } else {
        finish();
        gap = true;
        pen = finite(to.back().p) ? std::optional(to.back()) : std::nullopt;
      }
    }
  }
  finish();
  return out;
}

enum class Of { Flat, Screen, Card, Soft, Layer };
constexpr std::uint32_t kNone = 0xFFFFFFFFu;

/// The scene's background then. A frame has that of its opening.
std::array<double, 3> background_of(const S::Composition& c, const eval::EvaluatedScene& scene) {
  std::array<double, 3> out{};
  if (const S::Vec3* b = c.background()) out = {b->x(), b->y(), b->z()};
  if (c.background_of() != kNone) {
    const auto& color = scene.nodes[c.background_of()][S::PropertyId::FillColor];
    out = {color[0], color[1], color[2]};
  }
  for (double& v : out) v = std::clamp(v, 0.0, 1.0);
  return out;
}

/// Four bytes a pixel of an image that has them, or a file: that is read by the library of imports, as the builder reads one whose
/// pixels it writes, from the store where it put the file.
std::vector<std::uint8_t> colours_of(const S::ImageData& data) {
  if (data.pixels()) return {data.pixels()->begin(), data.pixels()->end()};
  ir::Hash digest;
  std::copy(data.file()->bytes()->begin(), data.file()->bytes()->end(), digest.bytes.begin());
  const auto env = [](const char* name) { const char* v = std::getenv(name); return std::filesystem::path(v ? v : ""); };
  std::filesystem::path root = env("PALLADION_BLOB_ROOT");
  if (root.empty() && !env("PALLADION_HOME").empty()) root = env("PALLADION_HOME") / "blobs";
  if (root.empty()) root = (env("XDG_DATA_HOME").empty() ? env("HOME") / ".local/share" : env("XDG_DATA_HOME")) / "palladion/blobs";
  const auto path = root / "sha256" / digest.hex().substr(0, 2) / digest.hex();
  std::ifstream f(path, std::ios::binary);
  if (!f) throw Refused("a picture's file is not in the store: " + path.string());
  const std::vector<std::uint8_t> file(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>{});
  std::vector<std::uint8_t> out(std::size_t(data.width()) * data.height() * 4);
  if (pld_vector_read_picture(file.data(), file.size(), data.left(), data.top(), data.width(), data.height(), out.data(), out.size()) != PLD_VEC_OK)
    throw Refused("no picture with those pixels: " + path.string());
  return out;
}

CodeOfPaints paint_code;  // what code_of_paints was given
PicturesOfFootage footage_pictures;

// The packages whose views may be shown, by their containers, each view opened when it is first met.
struct Openable {
  std::mutex mutex;
  std::map<const ir::Container*, std::shared_ptr<const eval::OpenedPackage>> all;
  std::map<std::pair<const eval::OpenedPackage*, std::uint32_t>, std::shared_ptr<const eval::OpenedPackage>> views;
  std::map<const ir::Container*, std::vector<std::uint32_t>> through;  // of a view's scene, the nodes that lead to it
  std::vector<std::uint32_t> leading(const ir::Container& to) {
    std::scoped_lock lock(mutex);
    return through[&to];
  }
  std::shared_ptr<const eval::OpenedPackage> view(const ir::Container& of, std::uint32_t node) {
    std::scoped_lock lock(mutex);
    const auto package = all.find(&of);
    if (package == all.end()) return nullptr;
    auto& at = views[{package->second.get(), node}];
    if (!at) {
      ir::Diagnostics said;
      at = eval::OpenedPackage::view(package->second, node, said);
      if (!at) throw Refused("node " + std::to_string(node) + ": a view that doesn't open: " + (said.items().empty() ? std::string("no reason given") : said.items().front().to_json()));
      all[&at->container()] = at;
      std::vector<std::uint32_t> leads = through[&of];
      leads.push_back(node);
      through[&at->container()] = std::move(leads);
    }
    return at;
  }
};
Openable openable;

struct Maker {
  const ir::Container& package;
  const eval::SceneEvaluator& evaluator;
  const eval::EvaluatedScene& scene;
  const S::Composition& c;
  Picture out;
  Affine frame{};      // frame units to pixels
  double unit = 1;     // pixels a frame unit
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots;
  Of of = Of::Flat;
  std::uint32_t card = kNone;  // of a Card: its node; of a Soft, the source, in whose space it is; of a Layer, its node
  double near = 1.0 / 256;     // the distance within which two points of a stroke are one: 1/256 pixel
  LaidDown laid = nullptr;     // of a view: what takes its frame's units to pixels
  const standing::Layers* layers = nullptr;                // how nodes stand before the camera (null: all plain flat)
  std::map<std::uint32_t, standing::Seen> apart{};         // the nodes laid down otherwise than by the view group: their maps
  std::vector<std::uint32_t> in_world{};                   // the nodes in the world, left out of this picture, in paint order
  std::vector<std::uint32_t> order{};                      // the same with the hidden ones among them

  // Who is painted beside another node and not in its own place (package.fbs Node.order_by): by that node, those directly
  // before and directly after it, in order; and by themselves.
  std::map<std::uint32_t, std::array<std::vector<std::uint32_t>, 2>> beside{};
  std::map<std::uint32_t, std::uint32_t> away{};
  std::vector<std::uint32_t> inside{};                     // the nodes whose subtrees are being drawn, from the outermost
  // The nodes whose Opacity, and whose LayerOpacity, the groups that are being drawn have already.
  std::vector<std::uint32_t> faded{}, layered{};
  // It is the source of an inverse picture (package.fbs SoftPicture.inverse): a paint counts there as opaque however faint it is.
  bool opaque_paints = false;

  const S::Node& node(std::uint32_t i) const { return *c.nodes()->Get(i); }
  std::string name(std::uint32_t i) const {
    const S::Node& n = node(i);
    std::string s = "node " + std::to_string(i);
    if (n.type_name()) s += " (" + n.type_name()->str() + (n.key() ? " \"" + n.key()->str() + "\"" : "") + ")";
    return s;
  }
  [[noreturn]] void refuse(std::uint32_t i, const std::string& what) const { throw Refused(name(i) + ": " + what); }

  // The card that a node lies on: itself or its nearest ancestor that says it is in the world's plane.
  std::uint32_t card_of(std::uint32_t i) const {
    for (std::int32_t p = std::int32_t(i); p >= 0; p = node(std::uint32_t(p)).parent())
      if (node(std::uint32_t(p)).embedding() == S::Embedding::PlanarInWorld) return std::uint32_t(p);
    return kNone;
  }
  // Whether the picture being made holds the node's own drawing.
  bool mine(std::uint32_t i) const {
    const S::Embedding e = scene.nodes[i].embedding;
    if (of == Of::Card) return e == S::Embedding::PlanarInWorld && card_of(i) == card;
    if (of == Of::Soft && e != S::Embedding::Screen) refuse(i, "in the world, in a blurred picture");
    if (e == S::Embedding::Screen) return true;
    if (of == Of::Flat || of == Of::Layer) refuse(i, "a drawing in the world: 3D");
    return false;
  }
  // The product of the transforms from below `above` down to the node; nothing where it isn't under it.
  std::optional<eval::Mat4> below(std::uint32_t above, std::uint32_t i) const {
    eval::Mat4 m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (std::uint32_t k = i; k != above; k = std::uint32_t(node(k).parent())) {
      m = product(scene.nodes[k].local, m);
      if (node(k).parent() < 0) return std::nullopt;
    }
    return m;
  }
  // The node's transform into the picture's units: the frame's, or the card's own.
  Affine placed(std::uint32_t i) const {
    if (of == Of::Soft) return flat(below(card, i).value());
    if (of != Of::Card) {
      const auto [top, seen] = stands_in(i);
      if (seen == nullptr) return flat(scene.nodes[i].world);
      const auto m = c.view_group() == kNone ? std::optional(scene.nodes[i].world) : below(c.view_group(), i);
      if (!m) refuse(top, "stands before the camera outside its view group");
      return times(seen->map, flat(*m));
    }
    const eval::Mat4 m = below(card, i).value();
    const double size = std::max({std::fabs(m[0]), std::fabs(m[1]), std::fabs(m[4]), std::fabs(m[5])});
    if (std::fabs(m[2]) > 1e-9 * size || std::fabs(m[6]) > 1e-9 * size || std::fabs(m[14]) > 1e-9)
      refuse(i, "a drawing off its card's plane");
    return flat(m);
  }

  // The node that i is laid down with, itself or above it, and its map; nothing where the view group's transform does it.
  std::pair<std::uint32_t, const standing::Seen*> stands_in(std::uint32_t i) const {
    if (!apart.empty())
      for (std::int32_t p = std::int32_t(i); p >= 0; p = node(std::uint32_t(p)).parent())
        if (const auto it = apart.find(std::uint32_t(p)); it != apart.end()) return {it->first, &it->second};
    return {kNone, nullptr};
  }

  void finite_or_refuse(std::uint32_t i, std::initializer_list<double> values, const char* what) const {
    for (double v : values)
      if (!std::isfinite(v)) refuse(i, std::string(what) + " that is not finite");
  }

  double property(std::uint32_t i, S::PropertyId id) const { return scene.nodes[i][id][0]; }

  void sort(std::vector<std::uint32_t>& nodes) const {
    const auto rank = [&](std::uint32_t i, S::PropertyId id) {
      const double v = property(i, id);
      return std::isnan(v) ? 0.0 : v;
    };
    std::stable_sort(nodes.begin(), nodes.end(), [&](std::uint32_t a, std::uint32_t b) {
      const double za = rank(a, S::PropertyId::ZIndex), zb = rank(b, S::PropertyId::ZIndex);
      if (za != zb) return za < zb;
      return rank(a, S::PropertyId::PaintRank) < rank(b, S::PropertyId::PaintRank);
    });
  }

  // Whether the node's LayerOpacity is the constant 1.
  bool solid_layer(std::uint32_t i) const {
    if (c.tracks())
      for (const S::Track* t : *c.tracks())
        if (t->node() == i && t->property() == S::PropertyId::LayerOpacity) return false;
    if (node(i).properties())
      for (const S::Property* p : *node(i).properties())
        if (p->id() == S::PropertyId::LayerOpacity) {
          const S::Constant* k = p->value_as_Constant();
          return k && k->values() && k->values()->size() == 1 && k->values()->Get(0) == 1.0;
        }
    return true;
  }

  std::vector<Run> path(std::uint32_t i) const {
    const eval::NodeGeometry& g = scene.nodes[i].geometry;
    using Kind = eval::NodeGeometry::Kind;
    const auto data = [&](const ir::Hash& hash) -> const S::PathData& {
      const auto bytes = evaluator.resource(hash);
      if (!bytes) refuse(i, "its path is not in the package");
      return *flatbuffers::GetRoot<S::PathData>(bytes->data());
    };
    switch (g.kind) {
      case Kind::None: return {};
      case Kind::PathResource: {
        const S::PathData& d = data(g.resource);
        std::vector<double> widths;
        if (d.widths()) widths.assign(d.widths()->begin(), d.widths()->end());
        return runs_of(*d.verbs(), d.verbs()->size(), *d.points(), d.points()->size(), widths);
      }
      case Kind::Path:
        if (!g.path->complete) refuse(i, "a path that is not complete (" + eval::path_refusal(g.path->refusal, scene.time).text + ")");
        return runs_of(g.path->verbs, g.path->verbs.size(), g.path->points, g.path->points.size(), g.path->widths);
      case Kind::Trail: {
        if (g.last == 0) return {};
        const S::PathData& d = data(g.resource);
        std::vector<std::uint8_t> verbs{std::uint8_t(S::PathVerb::MoveTo)};
        std::vector<double> points;
        for (std::uint64_t k = g.first - 1; k <= g.last; ++k) {
          points.push_back(d.points()->Get(flatbuffers::uoffset_t(2 * k)));
          points.push_back(d.points()->Get(flatbuffers::uoffset_t(2 * k + 1)));
          if (k >= g.first) verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
        }
        if (g.head) {
          verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
          points.insert(points.end(), g.head_point.begin(), g.head_point.end());
        }
        return runs_of(verbs, verbs.size(), points, points.size());
      }
      case Kind::Mesh:
      case Kind::Kernel: refuse(i, "a surface: 3D");
      default: refuse(i, "a shape of a kind that isn't drawn here");  // which this schema may have or not
    }
    return {};
  }

  static Contour contour(const Run& r, const Affine& m) {
    Contour k;
    k.start = on(m, r.points[0]);
    std::size_t at = 1;
    for (int degree : r.degrees) {
      Segment s{degree, {}};
      for (int q = 0; q < degree; ++q) s.p[std::size_t(q)] = on(m, r.points[at++]);
      k.segments.push_back(s);
    }
    return k;
  }

  std::uint32_t fill_region(const std::vector<Run>& runs, const Affine& m, bool even_odd) {
    Region r;
    r.even_odd = even_odd;
    for (const Run& run : runs)
      if (!run.degrees.empty()) r.contours.push_back(contour(run, m));
    out.regions.push_back(std::move(r));
    return std::uint32_t(out.regions.size() - 1);
  }

  // The node's transform into scene units, in which a path's ends are compared: what lies under the view group, the
  // world, or a card's own.
  Affine into_scene(std::uint32_t i) const {
    if (of != Of::Card && c.view_group() != kNone)
      if (const auto m = below(c.view_group(), i)) return flat(*m);
    return of == Of::Soft ? flat(scene.nodes[i].world) : placed(i);
  }

  std::uint32_t stroke_region(std::uint32_t i, const std::vector<Run>& runs, const Affine& m, double width) {
    Region r;
    r.stroke = true;
    r.half_width = 0.5 * width * unit;
    r.miter_limit = 4;
    S::LineJoin join = S::LineJoin::Miter;
    S::LineCap cap = S::LineCap::Butt;
    if (const S::Path2D* p = node(i).kind_as_Path2D()) {
      join = p->join();
      cap = p->cap();
      r.miter_limit = p->miter_limit();
    }
    r.join = join == S::LineJoin::Round ? Join::Round : join == S::LineJoin::Bevel ? Join::Bevel : Join::Miter;
    r.cap = cap == S::LineCap::Round ? Cap::Round : cap == S::LineCap::Square ? Cap::Square : Cap::Butt;
    const Affine to_scene = into_scene(i);
    for (const Run& run : runs) {
      Contour k = contour(run, m);
      if (std::any_of(run.widths.begin(), run.widths.end(), [](double w) { return w != 1; })) k.widths = run.widths;
      const P2 a = on(to_scene, run.points.front()), b = on(to_scene, run.points.back());
      const auto alike = [](double x0, double x1) { return std::fabs(x0 - x1) <= 1e-6 + 1e-5 * std::fabs(x1); };
      k.closed = run.closed || (alike(a.x, b.x) && alike(a.y, b.y));
      if (run.degrees.empty() && !run.closed) continue;  // a move alone is no subpath
      const auto one = [&](P2 p) { return std::hypot(p.x - k.start.x, p.y - k.start.y) <= near; };
      const bool no_length = std::all_of(k.segments.begin(), k.segments.end(), [&](const Segment& s) {
        return std::all_of(s.p.begin(), s.p.begin() + s.degree, one);
      });
      if (k.closed && no_length) {
        if (k.widths.empty()) k.segments.clear();
        for (Segment& s : k.segments) s.p.fill(k.start);
      }
      // One that comes back as wide as it began is closed; with another width it has two ends there.
      if (k.closed && !k.widths.empty() && k.widths.front() != k.widths.back()) {
        const P2 end = k.segments.empty() ? k.start : k.segments.back().end();
        if (one(end) || (alike(a.x, b.x) && alike(a.y, b.y))) k.closed = false;
      }
      if (k.closed && !k.segments.empty()) {
        Segment& last = k.segments.back();
        const P2 end = last.end(), gap = end - k.start;
        if (std::hypot(gap.x, gap.y) <= near)
          last.p[std::size_t(last.degree - 1)] = k.start;
        else {
          k.segments.push_back({1, {k.start}});
          if (!k.widths.empty()) k.widths.push_back(k.widths.front());
        }
      }
      r.contours.push_back(std::move(k));
    }
    out.regions.push_back(std::move(r));
    return std::uint32_t(out.regions.size() - 1);
  }

  static Paint::Space space_of(S::Interpolation mix) {
    return mix == S::Interpolation::Encoded ? Paint::Space::Encoded : mix == S::Interpolation::Linear ? Paint::Space::Linear : Paint::Space::OkLab;
  }
  std::vector<Paint::Stop> stops_of(std::uint32_t i, const std::vector<eval::EvaluatedPaint::Stop>& stops) const {
    std::vector<Paint::Stop> out;
    for (const auto& s : stops) {
      finite_or_refuse(i, {s.place, s.color[0], s.color[1], s.color[2], s.color[3]}, "a gradient's stop");
      out.push_back({s.place, s.color});
    }
    return out;
  }
  // From an image's own space, which it fills from (0, 0) to (1, 1) with its first row along y = 1, to its pixels.
  static Affine flipped(double width, double height) { return {width, 0, 0, -height, 0, height}; }

  // The net now, in its user's coordinates or where `m` takes them, without the triangles that have no area or a corner that isn't finite; null: none is left.
  template <class Used>
  std::shared_ptr<const Net> net_of(const Used& used, const Affine& m = {1, 0, 0, 1, 0, 0}) const {
    auto net = std::make_shared<Net>();
    const auto& places = *used.net->places();
    const auto& corners = used.corners->points;
    for (std::uint32_t k = 0; k + 2 < used.net->triangles()->size(); k += 3) {
      Net::Triangle t;
      bool there = true;
      for (std::uint32_t q = 0; q < 3; ++q) {
        const std::uint32_t c = used.net->triangles()->Get(k + q);
        t.now[q] = on(m, {corners[2 * std::size_t(c)], corners[2 * std::size_t(c) + 1]});
        t.rest[q] = {places.Get(2 * c), places.Get(2 * c + 1)};
        there = there && std::isfinite(t.now[q].x) && std::isfinite(t.now[q].y);
      }
      if (there && cross(t.now[1] - t.now[0], t.now[2] - t.now[0]) != 0) net->triangles.push_back(t);
    }
    return net->triangles.empty() ? nullptr : net;
  }
  const S::ImageData& image_data(std::uint32_t i, const ir::Hash& hash) const {
    const auto bytes = evaluator.resource(hash);
    if (!bytes) refuse(i, "its image is not in the package");
    return *flatbuffers::GetRoot<S::ImageData>(bytes->data());
  }
  std::shared_ptr<const Numbers> numbers(std::uint32_t i, const ir::Hash& hash) const {
    const S::ImageData& data = image_data(i, hash);
    if (!data.numbers() || data.width() < 3 || data.height() < 3) refuse(i, "a picture of numbers that has none, or fewer than 3 by 3");
    auto out = std::make_shared<Numbers>();
    out->width = int(data.width());
    out->height = int(data.height());
    out->channels = int(data.channels());
    out->v.assign(data.numbers()->begin(), data.numbers()->end());
    return out;
  }
  // The image beside the numbers, whose place goes to the coordinates that `to_image` is asked for.
  void with_image(std::uint32_t i, Paint& p, const ir::Hash& hash, const Affine& place) const {
    if (of == Of::Card) refuse(i, "light with an image in it, on a card");
    std::tie(p.image, p.to_image) = opaque(i, hash, place);
  }
  std::pair<std::shared_ptr<const Pixels>, Affine> opaque(std::uint32_t i, const ir::Hash& hash, const Affine& place) const {
    const S::ImageData& data = image_data(i, hash);
    if (!data.pixels() && !data.file()) refuse(i, "a grain or strokes in a picture of numbers");
    auto image = std::make_shared<Pixels>();
    image->width = int(data.width());
    image->height = int(data.height());
    image->rgba = colours_of(data);
    for (std::size_t k = 3; k < image->rgba.size(); k += 4)
      if (image->rgba[k] != 255) refuse(i, "a grain or strokes with an alpha");
    const auto back = inverse(place);
    if (!back) refuse(i, "a grain or strokes laid flat");
    const Affine to = times(flipped(image->width, image->height), *back);
    return {std::move(image), to};
  }
  static Paint::Spread spread_of(S::Spread s) {
    return s == S::Spread::Pad ? Paint::Spread::Pad : s == S::Spread::Reflect ? Paint::Spread::Reflect : Paint::Spread::Repeat;
  }
  Paint fielded(std::uint32_t i, const eval::EvaluatedPaint& used, Paint p) const {
    p.kind = Paint::Kind::Field;
    p.space = space_of(used.interpolation);
    p.premultiplied = used.premultiplied;
    p.stops = stops_of(i, used.stops);
    const auto& f = used.field;
    auto out = std::make_shared<Paint::Field>();
    out->from = f.from, out->to = f.to, out->width = f.width, out->height = f.height, out->offset = f.offset, out->softness = f.softness;
    out->keeps_width = f.keeps_width;
    for (const auto& s : f.sets)
      out->sets.push_back({numbers(i, s.picture), s.distance, s.softness == 255 ? -1 : int(s.softness), s.weight, s.low, s.high, s.softness_high});
    if (!f.grain.is_zero() && f.grain_strength != 0) {
      out->grain = f.grain_strength;
      p.wrap = {spread_of(f.grain_u), spread_of(f.grain_v)};
      with_image(i, p, f.grain, f.grain_place);
    }
    p.field = std::move(out);
    return p;
  }
  Paint formed(std::uint32_t i, const eval::EvaluatedPaint& used, Paint p, S::PropertyId own) {
    p.kind = Paint::Kind::Form;
    finite_or_refuse(i, {used.color[0], used.color[1], used.color[2], used.color[3]}, "a colour");
    p.color = used.color;
    const auto& f = *used.form;
    const std::vector<double>& marks = f.marks->points;
    const bool plane = !f.pieces->empty() && f.pieces->front().shape == S::FormShape::Plane;
    if ((plane && !f.casters.empty()) || std::any_of(f.casters.begin(), f.casters.end(), [](const auto& c) { return c.stands != nullptr; }))
      refuse(i, "a cast shadow or light through a drawing on a plane");
    if (std::ranges::any_of(f.casters, [](const auto& c) { return c.pieces == nullptr; })) refuse(i, "a shadow, or light, by a drawing's picture");
    if (plane && f.base) refuse(i, "a plane lit over a base paint");
    auto out = std::make_shared<Paint::Form>();
    out->melt = f.melt;
    for (const auto& c : *f.pieces) {
      if (!c.there(marks)) continue;
      using Shape = Paint::Form::Piece::Shape;
      Paint::Form::Piece q;
      switch (c.shape) {
        case S::FormShape::Capsule: q.shape = Shape::Capsule; break;
        case S::FormShape::Swell: q.shape = Shape::Swell; break;
        case S::FormShape::Picture: q.shape = Shape::Picture; break;
        case S::FormShape::Plane: q.shape = Shape::Plane; break;
      }
      std::copy_n(marks.begin() + std::ptrdiff_t(4 * std::size_t(c.from)), 4, q.from.begin());
      if (q.shape == Shape::Capsule || q.shape == Shape::Plane) std::copy_n(marks.begin() + std::ptrdiff_t(4 * std::size_t(c.to)), 4, q.to.begin());
      q.flat = c.flat;
      if (q.shape == Shape::Picture) {
        q.from = {0, 0, q.from[2], 0};  // its place is its own
        q.picture = numbers(i, c.picture);
        q.channel = c.channel;
        q.low = c.low, q.high = c.high;
        const auto back = inverse(c.place);
        if (!back) refuse(i, "a picture of heights laid flat");
        const double w = q.picture->width, h = q.picture->height;
        q.to_picture = times(Affine{w / c.width, 0, 0, -h / c.height, 0, h}, *back);
        // On a net its place leads to the drawing at rest, the use's own place in it, and not to the form's space.
        if (used.net != nullptr) q.to_picture = times(q.to_picture, used.place);
      }
      out->pieces.push_back(std::move(q));
    }
    for (const auto& l : f.lights) {
      if (l.stops.empty()) continue;  // no colour at all, as of a gradient without stops
      Paint::Form::Light q;
      q.stops = stops_of(i, l.stops);
      q.space = space_of(l.interpolation);
      q.premultiplied = l.premultiplied, q.far = l.far, q.add = l.add;
      q.from = l.from, q.to = l.to, q.cut = l.cut, q.rim_from = l.rim_from, q.rim_to = l.rim_to, q.grain = l.grain;
      q.lamp = l.lamp;
      q.at = l.at, q.softness = l.softness, q.gain = l.gain, q.reach = l.reach;
      q.on_base = l.on_base, q.factor = l.factor, q.sheen = l.sheen;
      q.shadowed = l.shadowed;
      if (q.on_base) finite_or_refuse(i, {q.factor[0], q.factor[1], q.factor[2], q.sheen}, "a light's colour");
      out->lights.push_back(std::move(q));
    }
    out->shadow_reach = f.shadow_reach, out->shadow_softness = f.shadow_softness, out->shadow_lift = f.shadow_lift;
    out->shadow_spread = f.shadow_spread, out->torn = f.torn;
    for (const auto& c : f.casters) {
      Paint::Form::Caster q;
      q.place = c.place, q.rise = c.rise, q.alpha = c.alpha;
      for (const auto& o : *c.pieces) {
        if (o.shape != S::FormShape::Capsule || !o.there(c.marks->points)) continue;
        auto& to = q.capsules.emplace_back();
        std::copy_n(c.marks->points.begin() + std::ptrdiff_t(4 * std::size_t(o.from)), 4, to.from.begin());
        std::copy_n(c.marks->points.begin() + std::ptrdiff_t(4 * std::size_t(o.to)), 4, to.to.begin());
        to.flat = o.flat;
      }
      if (!q.capsules.empty()) out->casters.push_back(std::move(q));
    }
    if (!f.strokes.is_zero()) {
      out->stroke_reach = f.stroke_reach, out->stroke_share = f.stroke_share;
      if (p.net && (f.stroke_share != 0 || f.torn != 0))
        for (const Net::Triangle& t : p.net->triangles)
          if (cross(t.rest[1] - t.rest[0], t.rest[2] - t.rest[0]) == 0) refuse(i, "strokes on a net with a triangle that had no area at rest");
      p.wrap = {spread_of(f.strokes_u), spread_of(f.strokes_v)};
      with_image(i, p, f.strokes, f.strokes_place);
    }
    if (f.base) {
      finite_or_refuse(i, {f.shade[0], f.shade[1], f.shade[2], f.shade_sheen}, "a shade");
      out->shade = f.shade, out->shade_sheen = f.shade_sheen;
      auto under = *f.base;
      if (f.base_at_rest) under.net = used.net, under.corners = used.corners;
      auto made = paint(i, under, own, {1, 0, 0, 1, 0, 0});
      if (!made) made.emplace();  // it is seen edge on, or is no paint: the lights have nothing to lie on
      made->bright = 1;  // which the whole has
      p.base = std::make_shared<const Paint>(std::move(*made));
    }
    p.form = std::move(out);
    return p;
  }

  // The paint of a fill or a stroke; nothing where it paints nothing.
  std::optional<Paint> paint(std::uint32_t i, const std::optional<eval::EvaluatedPaint>& used, S::PropertyId own, const Affine& m) {
    Paint p;
    p.bright = bright(light_of(i));
    if (!used || used->tinted) {
      const auto& v = scene.nodes[i][own];
      finite_or_refuse(i, {v[0], v[1], v[2]}, "a colour");
    }
    if (!used) {
      const auto& v = scene.nodes[i][own];
      p.color = {v[0], v[1], v[2], 1};
      return p;
    }
    using Kind = eval::EvaluatedPaint::Kind;
    // One that lies on the drawing at rest: the net leads there from its own coordinates.
    const auto lies = [&]() -> bool {
      const auto user = inverse(m), back = inverse(used->place);
      if (!user) {
        if (own == S::PropertyId::StrokeColor) refuse(i, "a stroke painted by its places at rest whose plane is seen edge on");
        return false;
      }
      if (!back) return false;
      p.to_gradient = *user;
      p.from_rest = *back;
      if (used->net == nullptr) return true;
      p.net = net_of(*used);
      return p.net != nullptr;
    };
    switch (used->kind) {
      case Kind::None: return std::nullopt;
      case Kind::Solid: p.color = used->color; return p;
      case Kind::Soft:
        if (used->net != nullptr) refuse(i, "a blurred picture at rest");
        return blurred(i, *used, own, m);
      case Kind::Image: {
        if (used->net == nullptr) return imaged(i, *used, own, m);
        auto image = imaged(i, *used, own, m);
        if (!image || !lies()) return std::nullopt;
        image->net = p.net;
        image->from_rest = times(flipped(image->image->width, image->image->height), p.from_rest);
        image->to_gradient = p.to_gradient;
        return image;
      }
      case Kind::Linear:
      case Kind::Radial: break;
      case Kind::Form:
        if (!lies()) return std::nullopt;
        return formed(i, *used, std::move(p), own);
      case Kind::Field:
        if (!lies()) return std::nullopt;
        return fielded(i, *used, std::move(p));
      case Kind::Shader: {
        if (of == Of::Card || of == Of::Soft) refuse(i, "a paint by a shader of the package, on a card or in a picture of a drawing");
        if (used->place != std::array<double, 6>{1, 0, 0, 1, 0, 0}) refuse(i, "a paint by a shader of the package that is laid down by a place of its own");
        if (!paint_code) refuse(i, "a paint by a shader of the package");
        p.code = paint_code(package, evaluator, scene, used->source, i);
        if (!p.code) refuse(i, "a paint by a shader of the package");
        const auto back = inverse(m);
        if (!back) {
          if (own == S::PropertyId::StrokeColor) refuse(i, "a stroke painted by a shader whose plane is seen edge on");
          return std::nullopt;
        }
        p.kind = Paint::Kind::Code, p.to_gradient = *back, p.box = used->box;
        return p;
      }
      default: refuse(i, "a paint of a kind that isn't drawn here");  // which this schema may have or not
    }
    p.kind = used->kind == Kind::Linear ? Paint::Kind::Linear : Paint::Kind::Radial;
    p.spread = spread_of(used->spread);
    p.space = space_of(used->interpolation);
    p.premultiplied = used->premultiplied;
    p.stops = stops_of(i, used->stops);
    finite_or_refuse(i, {used->from[0], used->from[1], used->from[2], used->to[0], used->to[1], used->to[2]}, "a gradient's end");
    p.from = used->from;
    p.to = used->to;
    const bool grained = !used->grain.image.is_zero() && used->grain.strength > 0;
    if (grained) {
      p.grain = used->grain.strength;
      p.wrap = {spread_of(used->grain.wrap_u), spread_of(used->grain.wrap_v)};
      std::tie(p.image, p.to_image) = opaque(i, used->grain.image, used->grain.place);
    }
    if (used->net != nullptr || grained) return lies() ? std::optional(p) : std::nullopt;
    const auto back = inverse(times(m, used->place));
    if (!back) {  // the gradient's plane is seen edge on
      if (own == S::PropertyId::StrokeColor) refuse(i, "a stroke with a gradient whose plane is seen edge on");
      return std::nullopt;  // and so is a fill
    }
    p.to_gradient = *back;
    return p;
  }

  // The edge of the fill whose outline is `r`, which `m` laid down; its disc is round there, as wide as one of the same area is
  // in the path's own coordinates.
  std::shared_ptr<const SoftEdge> edge(std::uint32_t i, const eval::EvaluatedEdge& used, Region r, const Affine& m) const {
    auto e = std::make_shared<SoftEdge>();
    e->outline = std::move(r);
    e->softness = std::max(used.softness, 0.0) * std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]));
    for (const auto& p : used.places) e->places.push_back({on(m, {p.at[0], p.at[1]}), p.share});
    if (!opaque_paints) e->stops = stops_of(i, used.stops);
    e->space = space_of(used.interpolation);
    e->premultiplied = used.premultiplied;
    e->from = used.from;
    e->to = used.to;
    if (!used.grain.image.is_zero() && used.grain.strength > 0) {
      e->grain = used.grain.strength;
      e->wrap = {spread_of(used.grain.wrap_u), spread_of(used.grain.wrap_v)};
      std::tie(e->image, e->to_image) = opaque(i, used.grain.image, used.grain.place);
      if (used.net != nullptr) {
        e->net = net_of(used, m);
        if (!e->net) refuse(i, "a grain at rest on a net that has no area now");
      } else {
        const auto back = inverse(m);
        if (!back) refuse(i, "a soft edge with a grain whose plane is seen edge on");
        e->to_image = times(e->to_image, *back);
      }
    }
    return e;
  }

  // ---- the lines of a lattice (package.fbs LatticeLines), from the node's and the view's transforms -----------------
  // A line's index q = k num / den: a level's lines are num / den apart, one of the two being 1.
  struct Level {
    double num = 1, den = 1;
    double apart() const { return num / den; }
  };
  static constexpr double kFinest = 9007199254740992.0;  // 2^53: levels further than this from level 0 don't exist

  // The lines of one family at a level, in the frame grown by an eighth of its height, as open lines of the frame.
  std::vector<Contour> lattice_lines(std::uint32_t i, const S::LatticeLines& l, const Affine& to_frame, int family, Level level,
                                     const Level* without, bool zero_alone) const {
    const auto two = [&](const S::Vec2* v, int k) { return k == 0 ? v->x() : v->y(); };
    const int other = 1 - family;
    const double origin = two(l.origin(), family), step = two(l.step(), family);
    const double fw = c.frame_size()->x(), fh = c.frame_size()->y();
    const double bx = 0.5 * fw + fh / 8, by = 0.5 * fh + fh / 8;
    const auto back = inverse(to_frame);
    if (!back) {
      if (std::all_of(to_frame.begin(), to_frame.begin() + 4, [](double v) { return v == 0; })) return {};  // it is a point
      refuse(i, "a lattice pressed flat");
    }
    // The box in the lattice's own units q, along the family and across it.
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int k = 0; k < 4; ++k) {
      const P2 p = on(*back, {k & 1 ? bx : -bx, k & 2 ? by : -by});
      const double q[2] = {(p.x - l.origin()->x()) / l.step()->x(), (p.y - l.origin()->y()) / l.step()->y()};
      for (int a = 0; a < 2; ++a) lo[a] = std::min(lo[a], q[a]), hi[a] = std::max(hi[a], q[a]);
    }
    const bool endless = l.follows_view();
    const double dmin = two(l.domain_min(), family), dmax = two(l.domain_max(), family);
    const double first = double(family == 0 ? l.x_first() : l.y_first()), last = double(family == 0 ? l.x_last() : l.y_last());
    // A line between the whole ones stands off the domain's ends by more than their own rounding.
    const double most = std::max({std::fabs(origin), std::fabs(origin + dmin * step), std::fabs(origin + dmax * step)});
    const double tolerance = 8 * (std::nextafter(most, INFINITY) - most) / step;
    double k0 = std::ceil(lo[family] / level.apart()), k1 = std::floor(hi[family] / level.apart());
    if (!endless) {
      k0 = std::max(k0, std::floor(std::min(first, dmin) / level.apart()) - 1);
      k1 = std::min(k1, std::ceil(std::max(last, dmax) / level.apart()) + 1);
    }
    if (zero_alone) k0 = k1 = 0;
    if (!(k1 - k0 < 1e5)) refuse(i, "more lines of a lattice than are drawn");
    std::vector<Contour> out_lines;
    for (double k = k0; k <= k1; ++k) {
      const double q = k * level.num / level.den;
      if (without != nullptr) {  // the main level's lines are drawn with it, one in so many of these
        const double every = std::round(without->apart() / level.apart());
        if (std::fmod(k, every) == 0) continue;
      }
      if (!endless) {
        const bool exists = q == std::floor(q) ? q >= first && q <= last : q > dmin + tolerance && q < dmax - tolerance;
        if (!exists) continue;
      }
      double t0 = lo[other], t1 = hi[other];
      if (!endless) {
        t0 = std::max(t0, two(l.domain_min(), other));
        t1 = std::min(t1, two(l.domain_max(), other));
      }
      if (!(t0 < t1)) continue;
      const double along0 = two(l.origin(), other) + t0 * two(l.step(), other), along1 = two(l.origin(), other) + t1 * two(l.step(), other);
      const double at = origin + q * step;
      const P2 a = on(to_frame, family == 0 ? P2{at, along0} : P2{along0, at});
      const P2 b = on(to_frame, family == 0 ? P2{at, along1} : P2{along1, at});
      // Cut to the box.
      double u0 = 0, u1 = 1;
      const P2 d = b - a;
      const double sides[4][2] = {{-d.x, a.x + bx}, {d.x, bx - a.x}, {-d.y, a.y + by}, {d.y, by - a.y}};
      bool out_of_it = false;
      for (const auto& s : sides) {
        if (s[0] == 0)
          out_of_it |= s[1] < 0;
        else if (s[0] < 0)
          u0 = std::max(u0, s[1] / s[0]);
        else
          u1 = std::min(u1, s[1] / s[0]);
      }
      if (out_of_it || !(u0 < u1)) continue;
      out_lines.push_back({on(frame, a + u0 * d), {{1, {on(frame, a + u1 * d)}}}, false});
    }
    return out_lines;
  }

  void lattice(std::uint32_t i, const S::Path2D& p, double alpha, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    const S::LatticeLines& l = *p.source_as_LatticeLines();
    if (of == Of::Card || of == Of::Soft) refuse(i, "a lattice on a card or in a picture of a drawing");
    if (stands_in(i).second != nullptr) refuse(i, "a lattice in a layer that stands before the camera in a way of its own");
    double z = 1;
    if (c.view_group() != kNone) {
      const eval::Mat4& v = scene.nodes[c.view_group()].world;
      z = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }
    if (!(z > 0) || !std::isfinite(z)) return;
    const Affine to_frame = flat(scene.nodes[i].world);
    // The width takes every StrokeScale but the view's.
    double scale = 1;
    for (std::int32_t k = std::int32_t(i); k >= 0; k = node(std::uint32_t(k)).parent())
      if (std::uint32_t(k) != c.view_group()) scale *= property(std::uint32_t(k), S::PropertyId::StrokeScale);
    const double width = property(i, S::PropertyId::StrokeWidth) * scale;
    const auto draw = [&](std::vector<Contour> lines, double weight) {
      if (lines.empty() || !(weight > 0) || !(width > 0)) return;
      Region r;
      r.stroke = true;
      r.half_width = 0.5 * width * weight * unit;
      r.cap = p.cap() == S::LineCap::Round ? Cap::Round : p.cap() == S::LineCap::Square ? Cap::Square : Cap::Butt;
      r.contours = std::move(lines);
      const auto& paints = scene.nodes[i].paints;
      const auto made = paint(i, paints ? paints->stroke : std::nullopt, S::PropertyId::StrokeColor, times(frame, to_frame));
      if (!made) return;
      out.regions.push_back(std::move(r));
      out.draws.push_back({i, std::uint32_t(out.regions.size() - 1), group, *made, alpha * weight, clips});
    };
    if (l.part() != S::LatticePart::Grid) {
      draw(lattice_lines(i, l, to_frame, l.part() == S::LatticePart::XAxis ? 1 : 0, {}, nullptr, true), 1);
      return;
    }
    // The main level: the finest whose lines stand a unit of the frame apart or more, or the coarsest there is.
    const auto* ratios = l.ratios();
    const std::int64_t n = ratios ? std::int64_t(ratios->size()) : 0;
    const auto ratio = [&](std::int64_t level) { return double(ratios->Get(flatbuffers::uoffset_t(((level % n) + n) % n))); };
    std::int64_t m = 0;
    Level main;
    if (n > 0) {
      const auto finer = [&](std::int64_t at, Level v) -> std::optional<Level> {  // the next finer than level `at`
        if (at >= 0) v.den *= ratio(at);
        if (at < 0) v.num /= ratio(at);
        return v.den <= kFinest ? std::optional(v) : std::nullopt;
      };
      while (z * main.apart() < 1) {  // coarser
        const double num = main.num * ratio(m - 1);
        if (num > kFinest) break;
        main.num = num;
        --m;
      }
      for (std::optional<Level> next; (next = finer(m, main)) && z * next->apart() >= 1; ++m) main = *next;
      if (const auto next = finer(m, main); next && z * main.apart() >= 1) {
        const double weight = std::log(z * main.apart()) / std::log(ratio(m));
        draw(lattice_lines(i, l, to_frame, 1, *next, &main, false), weight);
        draw(lattice_lines(i, l, to_frame, 0, *next, &main, false), weight);
      }
    }
    draw(lattice_lines(i, l, to_frame, 1, main, nullptr, false), 1);
    draw(lattice_lines(i, l, to_frame, 0, main, nullptr, false), 1);
  }

  bool lit(std::uint32_t i) const { return scene.nodes[i].domain == S::RadiometricDomain::SceneReferred; }

  // Opacity and StrokeScale as a drawing has them: down the whole tree, or in a blurred picture from its source down, the
  // source's own Opacity left out. A mask takes no opacity from above it.
  // It ends at a group whose draws blend among themselves alone, whose picture has what is above.
  double opacity_of(std::uint32_t i) const {
    if (of != Of::Soft && of != Of::Layer && away.empty()) return scene.nodes[i].within;
    double v = 1;
    for (std::uint32_t k : fading(i))
      if (std::find(faded.begin(), faded.end(), k) == faded.end()) v *= property(k, S::PropertyId::Opacity);
    return v;
  }
  // The nodes whose Opacity each draw of node i has, or the picture of i if it is such a group.
  std::vector<std::uint32_t> fading(std::uint32_t i) const {
    std::vector<std::uint32_t> all;
    const bool part = of == Of::Soft || of == Of::Layer;
    for (std::int32_t k = std::int32_t(i); k >= 0 && !(part && std::uint32_t(k) == card); k = node(std::uint32_t(k)).parent()) {
      if (k != std::int32_t(i) && fades(std::uint32_t(k))) break;
      all.push_back(std::uint32_t(k));
      if (node(std::uint32_t(k)).part() == S::Part::Mask) break;
    }
    return all;
  }
  bool fades(std::uint32_t i) const {
    const bool masked = std::any_of(children[i].begin(), children[i].end(), [&](std::uint32_t k) { return node(k).part() == S::Part::Mask; });
    return node(i).kind_type() == S::NodeKind::Group && (node(i).isolate() || masked || !solid_layer(i) || node(i).blend() != S::BlendMode::Normal);
  }
  // What a draw's premultiplied colour is multiplied by: sRGB's curve at the product of Brightness, over the same nodes.
  double bright(double light) const {
    light = std::max(light, 0.0);
    if (!std::isfinite(light)) throw Refused("a brightness that is not finite");
    if (!out.above_white) light = std::min(light, 1.0);
    return light <= 0.0031308 ? 12.92 * light : 1.055 * std::pow(light, 1 / 2.4) - 0.055;
  }
  double light_of(std::uint32_t i) const {
    if (of != Of::Soft && of != Of::Layer) return scene.nodes[i].brightness;
    double v = 1;
    for (std::uint32_t k = i; k != card; k = std::uint32_t(node(k).parent())) {
      v *= std::max(property(k, S::PropertyId::Brightness), 0.0);
      if (node(k).part() == S::Part::Mask) break;  // it takes none from above it
    }
    return v;
  }
  double stroke_scale_of(std::uint32_t i) const {
    if (of != Of::Soft) {
      const auto [top, seen] = stands_in(i);
      if (seen == nullptr) return scene.nodes[i].stroke_scale;
      double v = seen->stroke;
      for (std::uint32_t k = i; k != c.view_group() && k != kNone; k = std::uint32_t(node(k).parent())) v *= property(k, S::PropertyId::StrokeScale);
      return v;
    }
    double v = property(card, S::PropertyId::StrokeScale);
    for (std::uint32_t k = i; k != card; k = std::uint32_t(node(k).parent())) v *= property(k, S::PropertyId::StrokeScale);
    return v;
  }

  // Node i is chords of a traced curve, as near to it as the scene asks where the node lies.
  void traced(std::uint32_t i) {
    double times = of == Of::Soft ? 1 / stretches(flat(scene.nodes[card].world)).second : 1;
    // One laid down by a map of its own is as near as it would be under the view group's.
    if (of != Of::Soft && of != Of::Card && stands_in(i).second != nullptr)
      times = stretches(placed(i)).first / stretches(flat(scene.nodes[i].world)).second;
    if (!std::isfinite(times)) refuse(i, "a traced curve in a picture of a drawing that is pressed flat");
    out.traced.push_back(i);
    out.traced_times = std::max(out.traced_times, times);
  }

  // The picture of `used`'s source in the source's own space; `m` takes the user's coordinates to this picture's.
  std::shared_ptr<const Picture> source_of(const eval::EvaluatedPaint& used, const Affine& m) {
    Maker inner{package, evaluator, scene, c, {}, {1, 0, 0, 1, 0, 0}, 1, {}, {}, Of::Soft, used.source, near};
    const Affine a = times(m, used.place);
    inner.near = near / std::sqrt(std::fabs(a[0] * a[3] - a[1] * a[2]));
    inner.out.above_white = out.above_white;
    inner.opaque_paints = used.tinted && used.inverse;
    inner.begin();
    inner.subtree(used.source, 0, {});
    out.traced.insert(out.traced.end(), inner.out.traced.begin(), inner.out.traced.end());
    out.traced_times = std::max(out.traced_times, stretches(a).first / unit * inner.out.traced_times);
    return std::make_shared<const Picture>(std::move(inner.out));
  }
  std::optional<Paint> blurred(std::uint32_t i, const eval::EvaluatedPaint& used, S::PropertyId own, const Affine& m) {
    if (of == Of::Card) refuse(i, "a blurred picture on a card");
    finite_or_refuse(i, {used.sigma[0], used.sigma[1], used.alpha}, "a blur");
    if (!(used.sigma[0] >= 0 && used.sigma[1] >= 0 && used.sigma[0] + used.sigma[1] > 0)) refuse(i, "painted with a picture that is blurred by less than nothing, or by nothing");
    if (used.interpolation == S::Interpolation::OkLab) refuse(i, "a blur in OKLab");
    const auto back = inverse(times(m, used.place));
    if (!back) return std::nullopt;
    Paint p;
    p.kind = Paint::Kind::Soft;
    const auto& v = scene.nodes[i][own];
    p.color = {v[0], v[1], v[2], 1};
    p.space = used.interpolation == S::Interpolation::Linear ? Paint::Space::Linear : Paint::Space::Encoded;
    p.to_gradient = *back;
    p.sigma = used.sigma;
    p.fade = used.alpha;
    p.tinted = used.tinted;
    p.inverse = used.inverse;
    p.source = source_of(used, m);
    p.bright = bright(light_of(i) * (used.tinted ? 1 : used.brightness));
    if (p.source->draws.empty() && !p.inverse) return std::nullopt;
    return p;
  }
  // What a view shows: a frame of its scene, laid down where the image's unit square would be.
  std::optional<Paint> viewed(std::uint32_t i, const eval::EvaluatedPaint& used, S::PropertyId own, const Affine& m) const {
    if (of != Of::Flat && of != Of::Screen) refuse(i, "a view on a card, in a layer in the world or in a picture of a drawing");
    if (used.net != nullptr || used.tinted || used.wrap_u != S::Spread::Pad || used.wrap_v != S::Spread::Pad) refuse(i, "a view at rest, tinted or repeated");
    if (node(used.footage).kind_as_Footage()->view()->shot()) refuse(i, "a view of another scene, which has a finish and a rate of its own");
    if (!scene.domains.empty()) refuse(i, "a view in a package in which something has a time of its own");
    const Affine to = times(m, used.place);
    if (!inverse(to)) {
      if (own == S::PropertyId::StrokeColor) refuse(i, "a stroke with a view whose plane is seen edge on");
      return std::nullopt;
    }
    auto view = std::make_shared<View>();
    view->scene = openable.view(package, used.footage);
    if (!view->scene) refuse(i, "a view, in a picture that was not given its package (Views)");
    view->node = used.footage;
    view->through = openable.leading(package);
    view->size = used.size;
    view->laid = times(to, Affine{1 / used.size[0], 0, 0, 1 / used.size[1], 0.5, 0.5});
    // Its moment is told as the shutter opens: the nearest frame, of two the earlier. The value is 0 where the package states none.
    const auto& grid = evaluator.grid();
    const std::int64_t shown = grid.frame_at(scene.time), opens = grid.frame_start(shown);
    const auto* stated = node(used.footage).properties();
    const auto* tracks = c.tracks();
    if ((stated && std::any_of(stated->begin(), stated->end(), [](const auto* q) { return q->id() == S::PropertyId::SampleTime; })) ||
        (tracks && std::any_of(tracks->begin(), tracks->end(), [&](const auto* t) { return t->node() == used.footage && t->property() == S::PropertyId::SampleTime; }))) {
      const double seconds = (scene.time == opens ? scene : evaluator.evaluate(opens)).nodes[used.footage][S::PropertyId::SampleTime][0];
      const double last = double(std::max<std::int64_t>(evaluator.duration(), 1) - 1);
      view->frame = seconds > 0 ? std::int64_t(std::min(std::ceil(seconds * double(grid.num()) / double(grid.den()) - 0.5 - 1e-6), last)) : 0;
    } else {
      view->frame = shown;
    }
    Paint p;
    p.kind = Paint::Kind::View;
    p.view = std::move(view);
    p.fade = used.alpha;
    p.bright = bright(light_of(i));
    return p;
  }
  std::shared_ptr<const Pixels> pixels_of(std::uint32_t i, const ir::Hash& hash) const {
    const S::ImageData& data = image_data(i, hash);
    if (!data.pixels() && !data.file()) refuse(i, "painted with a picture of numbers");
    auto image = std::make_shared<Pixels>();
    image->width = int(data.width());
    image->height = int(data.height());
    image->rgba = colours_of(data);
    return image;
  }
  // The picture that a file's or a clip's footage stands at as the shutter opens, which holds through it.
  std::shared_ptr<const Pixels> shown_of(std::uint32_t i, const eval::EvaluatedPaint& used, S::PropertyId own) const {
    if (!footage_pictures) refuse(i, "a video's frame");
    ir::Hash name = used.image;
    const std::int64_t opens = evaluator.grid().frame_start(evaluator.grid().frame_at(scene.time));
    if (scene.time != opens) {
      const eval::EvaluatedScene then = evaluator.evaluate(opens);
      const auto& paints = then.nodes[i].paints;
      const auto& at = own == S::PropertyId::StrokeColor ? paints->stroke : paints->fill;
      if (!at || at->footage != used.footage) refuse(i, "a video under light, over the shutter");
      name = at->image;
    }
    return footage_pictures(package, used.footage, name);
  }
  std::optional<Paint> imaged(std::uint32_t i, const eval::EvaluatedPaint& used, S::PropertyId own, const Affine& m) const {
    if (used.footage != kNone && node(used.footage).kind_as_Footage()->view() != nullptr) return viewed(i, used, own, m);
    if (of == Of::Card) refuse(i, "painted with an image, on a card");
    finite_or_refuse(i, {used.alpha}, "an image's alpha");
    for (double v : used.place) finite_or_refuse(i, {v}, "an image's place");
    const auto back = inverse(times(m, used.place));
    if (!back) {  // it is seen edge on
      if (own == S::PropertyId::StrokeColor) refuse(i, "a stroke with an image whose plane is seen edge on");
      return std::nullopt;  // and so is a fill
    }
    const std::shared_ptr<const Pixels> image = used.footage != kNone ? shown_of(i, used, own) : pixels_of(i, used.image);
    if (image->width < 1 || image->height < 1) return std::nullopt;
    Paint p;
    p.kind = Paint::Kind::Image;
    const auto& v = scene.nodes[i][own];
    p.color = {v[0], v[1], v[2], 1};
    p.image = image;
    // It fills (0, 0) to (1, 1), its first row along y = 1.
    p.to_gradient = times(flipped(double(image->width), double(image->height)), *back);
    p.fade = used.alpha;
    p.bright = bright(light_of(i));
    p.tinted = used.tinted;
    p.pixelated = used.pixelated;
    p.wrap = {spread_of(used.wrap_u), spread_of(used.wrap_v)};
    return p;
  }
  // A picture that isn't blurred at all is itself, sharp: a group of the source's drawings inside the user's region.
  void sharp(std::uint32_t i, const eval::EvaluatedPaint& used, S::PropertyId own, const Affine& m, std::uint32_t region,
             double alpha, std::uint32_t group, std::vector<std::uint32_t> clips, bool whole) {
    if (of == Of::Card) refuse(i, "a blurred picture on a card");
    const Affine a = times(m, used.place);
    const auto back = inverse(a);
    if (!back) return;
    const Picture inner = *source_of(used, m);
    // A turn, a mirror and one scale leave a stroke a stroke.
    const double size = std::sqrt(std::fabs(a[0] * a[3] - a[1] * a[2]));
    const bool alike = std::fabs(a[0] * a[2] + a[1] * a[3]) <= 1e-9 * size * size &&
                       std::fabs(std::hypot(a[0], a[1]) - std::hypot(a[2], a[3])) <= 1e-9 * size;
    if (!alike && std::any_of(inner.regions.begin(), inner.regions.end(), [](const Region& r) { return r.stroke; }))
      refuse(i, "painted with a stretched picture of strokes that is not blurred");
    if (!whole) clips.push_back(region);
    const std::uint32_t regions = std::uint32_t(out.regions.size());
    Group g;
    g.parent = group;
    g.node = i;
    g.opacity = alpha * std::clamp(used.alpha, 0.0, 1.0);
    g.bright = bright(light_of(i) * (used.tinted ? 1 : used.brightness));
    const auto& v = scene.nodes[i][own];
    if (used.inverse) {  // the user's own colour, but for where the picture is
      g.masked = g.unmasked = true;
      Draw all{i, region, std::uint32_t(out.groups.size()), {}, 1, clips};
      all.paint.color = {v[0], v[1], v[2], 1};
      all.paint.bright = std::exchange(g.bright, 1);
      out.draws.push_back(std::move(all));
      out.groups.push_back(g);
      g = Group{};
      g.parent = std::uint32_t(out.groups.size() - 1);
      g.node = i;
      g.is_mask = true;
    } else {
      g.tinted = used.tinted;
      g.tint = {v[0], v[1], v[2]};
    }
    const std::uint32_t groups = std::uint32_t(out.groups.size());
    out.groups.push_back(g);
    for (std::size_t k = 1; k < inner.groups.size(); ++k) {
      Group q = inner.groups[k];
      q.parent += groups;  // the source's own, group 0, is the one just made
      out.groups.push_back(q);
    }
    for (Region r : inner.regions) {
      r.half_width *= size;
      for (Contour& k : r.contours) {
        k.start = on(a, k.start);
        for (Segment& s : k.segments)
          for (P2& q : s.p) q = on(a, q);
      }
      out.regions.push_back(std::move(r));
    }
    for (Draw d : inner.draws) {
      d.node = i;  // who shows it, wherever its source is
      d.region += regions;
      d.group += groups;
      for (std::uint32_t& q : d.clips) q += regions;
      d.clips.insert(d.clips.end(), clips.begin(), clips.end());
      d.paint.to_gradient = times(d.paint.to_gradient, *back);
      d.to_edge = times(d.to_edge, *back);
      d.paint.pointwise = d.paint.image != nullptr || d.paint.base != nullptr;  // a picture of a drawing is a function of the point
      out.draws.push_back(std::move(d));
    }
  }

  // Whether in the source of an inverse picture the paint counts as opaque, and not as it shows; and the paint so.
  static bool opaque_there(const std::optional<eval::EvaluatedPaint>* used) { return !used || !*used || opaque_there(**used); }
  static bool opaque_there(const eval::EvaluatedPaint& used) {
    using Kind = eval::EvaluatedPaint::Kind;
    if (used.kind == Kind::Form) return used.color[3] > 0 && (!used.form->base || opaque_there(*used.form->base));  // by what its lights lie on
    return used.kind == Kind::Solid || used.kind == Kind::Linear || used.kind == Kind::Radial || used.kind == Kind::Image;
  }
  static void make_opaque(Paint& p) {
    if (p.base) {
      Paint under = *p.base;
      make_opaque(under);
      p.base = std::make_shared<const Paint>(std::move(under));
    }
    if (p.color[3] > 0) p.color[3] = 1;
    double least = 1, most = 0;
    for (const Paint::Stop& s : p.stops) least = std::min(least, std::clamp(s.color[3], 0.0, 1.0)), most = std::max(most, std::clamp(s.color[3], 0.0, 1.0));
    // A gradient that is clear somewhere counts by its strongest stop.
    if (p.kind == Paint::Kind::Linear || p.kind == Paint::Kind::Radial)
      for (Paint::Stop& s : p.stops)
        if (most > 0) s.color[3] = least > 0 ? 1 : std::clamp(s.color[3], 0.0, 1.0) / most;
  }

  void leaf(std::uint32_t i, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    const S::Node& s = node(i);
    const S::Path2D* path_of = s.kind_as_Path2D();
    // A path without a source is a blurred picture, as far as that reaches.
    const bool whole = path_of && path_of->source_type() == S::PathSource::NONE && n.paints && n.paints->fill &&
                       n.paints->fill->kind == eval::EvaluatedPaint::Kind::Soft;
    if (n.geometry.kind == eval::NodeGeometry::Kind::None && !whole) return;
    const auto held = [](double v) { return std::clamp(v, 0.0, 1.0); };
    for (double v : {opacity_of(i), n[S::PropertyId::FillOpacity][0], n[S::PropertyId::StrokeOpacity][0]})
      if (std::isnan(v)) refuse(i, "an opacity that is not a number");
    const double opacity = held(opacity_of(i));
    const auto shows = [&](S::PropertyId own, const std::optional<eval::EvaluatedPaint>* used) {
      const double v = held(n[own][0]);
      return (opaque_paints && v > 0 && opaque_there(used) ? 1 : v) * opacity;
    };
    const double fill = shows(S::PropertyId::FillOpacity, n.paints ? &n.paints->fill : nullptr);
    const double stroke = shows(S::PropertyId::StrokeOpacity, n.paints ? &n.paints->stroke : nullptr);
    const double width = n[S::PropertyId::StrokeWidth][0] * stroke_scale_of(i);
    const S::Path2D* p = s.kind_as_Path2D();
    if (stroke > 0) finite_or_refuse(i, {width}, "a stroke's width");
    const bool lattice_node = p && p->source_type() == S::PathSource::LatticeLines;  // its width is its own affair
    if (!(fill > 0) && !(stroke > 0 && (width > 0 || lattice_node))) return;
    if (!mine(i)) return;
    if (of == Of::Card ? lit(i) != lit(card) : lit(i))
      refuse(i, of == Of::Card ? "a drawing in another light than its card" : "a drawing on the screen in scene light");
    const Affine m = times(frame, placed(i));
    for (double v : m)
      if (!std::isfinite(v)) refuse(i, "a transform that is not finite");
    if (lattice_node) {
      if (stroke > 0 && n[S::PropertyId::StrokeWidth][0] > 0) lattice(i, *p, stroke, group, clips);
      return;
    }
    if (p && p->source_type() == S::PathSource::ParametricCurve) traced(i);
    const std::vector<Run> runs = whole ? std::vector<Run>{} : path(i);
    if (runs.empty() && !whole) return;
    const auto add = [&](std::uint32_t region, const std::optional<eval::EvaluatedPaint>* used, S::PropertyId own, double alpha) {
      static const std::optional<eval::EvaluatedPaint> none;
      if (used && *used && (*used)->kind == eval::EvaluatedPaint::Kind::Soft && (*used)->sigma[0] == 0 && (*used)->sigma[1] == 0) {
        sharp(i, **used, own, m, region, alpha, group, clips, whole);
        return;
      }
      auto made = paint(i, used ? *used : none, own, m);
      if (!made) return;
      if (opaque_paints && opaque_there(used)) make_opaque(*made);
      out.draws.push_back({i, region, group, *made, alpha, clips, nullptr, {1, 0, 0, 1, 0, 0}});
    };
    const auto* ends = fill > 0 && n.paints ? n.paints->edge.get() : nullptr;
    if (ends && (whole || (n.paints->fill && n.paints->fill->kind == eval::EvaluatedPaint::Kind::Soft && n.paints->fill->sigma[0] == 0 && n.paints->fill->sigma[1] == 0)))
      refuse(i, "a soft edge about a picture that is not blurred, or has no outline");
    if (whole) {
      if (!(fill > 0)) return;
      if (n.paints->fill->inverse) refuse(i, "a whole picture that is inverse");
      constexpr double far = 1e7;
      out.regions.push_back({{{{-far, -far}, {{1, {P2{far, -far}}}, {1, {P2{far, far}}}, {1, {P2{-far, far}}}}, true}}});
      add(std::uint32_t(out.regions.size() - 1), &n.paints->fill, S::PropertyId::FillColor, fill);
      return;
    }
    if (fill > 0) {
      const std::uint32_t region = fill_region(runs, m, p && p->fill_rule() == S::FillRule::EvenOdd);
      const std::size_t before = out.draws.size();
      add(region, n.paints ? &n.paints->fill : nullptr, S::PropertyId::FillColor, fill);
      if (ends && out.draws.size() > before && inverse(m)) {
        const auto e = edge(i, *ends, out.regions[region], m);
        double widest = e->places.empty() ? 1 : 0;
        for (const auto& q : e->places) widest = std::max(widest, q.share);
        const auto b = box_of(e->outline);
        const double by = 0.5 * widest * e->softness;
        const P2 low{b[0] - by, b[1] - by}, high{b[2] + by, b[3] + by};
        out.regions[region] = {{{low, {{1, {P2{high.x, low.y}}}, {1, {high}}, {1, {P2{low.x, high.y}}}}, true}}};
        out.draws.back().edge = e;
      }
    }
    if (stroke > 0 && width > 0)
      add(stroke_region(i, runs, m, width), n.paints ? &n.paints->stroke : nullptr, S::PropertyId::StrokeColor, stroke);
  }

  static Blend blend(S::BlendMode m) {
    switch (m) {
      case S::BlendMode::Normal: return Blend::Normal;
      case S::BlendMode::Plus: return Blend::Plus;
      case S::BlendMode::Screen: return Blend::Screen;
      case S::BlendMode::Multiply: return Blend::Multiply;
      case S::BlendMode::Darken: return Blend::Darken;
      case S::BlendMode::Lighten: return Blend::Lighten;
      case S::BlendMode::Overlay: return Blend::Overlay;
      case S::BlendMode::SoftLight: return Blend::SoftLight;
      case S::BlendMode::Atop: return Blend::Atop;
      case S::BlendMode::ColorDodge: return Blend::ColorDodge;
      case S::BlendMode::ColorBurn: return Blend::ColorBurn;
      case S::BlendMode::HardLight: return Blend::HardLight;
      case S::BlendMode::Difference: return Blend::Difference;
      case S::BlendMode::Exclusion: return Blend::Exclusion;
      case S::BlendMode::Hue: return Blend::Hue;
      case S::BlendMode::Saturation: return Blend::Saturation;
      case S::BlendMode::Color: return Blend::Color;
      case S::BlendMode::Luminosity: return Blend::Luminosity;
      case S::BlendMode::PlusLighter: return Blend::PlusLighter;
    }
    throw Refused("a blend mode without a name");
  }

  // Siblings in order, each with those that are painted beside it.
  void in_order(std::vector<std::uint32_t> nodes, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    sort(nodes);
    for (std::uint32_t i : nodes)
      if (!away.contains(i)) with_beside(i, group, clips);
  }
  void with_beside(std::uint32_t i, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    const auto it = beside.find(i);
    if (it != beside.end())
      for (std::uint32_t k : it->second[0]) with_beside(k, group, clips);
    if (away.contains(i))
      visitor(i, group, clips);
    else
      subtree(i, group, clips);
    if (it != beside.end())
      for (std::uint32_t k : it->second[1]) with_beside(k, group, clips);
  }
  // A node that is painted beside another is in the pictures that hold that one's place. Of the nodes above itself that
  // don't, it keeps what fades their pictures, for what it draws as one, but nothing twice.
  void visitor(std::uint32_t i, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    if (!scene.nodes[i].visible) return hidden(i);
    const auto in = [](const std::vector<std::uint32_t>& all, std::uint32_t k) { return std::find(all.begin(), all.end(), k) != all.end(); };
    std::vector<std::uint32_t> opacities, layers_over;
    double left = 1;
    bool own = false, past = false, under = of != Of::Soft && of != Of::Layer;
    for (std::int32_t a = node(i).parent(); a >= 0; a = node(std::uint32_t(a)).parent()) {
      const std::uint32_t k = std::uint32_t(a);
      if ((of == Of::Soft || of == Of::Layer) && k == card) {
        under = true;
        break;
      }
      const bool holds = in(inside, k);
      if (!holds && node(k).world() && node(k).world()->size() > 0 && property(k, S::PropertyId::WorldChoice) != 0)
        refuse(i, "painted beside a node outside the layer that it is in");
      past = past || fades(k);
      if (past && !in(faded, k)) left *= property(k, S::PropertyId::Opacity), opacities.push_back(k);
      if (holds) continue;
      own = own || fades(k) || node(k).isolate();
      if (!solid_layer(k) && !in(layered, k)) left *= std::clamp(property(k, S::PropertyId::LayerOpacity), 0.0, 1.0), layers_over.push_back(k), own = true;
    }
    if (!under) refuse(i, "painted beside a node in a picture of its own, from outside that");
    finite_or_refuse(i, {left}, "a group's opacity");
    const std::size_t f = faded.size(), l = layered.size();
    if (own || left != 1) {
      left = std::clamp(left, 0.0, 1.0);
      if (!(left > 0)) return hidden(i);
      Group g;
      g.parent = group;
      g.node = i;
      g.opacity = left;
      group = std::uint32_t(out.groups.size());
      out.groups.push_back(g);
      faded.insert(faded.end(), opacities.begin(), opacities.end());
      layered.insert(layered.end(), layers_over.begin(), layers_over.end());
    }
    subtree(i, group, clips);
    faded.resize(f);
    layered.resize(l);
  }

  // What doesn't show has its place in paint order, which counts of a ground.
  void hidden(std::uint32_t i) {
    if (node(i).world() && node(i).world()->size() > 0 && property(i, S::PropertyId::WorldChoice) != 0) return order.push_back(i);
    std::vector<std::uint32_t> content;
    for (std::uint32_t k : children[i])
      if (node(k).part() == S::Part::Content && !away.contains(k)) content.push_back(k);
    sort(content);
    const auto with = [&](auto&& self, std::uint32_t k) -> void {
      const auto it = beside.find(k);
      if (it != beside.end())
        for (std::uint32_t q : it->second[0]) self(self, q);
      hidden(k);
      if (it != beside.end())
        for (std::uint32_t q : it->second[1]) self(self, q);
    };
    for (std::uint32_t k : content) with(with, k);
  }
  void subtree(std::uint32_t i, std::uint32_t group, std::vector<std::uint32_t> clips) {
    const std::size_t f = faded.size(), l = layered.size(), depth = inside.size();
    inside.push_back(i);
    shown(i, group, std::move(clips));
    faded.resize(f);
    layered.resize(l);
    inside.resize(depth);
  }
  void shown(std::uint32_t i, std::uint32_t group, std::vector<std::uint32_t> clips) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    const S::Node& s = node(i);
    if (!n.visible) return hidden(i);
    if (of != Of::Soft && !(of == Of::Layer && i == card) && s.world() && s.world()->size() > 0 && property(i, S::PropertyId::WorldChoice) != 0) {
      if (layers == nullptr) refuse(i, "stands before the camera in a way of its own, in a frame with 3D or on a card");
      const auto way = layers->way(i);
      if (way != standing::Layers::Way::Plain && stands_in(i).second != nullptr)
        refuse(i, "stands before the camera in a way of its own, in something that does");
      if (way == standing::Layers::Way::World) {
        if (group != 0 || !clips.empty()) refuse(i, "in the world, in a group that shows as one or under a clip");
        in_world.push_back(i);
        order.push_back(i);
        return;
      }
      if (way == standing::Layers::Way::Flat) {
        const standing::Seen seen = layers->seen(i, scene).value();
        if (seen.beyond) return through(i, seen, group, std::move(clips));
        apart.emplace(i, seen);
      }
    }
    content(i, group, std::move(clips));
  }
  // One that was seen on a plane: drawn as it was laid out, and laid from there by nine numbers.
  void through(std::uint32_t i, const standing::Seen& seen, std::uint32_t group, std::vector<std::uint32_t> clips) {
    const auto nine = [](const Affine& m) { return Nine{m[0], m[2], m[4], m[1], m[3], m[5], 0, 0, 1}; };
    const auto units = inverse(frame);
    const Nine to = reference::product(reference::product(nine(times(frame, seen.map)), *seen.beyond), nine(units.value()));
    for (double v : to)
      if (!std::isfinite(v)) refuse(i, "a place before the camera that is not finite");
    const auto back = reference::inverse(to);
    if (!back) return hidden(i);  // from its edge
    const int tilt = int(out.tilts.size());
    const std::size_t regions = out.regions.size(), draws = out.draws.size();
    const double times_before = std::exchange(out.traced_times, 0);
    out.tilts.push_back(to);
    apart.emplace(i, standing::Seen{{1, 0, 0, 1, 0, 0}, seen.stroke, 0});
    content(i, group, std::move(clips));
    for (std::size_t k = regions; k < out.regions.size(); ++k) out.regions[k].tilt = tilt;
    for (std::size_t k = draws; k < out.draws.size(); ++k) out.draws[k].tilt = tilt;
    out.traced_times = std::max(times_before, out.traced_times * largest(*back, out.width, out.height));
  }
  void content(std::uint32_t i, std::uint32_t group, std::vector<std::uint32_t> clips) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    const S::Node& s = node(i);
    switch (s.kind_type()) {
      case S::NodeKind::Group:
      case S::NodeKind::Path2D:
      case S::NodeKind::Text:
      case S::NodeKind::Equation:
      case S::NodeKind::FlexContainer:
      case S::NodeKind::GridContainer:
      case S::NodeKind::Glyph:
      // These draw nothing here, and what stands under them does.
      case S::NodeKind::Tracker:
      case S::NodeKind::Camera:
      case S::NodeKind::Light: break;
      case S::NodeKind::GradientStop:
      case S::NodeKind::StopList:
      case S::NodeKind::LinearGradient:
      case S::NodeKind::RadialGradient:
      case S::NodeKind::SoftPicture:
      case S::NodeKind::ImagePaint:
      case S::NodeKind::Footage:
      case S::NodeKind::FieldPaint:
      case S::NodeKind::FieldSet:
      case S::NodeKind::Form:
      case S::NodeKind::FormLamp:
      case S::NodeKind::FormPaint:
      case S::NodeKind::FormLight:
      case S::NodeKind::RestMesh:
      case S::NodeKind::Edge:
      case S::NodeKind::EdgePlace:
      case S::NodeKind::Shader:
      case S::NodeKind::ShaderValue:
      case S::NodeKind::Inside:
      case S::NodeKind::Table:
      case S::NodeKind::SampledField:
      case S::NodeKind::Cutter:
      case S::NodeKind::Rig:
      case S::NodeKind::ColorScale:
      case S::NodeKind::FrameFinish: return;
      case S::NodeKind::Surface:
      case S::NodeKind::Copies:  // of surfaces
      case S::NodeKind::Density:
      case S::NodeKind::Lines:
        if (of == Of::Soft || ((of == Of::Flat || of == Of::Layer) && n.opacity > 0)) refuse(i, std::string("a ") + S::EnumNameNodeKind(s.kind_type()) + ": 3D");
        break;
      default:
        if (n.opacity > 0) refuse(i, std::string("a ") + S::EnumNameNodeKind(s.kind_type()));
        return;
    }
    std::optional<std::uint32_t> clip, mask;
    std::vector<std::uint32_t> content;
    for (std::uint32_t k : children[i]) {
      const S::Part part = node(k).part();
      if (part == S::Part::Content) content.push_back(k);
      if (part == S::Part::Clip && scene.nodes[k].visible) clip = k;
      if (part == S::Part::Mask && scene.nodes[k].visible) mask = k;
    }
    const std::vector<std::uint32_t> outside = clips;
    if (clip) {
      const S::Path2D* p = node(*clip).kind_as_Path2D();
      if (!p) refuse(*clip, "a clip that is no path");
      if (const auto& used = scene.nodes[*clip].paints; used && used->edge) refuse(*clip, "a clip with a soft edge");
      if (p->source_type() == S::PathSource::LatticeLines) refuse(*clip, "a lattice as a clip");
      const Affine m = times(frame, placed(*clip));
      finite_or_refuse(*clip, {m[0], m[1], m[2], m[3], m[4], m[5]}, "a clip's transform");
      if (p->source_type() == S::PathSource::ParametricCurve) traced(*clip);
      clips.push_back(fill_region(path(*clip), m, p->fill_rule() == S::FillRule::EvenOdd));
    }
    const std::size_t before = out.draws.size();
    const std::uint32_t outer = group;
    const bool source = (of == Of::Soft || of == Of::Layer) && i == card;  // whose own blend mode and LayerOpacity are not in its picture
    if ((!source && (s.blend() != S::BlendMode::Normal || !solid_layer(i))) || s.isolate() || mask || fades(i)) {
      Group g;
      g.parent = group;
      g.node = i;
      g.opacity = source ? 1 : property(i, S::PropertyId::LayerOpacity);
      g.blend = source ? Blend::Normal : blend(s.blend());
      // Outside every group the frame lies below, and covers all.
      if (g.blend == Blend::Atop && group == 0 && (of == Of::Flat || of == Of::Screen)) g.blend = Blend::Normal;
      if (fades(i)) g.opacity = std::clamp(g.opacity, 0.0, 1.0) * std::clamp(opacity_of(i), 0.0, 1.0);
      finite_or_refuse(i, {g.opacity}, "a group's opacity");
      if (!(g.opacity > 0)) return hidden(i);
      if (fades(i))
        for (std::uint32_t k : fading(i)) faded.push_back(k);
      layered.push_back(i);
      g.masked = mask.has_value();
      group = std::uint32_t(out.groups.size());
      out.groups.push_back(g);
    }
    if (s.kind_type() != S::NodeKind::Surface && s.kind_type() != S::NodeKind::Copies) leaf(i, group, clips);
    in_order(content, group, clips);
    if (of == Of::Screen && outer == 0 && group != 0 && out.draws.size() > before && s.blend() != S::BlendMode::Normal &&
        s.blend() != S::BlendMode::Plus && s.blend() != S::BlendMode::Atop)
      refuse(i, std::string("blends as ") + S::EnumNameBlendMode(s.blend()) + " with the 3D below it");
    if (mask && out.draws.size() > before) {
      Group g;
      g.parent = group;
      g.node = *mask;
      g.is_mask = true;
      g.luminance = s.mask_kind() == S::MaskKind::Luminance;
      const std::uint32_t at = std::uint32_t(out.groups.size());
      out.groups.push_back(g);
      const bool before = std::exchange(opaque_paints, false);  // a mask is what comes and goes
      subtree(*mask, at, outside);
      opaque_paints = before;
    }
  }

  void begin() {
    out.background = background_of(c, scene);
    if (c.generated() && c.generated()->size() > 0) throw Refused("a generated clip");
    const std::uint32_t count = c.nodes()->size();
    children.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::int32_t p = node(i).parent();
      if (p >= 0)
        children[std::size_t(p)].push_back(i);
      else if (node(i).part() == S::Part::Content)
        roots.push_back(i);
      if (const auto* by = node(i).order_by())
        if (const double k = property(i, S::PropertyId::Order); k >= 1 && k <= double(by->size()) && k == std::floor(k)) {
          const S::OrderBy& one = *by->Get(flatbuffers::uoffset_t(k) - 1);
          beside[one.node()][one.side() == S::OrderSide::InFront ? 1 : 0].push_back(i);
          away.emplace(i, one.node());
        }
    }
    for (auto& [host, sides] : beside)
      for (auto& side : sides) sort(side);
  }

  void size(int width, int height) {
    out.width = width;
    out.height = height;
    if (laid != nullptr) {
      frame = *laid;
      const auto [a, b, c1, d, x, y] = frame;
      unit = std::sqrt(std::fabs(a * d - b * c1));
      // A turn, a mirror and one scale leave a stroke a stroke.
      if (std::fabs(a * c1 + b * d) > 1e-7 * unit * unit || std::fabs(std::hypot(a, b) - std::hypot(c1, d)) > 1e-7 * unit) throw Refused("a view that is stretched more one way than the other");
      return;
    }
    const double fw = c.frame_size()->x(), fh = c.frame_size()->y();
    unit = height / fh;
    if (!(std::fabs(width / fw - unit) <= 1e-6 * unit))
      throw Refused("a size of another shape than the scene's frame, " + std::to_string(fw) + " by " + std::to_string(fh));
    frame = {width / fw, 0, 0, -unit, 0.5 * width, 0.5 * height};
  }
  /// The first of the draws that lies over the finish: from there on all are fixed to the frame, and no group is cut in two. Layers
  /// in the world don't count: whatever is flat lies on their picture.
  std::size_t over_finish() const {
    const auto* said = c.finish() < c.nodes()->size() ? node(c.finish()).kind_as_FrameFinish() : nullptr;
    const auto* over = said != nullptr ? said->over() : nullptr;
    const auto fixed = [&](std::size_t k) {
      for (std::int64_t i = out.draws[k].node; i >= 0; i = node(std::uint32_t(i)).parent())
        if ((over != nullptr && std::find(over->begin(), over->end(), std::uint32_t(i)) != over->end()) || (layers != nullptr && layers->fixed(std::uint32_t(i)))) return true;
      return false;
    };
    return eval::over_finish(out.draws.size(), fixed, [&](auto&& take) {
      for (std::uint32_t g = 1; g < out.groups.size(); ++g) {
        std::size_t first = out.draws.size(), last = 0;
        for (std::size_t k = 0; k < out.draws.size(); ++k)
          for (std::uint32_t in = out.draws[k].group; in != 0; in = out.groups[in].parent)
            if (in == g) first = std::min(first, k), last = k + 1;
        if (first < last) take(first, last);
      }
    });
  }

  void make(int width, int height) {
    begin();
    size(width, height);
    in_order(roots, 0, {});
  }

  // The box of what region r can cover.
  static std::array<double, 4> box_of(const Region& r) {
    std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    const auto take = [&](P2 p) {
      b = {std::min(b[0], p.x), std::min(b[1], p.y), std::max(b[2], p.x), std::max(b[3], p.y)};
    };
    for (const Contour& k : r.contours) {
      take(k.start);
      for (const Segment& s : k.segments)
        for (int q = 0; q < s.degree; ++q) take(s.p[std::size_t(q)]);
    }
    // A miter reaches limit / 2 widths from its corner, a square cap's corner 0.71.
    double widest = 1;
    for (const Contour& k : r.contours)
      for (double w : k.widths) widest = std::max(widest, w);
    const double grow = r.stroke ? r.half_width * widest * std::max(1.5, r.join == Join::Miter ? r.miter_limit : 0) : 0;
    return {b[0] - grow, b[1] - grow, b[2] + grow, b[3] + grow};
  }

  // The card of node i, or nothing where it shows nothing.
  std::optional<Card> make_card(std::uint32_t i, double pixels_per_unit, bool above_white) {
    if (!scene.nodes[i].visible) return std::nullopt;
    of = Of::Card;
    card = i;
    out.above_white = above_white && !lit(i);
    unit = pixels_per_unit;
    frame = {unit, 0, 0, -unit, 0, 0};
    begin();
    subtree(i, 0, {});
    if (out.draws.empty()) return std::nullopt;
    if (node(i).blend() != S::BlendMode::Normal) refuse(i, "a card with a blend mode");
    for (std::int32_t p = node(i).parent(); p >= 0; p = node(std::uint32_t(p)).parent()) {
      const std::uint32_t k = std::uint32_t(p);
      const bool acts = std::any_of(children[k].begin(), children[k].end(), [&](std::uint32_t q) {
        return (node(q).part() == S::Part::Clip || node(q).part() == S::Part::Mask) && scene.nodes[q].visible;
      });
      if (acts || node(k).blend() != S::BlendMode::Normal || property(k, S::PropertyId::LayerOpacity) != 1 ||
          (fades(k) && scene.nodes[k].within != 1))
        refuse(i, "a card in a group that shows as one (" + name(k) + ")");
    }
    // Each draw reaches as far as its shape; the whole is moved so that it starts at the picture's corner.
    std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (const Draw& d : out.draws) {
      const auto r = box_of(out.regions[d.region]);
      b = {std::min(b[0], r[0]), std::min(b[1], r[1]), std::max(b[2], r[2]), std::max(b[3], r[3])};
    }
    if (!(b[0] <= b[2])) return std::nullopt;
    if (!(b[2] - b[0] < 1e5 && b[3] - b[1] < 1e5)) refuse(i, "a card too large for its scale");
    const P2 by{std::ceil(-b[0]) + 1, std::ceil(-b[1]) + 1};
    for (Region& r : out.regions)
      for (Contour& k : r.contours) {
        k.start = k.start + by;
        for (Segment& s : k.segments)
          for (P2& q : s.p) q = q + by;
      }
    for (Draw& d : out.draws) {
      auto& g = d.paint.to_gradient;
      g[4] -= g[0] * by.x + g[2] * by.y;
      g[5] -= g[1] * by.x + g[3] * by.y;
      auto& e = d.to_edge;
      e[4] -= e[0] * by.x + e[2] * by.y;
      e[5] -= e[1] * by.x + e[3] * by.y;
    }
    Card made;
    made.node = i;
    made.display_referred = !lit(i);
    made.world = scene.nodes[i].world;
    made.pixels_per_unit = unit;
    made.origin = by;
    made.box = {b[0] + by.x, b[1] + by.y, b[2] + by.x, b[3] + by.y};
    out.width = int(std::ceil(made.box[2])) + 1;
    out.height = int(std::ceil(made.box[3])) + 1;
    made.picture = std::move(out);
    return made;
  }
};

Maker maker(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene) {
  return {package, evaluator, scene, *package.package()->composition(), {}, {}, 1, {}, {}, Of::Flat, kNone, 1.0 / 256};
}

}  // namespace

Picture picture_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                   int width, int height, LaidDown laid) {
  const standing::Layers layers(package, evaluator, scene);
  Maker m = maker(package, evaluator, scene);
  m.layers = &layers, m.laid = laid;
  m.make(width, height);
  if (!m.in_world.empty()) m.refuse(m.in_world.front(), "a layer in the world, in a picture of one instant");
  return std::move(m.out);
}

Picture screen_picture(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                       int width, int height, bool above_white, LaidDown laid) {
  Maker m = maker(package, evaluator, scene);
  m.of = Of::Screen, m.laid = laid;
  m.out.above_white = above_white;
  m.make(width, height);
  return std::move(m.out);
}

void refuse_finish(const ir::Container& package, const eval::EvaluatedScene& at) {
  const S::Composition& c = *package.package()->composition();
  if (c.finish() >= c.nodes()->size()) return;
  std::string fault;
  const auto now = eval::finish_at([&](S::PropertyId id, std::size_t k) { return at.nodes[c.finish()][id][k]; }, at.time, &fault);
  if (now || !fault.empty() || eval::may_shine(c) || eval::may_pass_white(c)) throw Refused("node " + std::to_string(c.finish()) + ": a finish on the whole frame");
}

void code_of_paints(CodeOfPaints gives) { paint_code = std::move(gives); }
void pictures_of_footage(PicturesOfFootage gives) { footage_pictures = std::move(gives); }

Views::Views(std::shared_ptr<const eval::OpenedPackage> package) {
  std::scoped_lock lock(openable.mutex);
  openable.all[&package->container()] = std::move(package);
}
Views::~Views() {
  std::scoped_lock lock(openable.mutex);
  openable.all.clear(), openable.views.clear(), openable.through.clear();
}

void refuse_effects(const ir::Container& package, const eval::EvaluatedScene& at) {
  if (const auto* effects = package.package()->composition()->effects())
    for (const std::uint32_t k : *effects)
      if (at.nodes[k][S::PropertyId::Visible][0] != 0) throw Refused("node " + std::to_string(k) + ": an effect on the whole frame, by a shader of the package's own: pld-exact-frame draws it");
}

namespace {
// A picture with nothing in it that none of its draws uses: then those that show the same are the same.
Picture without_the_unused(Picture p) {
  constexpr std::uint32_t kGone = 0xFFFFFFFFu;
  std::vector<std::uint32_t> regions(p.regions.size(), kGone), groups(p.groups.size(), kGone), tilts(p.tilts.size(), kGone);
  groups[0] = 0;
  for (const Draw& d : p.draws) {
    regions[d.region] = 0;
    for (std::uint32_t r : d.clips) regions[r] = 0;
    for (std::uint32_t g = d.group; g != 0; g = p.groups[g].parent) groups[g] = 0;
    if (d.tilt >= 0) tilts[std::size_t(d.tilt)] = 0;
  }
  for (std::size_t r = 0; r < regions.size(); ++r)
    if (regions[r] != kGone && p.regions[r].tilt >= 0) tilts[std::size_t(p.regions[r].tilt)] = 0;
  const auto keep = [](std::vector<std::uint32_t>& of, auto& from) {
    std::uint32_t n = 0;
    for (std::size_t k = 0; k < of.size(); ++k)
      if (of[k] != kGone) {
        of[k] = n;
        if (n != k) from[n] = std::move(from[k]);
        ++n;
      }
    from.resize(n);
  };
  keep(regions, p.regions), keep(groups, p.groups), keep(tilts, p.tilts);
  for (Group& g : p.groups) g.parent = groups[g.parent];
  for (Region& r : p.regions)
    if (r.tilt >= 0) r.tilt = int(tilts[std::size_t(r.tilt)]);
  for (Draw& d : p.draws) {
    d.region = regions[d.region], d.group = groups[d.group];
    for (std::uint32_t& r : d.clips) r = regions[r];
    if (d.tilt >= 0) d.tilt = int(tilts[std::size_t(d.tilt)]);
  }
  return p;
}

// `made` makes the same picture whose sums are held at white, or not. What lies over a finish ends at white, what lies under it doesn't.
template <class Made>
Parted parted(Made&& made) {
  Maker above = made(false), under = made(true);
  if (above.out.draws.size() != under.out.draws.size()) throw std::logic_error("a picture that is not held at white has other drawings");
  const auto from = std::ptrdiff_t(above.over_finish());
  above.out.draws.erase(above.out.draws.begin(), above.out.draws.begin() + from);
  under.out.draws.erase(under.out.draws.begin() + from, under.out.draws.end());
  above.out.traced.clear(), above.out.traced_times = 0;  // the other tells of them
  return {without_the_unused(std::move(under.out)), without_the_unused(std::move(above.out))};
}
}  // namespace

Parted parted_picture(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene, int width, int height) {
  const standing::Layers layers(package, evaluator, scene);
  return parted([&](bool above_white) {
    Maker m = maker(package, evaluator, scene);
    m.layers = &layers, m.out.above_white = above_white;
    m.make(width, height);
    if (!m.in_world.empty()) m.refuse(m.in_world.front(), "a layer in the world, in a picture of one instant");
    return m;
  });
}

Before before_the_camera(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const eval::Shutter& shutter,
                         int width, int height, bool under_finish, LaidDown laid) {
  Before out;
  const std::vector<std::int64_t> steps = evaluator.step_times(frame, shutter);
  const std::int64_t start = evaluator.grid().frame_start(frame);
  const eval::EvaluatedScene opening = evaluator.evaluate(start);
  const standing::Layers layers(package, evaluator, opening);
  out.world.width = width;
  out.world.height = height;
  if (!layers.any_in_world()) {  // each instant is a picture of its own
    if (!under_finish) refuse_finish(package, opening);
    for (std::int64_t t : steps) {
      const eval::EvaluatedScene scene = evaluator.evaluate(t);
      const auto made = [&](bool above_white) {
        Maker m = maker(package, evaluator, scene);
        m.layers = &layers, m.out.above_white = above_white, m.laid = laid;
        m.make(width, height);
        m.out.background = background_of(m.c, opening);
        return m;
      };
      if (under_finish) {
        Parted p = parted(made);
        out.flat.push_back(std::move(p.under)), out.fixed.push_back(std::move(p.over));
      } else {
        out.flat.push_back(std::move(made(false).out));
      }
    }
    return out;
  }
  // All that isn't smeared is seen in the middle of the shutter; what is, from its opening to one Flick before it closes.
  std::array<std::int64_t, 3> instants{start, start, start};
  if (shutter.steps > 1) {
    const std::int64_t length = evaluator.grid().frame_start(frame + 1) - instants[0];
    instants[1] += std::int64_t(__int128(shutter.angle) * length / 720);
    instants[2] += std::int64_t(__int128(shutter.angle) * length / 360) - 1;
  }
  const std::array<eval::EvaluatedScene, 3> scenes{opening, evaluator.evaluate(instants[1]), evaluator.evaluate(instants[2])};
  const eval::EvaluatedScene& middle = scenes[1];
  out.half_tan = layers.half_tan(middle);
  const auto flat_made = [&](bool above_white) {
    Maker m = maker(package, evaluator, middle);
    m.layers = &layers, m.out.above_white = above_white, m.laid = laid;
    m.make(width, height);
    return m;
  };
  Maker flat_ones = flat_made(under_finish);
  out.world.background = background_of(flat_ones.c, opening);
  if (!under_finish) refuse_finish(package, middle);
  for (const Group& g : flat_ones.out.groups)
    if (g.parent == 0 && !g.is_mask && g.blend != Blend::Normal && g.blend != Blend::Plus)
      flat_ones.refuse(g.node, "a flat drawing that blends otherwise than by Normal or Plus with layers in the world");
  out.in_world = true;

  std::vector<standing::Place> places;                  // of the upright ones
  std::vector<WorldLayer> upright, leaning;
  std::vector<std::optional<std::uint32_t>> stand, lie;  // the node on whose plane they do, and that on which they do
  const auto nine = [](const Affine& m) { return Nine{m[0], m[2], m[4], m[1], m[3], m[5], 0, 0, 1}; };
  const auto lens = [&](double unit) {
    const auto l = layers.lens(middle);
    Plane p;
    p.lens = l.lens * unit, p.focus = l.focus, p.most = l.most * unit, p.fades = l.fades;
    return p;
  };
  // How often the picture is as large on the frame, where it is largest.
  const auto times_large = [&](const Plane& p) {
    double large = 0;
    for (std::size_t k = 0; k < 3; ++k) {
      const auto plane = inverse(p.seen[k]), picture = inverse(p.drawing[k]);
      if (!plane || !picture) continue;
      for (int n = 0; n <= 20 * 21 + 20; ++n) {
        const P2 q{width * (n % 21) / 20.0, height * (n / 21) / 20.0};
        if (const double near = at(row_of(*plane, 2), q); near > 0 && near * p.fades[0] < 1)
          if (const double least = stretches(product(*picture, *plane), q)[1]; least > 0) large = std::max(large, 1 / least);
      }
    }
    return large;
  };
  const auto painted_at = [&](std::uint32_t i) {
    const auto at = std::find(flat_ones.order.begin(), flat_ones.order.end(), i);
    if (at == flat_ones.order.end()) flat_ones.refuse(i, "a ground in a group that doesn't show at all");
    return std::size_t(at - flat_ones.order.begin());
  };
  for (const std::uint32_t i : flat_ones.in_world) {
    const bool leans = layers.on_plane(i);
    const auto ground = layers.ground(i);
    const auto seen = leans ? std::optional(standing::Seen{}) : layers.seen(i, middle);
    const double fade = leans ? 1 : seen ? layers.fade(seen->z) : 0;
    const eval::EvaluatedNode& n = middle.nodes[i];
    WorldLayer l;
    l.node = i;
    l.painted = painted_at(i);
    l.opacity = std::clamp(n.opacity, 0.0, 1.0) * std::clamp(n[S::PropertyId::LayerOpacity][0], 0.0, 1.0) * fade;
    l.brightness = n.brightness;
    if (std::isnan(l.opacity) || !std::isfinite(l.brightness)) flat_ones.refuse(i, "an opacity or a brightness that is not finite");
    if (!(l.opacity > 0)) continue;
    // Its picture is drawn as it was laid out, and laid from there as it is seen.
    Maker m = maker(package, evaluator, middle);
    m.of = Of::Layer;
    m.card = i;
    m.layers = &layers;
    m.out.above_white = true;
    m.apart.emplace(i, layers.laid(i));
    m.laid = laid;
    m.begin();
    m.size(width, height);
    const auto drawn = inverse(times(m.frame, m.placed(i)));
    if (!drawn) continue;  // it is pressed flat
    m.subtree(i, 0, {});
    if (!m.in_world.empty()) flat_ones.refuse(i, "holds a layer in the world");
    if (m.out.draws.empty()) continue;
    l.blend = Maker::blend(m.node(i).blend());
    // What lies on another takes that one's moments.
    const bool smeared = layers.smeared(leans && ground ? *ground : i);
    // Where the layer's own node has moved it in its layout at an instant, from there, in the picture's pixels.
    const auto own = [&](const eval::EvaluatedScene& at) {
      Maker place = maker(package, evaluator, at);
      place.apart.emplace(i, standing::Seen{});
      return times(place.placed(i), *drawn);
    };
    double large = 0;
    if (leans) {
      const auto onto = layers.onto_plane(i);
      if (!onto) continue;  // it was laid out from the plane's edge
      l.plane = lens(m.unit);
      for (std::size_t k = 0; k < 3; ++k) {
        const eval::EvaluatedScene& at = smeared ? scenes[k] : middle;
        l.plane->drawing[k] = product(*onto, nine(own(at)));
        l.plane->seen[k] = product(nine(m.frame), layers.plane_seen(i, at));
      }
    } else {
      l.blur = layers.disc(seen->z, middle) * m.unit;
      if (seen->beyond) l.plane = lens(m.unit), l.upright = true, l.plane->fades = {1e-9 * seen->z, 1e-9 * seen->z};
      for (std::size_t k = 0; k < 3; ++k) {
        const eval::EvaluatedScene& at = smeared ? scenes[k] : middle;
        const auto then = k == 1 ? seen : layers.seen(i, at);
        if (!then) flat_ones.refuse(i, "a layer in the world that passes the eye while the shutter is open");
        l.z[k] = then->z;
        if (l.plane) {  // it faces the camera with the disc of its middle all over
          l.plane->drawing[k] = product(*then->beyond, nine(own(at)));
          l.plane->seen[k] = nine(times(m.frame, then->map));
          for (double& v : l.plane->seen[k]) v *= seen->z;
          continue;
        }
        Maker place = maker(package, evaluator, at);
        place.apart.emplace(i, *then);
        place.unit = m.unit;
        l.seen[k] = times(times(m.frame, place.placed(i)), *drawn);
        for (double v : l.seen[k])
          if (!std::isfinite(v)) flat_ones.refuse(i, "a place before the camera that is not finite");
        large = std::max(large, stretches(l.seen[k]).first);
      }
    }
    if (l.plane) {
      for (std::size_t k = 0; k < 27; ++k)
        if (!std::isfinite(l.plane->seen[k / 9][k % 9] + l.plane->drawing[k / 9][k % 9])) flat_ones.refuse(i, "a place before the camera that is not finite");
      large = m.out.traced.empty() ? 0 : times_large(*l.plane);
    }
    Picture& lies_on_them = flat_ones.out;
    lies_on_them.traced.insert(lies_on_them.traced.end(), m.out.traced.begin(), m.out.traced.end());
    lies_on_them.traced_times = std::max(lies_on_them.traced_times, large * m.out.traced_times);
    l.picture = std::make_shared<const Picture>(std::move(m.out));
    (leans ? lie : stand).push_back(leans ? layers.lies_on(i) : ground);
    if (!leans) places.push_back(layers.place(i, seen->z, middle));
    (leans ? leaning : upright).push_back(std::move(l));
  }
  std::vector<std::optional<std::uint32_t>> grounds;
  for (std::size_t k : standing::back_to_front(places)) out.world.layers.push_back(std::move(upright[k])), grounds.push_back(stand[k]);
  for (std::size_t k = 0; k < leaning.size(); ++k) out.world.layers.push_back(std::move(leaning[k])), grounds.push_back(lie[k]);
  for (std::size_t k = 0; k < grounds.size(); ++k) {
    if (!grounds[k]) continue;
    auto& all = out.world.layers;
    std::size_t g = 0;
    while (g < all.size() && all[g].node != *grounds[k]) ++g;
    if (g == all.size()) {  // it shows nothing, and is their ground all the same
      WorldLayer bare;
      bare.node = *grounds[k];
      bare.picture = std::make_shared<const Picture>();
      const double unit = flat_ones.unit;
      bare.plane = lens(unit);
      for (std::size_t n = 0; n < 3; ++n)
        bare.plane->seen[n] = product(nine(flat_ones.frame), layers.plane_seen(bare.node, layers.smeared(bare.node) ? scenes[n] : middle));
      bare.painted = painted_at(bare.node);
      grounds.push_back(layers.lies_on(bare.node));
      all.push_back(std::move(bare));
    }
    all[k].ground = g;
  }
  if (under_finish) {
    Parted p = parted(flat_made);
    p.under.traced = std::move(flat_ones.out.traced), p.under.traced_times = flat_ones.out.traced_times;  // the layers' among them
    flat_ones.out = std::move(p.under);
    out.fixed.push_back(std::move(p.over));
  }
  out.flat.push_back(std::move(flat_ones.out));
  return out;
}

std::vector<Card> cards(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                        double pixels_per_unit, bool above_white) {
  std::vector<Card> out;
  const auto& nodes = *package.package()->composition()->nodes();
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes.Get(i)->embedding() == S::Embedding::PlanarInWorld)
      if (auto made = maker(package, evaluator, scene).make_card(i, pixels_per_unit, above_white)) out.push_back(std::move(*made));
  return out;
}

}  // namespace palladion::reference
