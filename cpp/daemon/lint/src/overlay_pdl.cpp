// A frame's evaluated 2D overlay as PDL (overlay_pdl.h).
#include "palladion/daemon/lint/overlay_pdl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"

namespace palladion::daemon::lint {
namespace {

namespace S = palladion::schema;

[[noreturn]] void refuse(const std::string& at, const std::string& what) {
  throw std::invalid_argument(at + ": " + what);
}

// x' = a x + c y + e, y' = b x + d y + f, in double.
struct Affine {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  std::array<double, 2> apply(double x, double y) const { return {a * x + c * y + e, b * x + d * y + f}; }
};

// Never silently snap a channel to a code: the reference would judge another colour.
std::optional<std::uint8_t> channel_code(float v, const std::string& at) {
  if (!(std::isfinite(v) && v >= 0 && v <= 1)) refuse(at, "a colour channel outside [0, 1]: " + std::to_string(v));
  const double k = std::round(double(v) * 255.0);
  if (v != float(k / 255.0)) return std::nullopt;
  return std::uint8_t(k);
}

std::uint8_t background_code(float v) {
  const auto code = channel_code(v, "view.background");
  if (!code) refuse("view.background", "PDL v1 stores codes for the background, as does v2");
  return *code;
}

struct Solid {
  std::array<std::uint8_t, 4> bytes{};
  std::optional<std::array<float, 4>> channels;
};

Solid solid(const S::Vec4f& c, const std::string& at) {
  auto r = channel_code(c.x(), at);
  auto g = channel_code(c.y(), at);
  auto b = channel_code(c.z(), at);
  if (r && g && b) return {{*r, *g, *b, 255}, std::nullopt};
  return {{}, std::array{c.x(), c.y(), c.z(), 1.f}};
}

// The largest pixel coordinate written: pld-exact takes a path's pixel bounds as int before it
// clips, so a coordinate must stay well inside int's range; 2^24 is also where float32 stops
// holding whole pixels.
constexpr double kMaxCoordinatePx = double(1 << 24);

void check_range(double v, const std::string& at) {
  if (!(std::abs(v) <= kMaxCoordinatePx))
    refuse(at, "a point " + std::to_string(v) + " pixels from the origin, beyond the reference's range of 2^24");
}

void check_range(std::span<const float> xy, const std::string& at) {
  for (float v : xy) check_range(double(v), at);
}

int verb_points(std::uint8_t v) { return v == 2 ? 2 : v == 3 ? 3 : v == 4 ? 0 : 1; }

// Checks the verbs as curve::Path::from and PDL's reader take them: a path begins with a move
// (a segment after a close continues from the closed subpath's start), and the points match.
void check_verbs(std::span<const std::uint8_t> verbs, std::size_t points, const std::string& at) {
  std::size_t need = 0;
  if (!verbs.empty() && verbs[0] != 0) refuse(at, "a path that does not begin with a move");
  for (std::uint8_t v : verbs) {
    if (v > 4) refuse(at, "unknown path verb " + std::to_string(v));
    need += std::size_t(verb_points(v));
  }
  if (need != points) refuse(at, "its verbs take " + std::to_string(need) + " points, it has " + std::to_string(points));
}

struct List {
  struct Path {
    std::uint32_t verb_start, verb_count, point_start, point_count;
    float bbox[4];
  };
  struct Node {
    std::uint32_t path, paint, rule;
    float opacity;
    std::uint32_t flags;
    float stroke_width;
  };
  std::vector<std::uint8_t> verbs;
  std::vector<float> points;
  std::vector<Path> paths;
  std::vector<Solid> paints;
  std::vector<Node> nodes;

  // Appends a path of pixel-space points; returns its index.
  std::uint32_t path(std::span<const std::uint8_t> v, std::span<const float> xy) {
    Path p{std::uint32_t(verbs.size()), std::uint32_t(v.size()), std::uint32_t(points.size() / 2),
           std::uint32_t(xy.size() / 2), {0, 0, 0, 0}};
    if (!xy.empty()) {
      p.bbox[0] = p.bbox[2] = xy[0];
      p.bbox[1] = p.bbox[3] = xy[1];
      for (std::size_t i = 0; i + 1 < xy.size(); i += 2) {
        p.bbox[0] = std::min(p.bbox[0], xy[i]);
        p.bbox[1] = std::min(p.bbox[1], xy[i + 1]);
        p.bbox[2] = std::max(p.bbox[2], xy[i]);
        p.bbox[3] = std::max(p.bbox[3], xy[i + 1]);
      }
    }
    verbs.insert(verbs.end(), v.begin(), v.end());
    points.insert(points.end(), xy.begin(), xy.end());
    paths.push_back(p);
    return std::uint32_t(paths.size() - 1);
  }
};

struct Out {
  std::vector<std::uint8_t> b;
  void u8(std::uint8_t v) { b.push_back(v); }
  void u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(v >> (8 * i)));
  }
  void f32(float v) {
    std::uint32_t u;
    std::memcpy(&u, &v, 4);
    u32(u);
  }
  void identity() {
    for (float v : {1.f, 0.f, 0.f, 1.f, 0.f, 0.f}) f32(v);
  }
  void pad4() {
    while (b.size() % 4) b.push_back(0);
  }
};

std::vector<std::uint8_t> serialize(const List& l, float width, float height, const std::array<std::uint8_t, 4>& bg) {
  Out o;
  for (char c : {'P', 'D', 'L', '1'}) o.u8(std::uint8_t(c));
  const bool floats = std::any_of(l.paints.begin(), l.paints.end(), [](const Solid& p) { return p.channels.has_value(); });
  o.u32(floats ? 2 : 1);
  o.f32(width);
  o.f32(height);
  o.u32(1);    // frame_count
  o.f32(1.f);  // fps: one still frame
  o.u32(std::uint32_t(l.verbs.size()));
  o.u32(std::uint32_t(l.points.size() / 2));
  o.u32(std::uint32_t(l.paths.size()));
  o.u32(0);  // stops
  o.u32(std::uint32_t(l.paints.size()));
  o.u32(std::uint32_t(l.nodes.size()));
  o.u32(1);  // groups: group 0, the identity
  o.u32(0);  // flags
  for (std::uint8_t c : bg) o.u8(c);
  o.u32(0);  // reserved
  for (std::uint8_t v : l.verbs) o.u8(v);
  o.pad4();
  for (float v : l.points) o.f32(v);
  for (const List::Path& p : l.paths) {
    o.u32(p.verb_start);
    o.u32(p.verb_count);
    o.u32(p.point_start);
    o.u32(p.point_count);
    for (float v : p.bbox) o.f32(v);
  }
  for (const auto& paint : l.paints) {
    o.u32(paint.channels ? 3 : 0);
    for (std::uint8_t c : paint.bytes) o.u8(c);
    for (int i = 0; i < 6; ++i) o.f32(paint.channels && i < 4 ? (*paint.channels)[i] : 0.f);
    o.identity();
    o.u32(0);
    o.u32(0);
    o.u32(0);
    o.u32(0);
  }
  for (const List::Node& n : l.nodes) {
    o.u32(0);  // DRAW
    o.u32(n.path);
    o.u32(n.paint);
    o.u32(n.rule);
    o.u32(0);  // group 0
    o.identity();
    o.f32(n.opacity);
    o.u32(n.flags);
    o.f32(n.stroke_width);
    o.u32(0);
    o.u32(0);
  }
  o.identity();  // group 0, frame 0
  o.f32(1.f);
  return std::move(o.b);
}

curve::Cap cap(S::LineCap c, const std::string& at) {
  switch (c) {
    case S::LineCap::Butt: return curve::Cap::Butt;
    case S::LineCap::Round: return curve::Cap::Round;
    case S::LineCap::Square: return curve::Cap::Square;
  }
  refuse(at, "unknown line cap");
}

curve::Join join(S::LineJoin j, const std::string& at) {
  switch (j) {
    case S::LineJoin::Miter: return curve::Join::Miter;
    case S::LineJoin::Round: return curve::Join::Round;
    case S::LineJoin::Bevel: return curve::Join::Bevel;
  }
  refuse(at, "unknown line join");
}

}  // namespace

std::vector<std::uint8_t> overlay_pdl(const S::FrameSnapshot& snap, const ResourceLookup& resource,
                                      const OverlayPdlOptions& opt, OverlayPdlStats* stats) {
  if (opt.width <= 0 || opt.height <= 0) refuse("options", "the output size must be positive");
  if (!(opt.stroke_tolerance_px > 0)) refuse("options", "the stroke tolerance must be positive");
  const S::ViewSection* view = snap.view();
  if (!view || !view->frame_size() || !view->background()) refuse("view", "no frame size or background");
  const double fw = view->frame_size()->x();
  if (!(std::isfinite(fw) && fw > 0)) refuse("view.frame_size", "the width must be positive and finite");
  if (const S::Tier1Section* t1 = snap.tier1()) {
    const std::size_t draws = t1->draws() ? t1->draws()->size() : 0, cards = t1->cards() ? t1->cards()->size() : 0;
    if (draws || cards)
      refuse("tier1", "the frame has Tier-1 content (" + std::to_string(draws) + " draws, " + std::to_string(cards) +
                          " cards): the exact-area reference covers 2D-only frames");
  }
  if (snap.finish()) refuse("finish", "the frame has a finish, or light above white: PDL has neither, nor what is fixed over it");
  const S::OverlaySection* ov = snap.overlay();
  if (!ov || !ov->steps() || ov->steps()->size() != 1)
    refuse("overlay.steps", std::to_string(ov && ov->steps() ? ov->steps()->size() : 0) +
                                " steps: PDL holds one, so take a frame whose overlay is still or one shutter step");

  const std::array<std::uint8_t, 4> bg{background_code(view->background()->x()),
                                       background_code(view->background()->y()),
                                       background_code(view->background()->z()), 255};
  const double s = double(opt.width) / fw;
  OverlayPdlStats st;
  st.scale = s;
  List list;
  const S::OverlayStep* step = ov->steps()->Get(0);
  const std::size_t n = step && step->draws() ? step->draws()->size() : 0;
  if (step && step->groups() && step->groups()->size()) refuse("overlay.steps[0]", "groups of draws that show as one");
  std::vector<std::uint8_t> verbs;
  std::vector<double> local;  // x, y in path-local units
  std::vector<float> widths;  // a stroke's at each point, or none
  std::vector<float> px;
  for (std::size_t di = 0; di < n; ++di) {
    const S::Draw2D* d = step->draws()->Get(std::uint32_t(di));
    const std::string at = "overlay.steps[0].draws[" + std::to_string(di) + "]";
    if (!d->transform()) refuse(at, "no transform");
    if (d->blend()) refuse(at, "a blend mode other than Normal");
    const S::SolidPaint* paint = d->paint_as_SolidPaint();
    if (!paint || !paint->color()) refuse(at, "a paint other than solid");
    const S::Vec4f& c = *paint->color();
    if (!(std::isfinite(c.w()) && c.w() >= 0 && c.w() <= 1 && std::isfinite(d->opacity()) && d->opacity() >= 0 &&
          d->opacity() <= 1))
      refuse(at, "an alpha or opacity outside [0, 1]");

    verbs.clear();
    local.clear();
    widths.clear();
    if (const S::PathGeometry* g = d->geometry_as_PathGeometry()) {
      if (!g->path()) refuse(at, "names no path resource");
      ir::Hash h;
      for (std::size_t i = 0; i < 32; ++i) h.bytes[i] = g->path()->bytes()->Get(i);
      std::optional<std::span<const std::uint8_t>> bytes = resource(h);
      if (!bytes) refuse(at, "its path resource " + h.hex() + " is not available");
      flatbuffers::Verifier verifier(bytes->data(), bytes->size());
      if (!verifier.VerifyBuffer<S::PathData>(nullptr)) refuse(at, "its PathData resource does not verify");
      const S::PathData* pd = flatbuffers::GetRoot<S::PathData>(bytes->data());
      if (pd->verbs()) verbs.assign(pd->verbs()->begin(), pd->verbs()->end());
      if (pd->points()) local.assign(pd->points()->begin(), pd->points()->end());
      if (local.size() % 2) refuse(at, "its PathData has an odd number of coordinates");
      if (pd->widths()) widths.assign(pd->widths()->begin(), pd->widths()->end());
      ++st.resource_paths;
    } else if (const S::InlinePath* g = d->geometry_as_InlinePath()) {
      if (g->verbs()) verbs.assign(g->verbs()->begin(), g->verbs()->end());
      if (g->points())
        for (const S::Vec2f* p : *g->points()) local.insert(local.end(), {double(p->x()), double(p->y())});
      if (g->widths()) widths.assign(g->widths()->begin(), g->widths()->end());
      ++st.inline_paths;
    } else {
      refuse(at, "no geometry");
    }
    check_verbs(verbs, local.size() / 2, at);

    // Pixels from path-local units: the view's map (s, -s, centre) after the draw's transform.
    const auto& m = *d->transform()->m();
    const Affine to_px{s * m.Get(0), -s * m.Get(1), s * m.Get(2), -s * m.Get(3), s * m.Get(4) + opt.width * 0.5,
                       -s * m.Get(5) + opt.height * 0.5};
    px.clear();
    for (std::size_t i = 0; i + 1 < local.size(); i += 2) {
      auto [x, y] = to_px.apply(local[i], local[i + 1]);
      check_range(x, at);  // before float narrows a point just past the limit onto it
      check_range(y, at);
      px.insert(px.end(), {float(x), float(y)});
    }

    List::Node node{};
    node.paint = std::uint32_t(list.paints.size());
    list.paints.push_back(solid(c, at + ".paint"));
    node.opacity = float(double(c.w()) * double(d->opacity()));
    if (const S::Stroke* sk = d->stroke()) {
      curve::StrokeStyle style;
      style.width = float(double(sk->width()) * s);
      style.cap = cap(sk->cap(), at);
      style.join = join(sk->join(), at);
      style.miter_limit = sk->miter_limit();
      style.widths = widths;
      std::vector<curve::Verb> cv(verbs.size());
      std::transform(verbs.begin(), verbs.end(), cv.begin(), [](std::uint8_t v) { return curve::Verb(v); });
      std::vector<curve::Point> cp(px.size() / 2), lp(px.size() / 2);
      for (std::size_t i = 0; i < cp.size(); ++i) cp[i] = {px[2 * i], px[2 * i + 1]};
      // The renderer's own decision of which subpaths join (curve::stroke_draw), on the points as
      // it reads them: float32 in path-local units, placed by the draw's transform.
      for (std::size_t i = 0; i < lp.size(); ++i) lp[i] = {float(local[2 * i]), float(local[2 * i + 1])};
      curve::Path outline;
      try {
        outline = curve::stroke_draw(curve::Path::from(cv, lp), curve::scene_map(*d), curve::Path::from(cv, cp), style,
                                     float(opt.stroke_tolerance_px));
      } catch (const std::invalid_argument& e) {
        refuse(at, std::string("stroke: ") + e.what());
      } catch (const std::length_error& e) {
        refuse(at, std::string("stroke: ") + e.what());
      }
      std::vector<std::uint8_t> ov_verbs(outline.verbs().size());
      std::transform(outline.verbs().begin(), outline.verbs().end(), ov_verbs.begin(),
                     [](curve::Verb v) { return std::uint8_t(v); });
      std::vector<float> ov_xy;
      ov_xy.reserve(outline.points().size() * 2);
      for (curve::Point p : outline.points()) ov_xy.insert(ov_xy.end(), {p.x, p.y});
      check_range(ov_xy, at + ".stroke");
      node.path = list.path(ov_verbs, ov_xy);
      node.rule = 0;  // the outline's own rule
      node.flags = 1;
      node.stroke_width = style.width;
      ++st.strokes;
    } else {
      if (d->fill_rule() != S::FillRule::NonZero && d->fill_rule() != S::FillRule::EvenOdd)
        refuse(at, "unknown fill rule");
      node.path = list.path(verbs, px);
      node.rule = d->fill_rule() == S::FillRule::EvenOdd ? 1 : 0;
      ++st.fills;
    }
    list.nodes.push_back(node);
  }
  st.verbs = list.verbs.size();
  st.points = list.points.size() / 2;
  if (stats) *stats = st;
  return serialize(list, float(opt.width), float(opt.height), bg);
}

}  // namespace palladion::daemon::lint
