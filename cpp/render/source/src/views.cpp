#include "views.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <flatbuffers/flatbuffers.h>

#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/eval/resources.h"

namespace palladion::render::source {
namespace {

using Affine = scene::Affine2d;
// A place this near a whole pixel is on it, so that a view which fills the frame is its scene's own picture.
constexpr double kNear = 1. / 512;
double snapped(double v) { return std::fabs(v - std::round(v)) < kNear ? std::round(v) : v; }

// Where one draw shows a view: by step, from the view's units (y down from its first corner) to the frame's pixels.
struct Seen {
  const scene::ViewUse* use = nullptr;
  std::map<std::size_t, Affine> at;
  double wide = -1;  // Drawing::wide
  bool wraps = false;  // it goes on past its sides, as its spread says
};

}  // namespace

std::shared_ptr<const scene::FrameDescription> part_of(const scene::FrameDescription& frame, const scene::Vec2& middle, const scene::Vec2& size) {
  const scene::View& own = *frame.view;
  if (middle == own.middle && size == own.frame_size) return std::make_shared<const scene::FrameDescription>(frame);
  auto view = std::make_shared<scene::View>(own);
  view->frame_size = size, view->middle = middle;
  const double by = double(size[1]) / own.frame_size[1];
  for (scene::CameraStep& c : view->steps) {
    c.vertical_fov = float(2 * std::atan(std::tan(double(c.vertical_fov) / 2) * by));
    c.ortho_height = float(c.ortho_height * by);
    // What lies aside of a picture's middle is seen in the middle of the part as through a lens moved by that much.
    for (std::size_t k = 0; k < 2; ++k) c.shift[k] = float(double(c.shift[k]) / by - (double(middle[k]) - own.middle[k]) / size[1]) + 0.f;
  }
  view->hash = scene::view_hash(*view);
  auto out = std::make_shared<scene::FrameDescription>(frame);
  out->view = std::move(view);
  scene::seal(*out);
  return out;
}

MeshSpreads::Spread MeshSpreads::of(const ir::Hash& mesh, int uv_set, const regions::ResourceFn& resources) {
  const std::pair key{mesh, uv_set};
  {
    const std::lock_guard l(mutex_);
    if (const auto it = kept_.find(key); it != kept_.end()) return it->second;
  }
  Spread out;
  const auto bytes = resources(mesh);
  const schema::MeshData* m = bytes.empty() ? nullptr : flatbuffers::GetRoot<schema::MeshData>(bytes.data());  // the package's, checked as it was opened
  const auto* uvs = !m ? nullptr : uv_set ? m->uvs2() : m->uvs();
  if (m && m->positions() && m->indices() && m->positions()->size()) {
    const auto& p = *m->positions();
    const auto& indices = *m->indices();
    out.lo = out.hi = {p[0], p[1], p[2]};
    for (std::uint32_t i = 0; i < p.size(); ++i) out.lo[i % 3] = std::min(out.lo[i % 3], p[i]), out.hi[i % 3] = std::max(out.hi[i % 3], p[i]);
    double all = 0;
    for (std::uint32_t i = 0; uvs && uvs->size() && i + 2 < indices.size(); i += 3) {
      std::array<std::array<double, 3>, 2> side;
      std::array<std::array<double, 2>, 2> over;
      for (std::uint32_t k = 0; k < 2; ++k) {
        for (std::uint32_t a = 0; a < 3; ++a) side[k][a] = p[3 * indices[i + 1 + k] + a] - p[3 * indices[i] + a];
        for (std::uint32_t a = 0; a < 2; ++a) over[k][a] = (*uvs)[2 * indices[i + 1 + k] + a] - (*uvs)[2 * indices[i] + a];
      }
      const double det = over[0][0] * over[1][1] - over[1][0] * over[0][1];
      if (!(std::fabs(det) > 0)) continue;
      const std::array<double, 3> n{side[0][1] * side[1][2] - side[0][2] * side[1][1], side[0][2] * side[1][0] - side[0][0] * side[1][2], side[0][0] * side[1][1] - side[0][1] * side[1][0]};
      const double area = std::hypot(n[0], n[1], n[2]);
      const auto along = [&](double a, double b) { return std::hypot(side[0][0] * a + side[1][0] * b, side[0][1] * a + side[1][1] * b, side[0][2] * a + side[1][2] * b) / std::fabs(det); };
      out.u += area * along(over[1][1], -over[0][1]), out.v += area * along(-over[1][0], over[0][0]), all += area;
    }
    if (all > 0) out.u /= all, out.v /= all;
  }
  const std::lock_guard l(mutex_);
  if (kept_.size() >= 4096) kept_.clear();
  return kept_.insert_or_assign(key, out).first->second;
}

namespace {
/// Pixels that the unit of a view's own space takes on the frame where a draw shows it nearest, about; 0 where nobody can say.
double seen_at(const scene::FrameDescription& d, const scene::Draw3& draw, const scene::SurfaceMap& m, std::uint32_t height, const OnSurfaces& on) {
  if (draw.copied) return 0;  // a table's rows say where
  MeshSpreads::Spread s;
  if (draw.kind == scene::Draw3::Kind::Mesh) {
    s = on.meshes.of(draw.mesh, m.uv_set, on.resources);
  } else if (draw.kind == scene::Draw3::Kind::Kernel) {
    const auto box = on.about ? on.about(draw.kernel, 0) : std::nullopt;
    if (!box) return 0;
    for (std::size_t a = 0; a < 3; ++a) s.lo[a] = (*box)[a], s.hi[a] = (*box)[3 + a];
    s.u = s.v = std::hypot(s.hi[0] - s.lo[0], s.hi[1] - s.lo[1], s.hi[2] - s.lo[2]) / 1.5;  // which it made larger by half
  }
  const auto& a = m.to_image;  // from u and v; and so back
  const double det = double(a[0]) * a[3] - double(a[1]) * a[2];
  const double wide = std::hypot(s.u * a[3], s.v * a[1]) / std::fabs(det), tall = std::hypot(s.u * a[2], s.v * a[0]) / std::fabs(det);
  if (!(s.u > 0 && s.v > 0) || !std::isfinite(wide) || !std::isfinite(tall) || draw.model.empty()) return 0;
  const scene::CameraStep& c = d.view->steps[d.view->steps.size() / 2];
  const scene::Mat4 to_world = scene::seen_from(draw.model[draw.model.size() / 2], d.scene3->origin);
  const auto& v = c.view_from_world;
  double nearest = INFINITY, large = 0;
  for (std::size_t k = 0; k < 8; ++k) {
    std::array<double, 3> p{k & 1 ? s.hi[0] : s.lo[0], k & 2 ? s.hi[1] : s.lo[1], k & 4 ? s.hi[2] : s.lo[2]}, w{};
    for (std::size_t r = 0; r < 3; ++r) w[r] = to_world[r] * p[0] + to_world[4 + r] * p[1] + to_world[8 + r] * p[2] + to_world[12 + r];
    nearest = std::min(nearest, -(v[2] * w[0] + v[6] * w[1] + v[10] * w[2] + v[14]));
  }
  for (std::size_t k = 0; k < 3; ++k) large = std::max(large, std::hypot(double(to_world[4 * k]), double(to_world[4 * k + 1]), double(to_world[4 * k + 2])));
  const double a_metre = height / (c.projection == schema::Projection::Orthographic ? double(c.ortho_height) : 2 * std::tan(double(c.vertical_fov) / 2) * std::max({nearest, double(c.near), 1e-6}));
  const double out = large * a_metre * std::max(wide / m.view->size[0], tall / m.view->size[1]);
  return std::isfinite(out) ? out : 0;
}

/// Puts the maps of the views that surfaces and shaders show among what is shown.
void place_maps(PlacedViews& out, std::uint32_t width, std::uint32_t height, const OnSurfaces& on) {
  const scene::FrameDescription& d = *out.frame;
  struct Of {
    std::shared_ptr<const scene::ViewUse> view;
    double most = 0;         // seen_at
    bool as[2] = {};         // as colours; as numbers
    bool unknown = false;
  };
  std::map<ir::Hash, Of> all;
  if (d.scene3)
    for (const auto& placed : d.scene3->runs)
      for (std::size_t i = 0; placed.run->images && i < placed.run->draws.size(); ++i)
        for (const scene::Draw3& draw = placed.run->draws[i]; const scene::SurfaceMap& m : draw.maps) {
          if (!m.view) continue;
          Of& o = all[m.image];
          o.view = m.view, o.as[scene::says_numbers(m.kind)] = true;
          const double at = seen_at(d, draw, m, height, on);
          o.most = std::max(o.most, at), o.unknown = o.unknown || !(at > 0);
        }
  // How large a shader shows it nobody knows, so it is as large as the frame.
  scene::each_texture(d, [&](const scene::ShaderCall::Texture& t) {
    if (!t.view) return;
    Of& o = all[t.image];
    o.view = t.view, o.as[t.numbers] = o.unknown = true;
  });
  if (all.empty()) return;
  auto frame = std::make_shared<scene::FrameDescription>(d);
  for (const auto& [image, o] : all) {
    const double w = o.view->size[0], h = o.view->size[1];
    const double whole = std::max(height / h, width / w);  // as large as the frame
    const double most = o.unknown ? std::max(o.most, whole) : o.most;
    // At most twice the frame's longer side, and what a texture may have: both sides by one factor, so that it keeps its proportions.
    const double by = std::min(whole * std::exp2(std::clamp(std::ceil(2 * std::log2(most / whole) - 1e-3) / 2, -8., 1.)), std::min(16384., 2. * std::max(width, height)) / std::max(w, h));
    const auto side = [](double v) { return std::uint32_t(std::clamp(std::round(v), 4., 16384.)); };
    const std::uint32_t across = side(by * w), down = side(by * h);
    for (const bool numbers : {false, true})
      if (o.as[numbers]) frame->maps.push_back({image, numbers, across, down, o.view}), out.maps.push_back(std::uint32_t(out.shown.size()));
    out.shown.push_back({o.view->frame, across, down});
  }
  out.frame = std::move(frame);
}

/// How near the camera's eye comes to a card's sheet, at a step: in front of it or behind.
double distance_to(const scene::Mat4& view, const scene::Mat4& plane, const std::array<double, 4>& box) {
  using D3 = std::array<double, 3>;
  const auto seen = [&](double x, double y, double w) {
    D3 p{}, out{};
    for (std::size_t r = 0; r < 3; ++r) p[r] = plane[r] * x + plane[4 + r] * y + plane[12 + r] * w;
    for (std::size_t r = 0; r < 3; ++r) out[r] = view[r] * p[0] + view[4 + r] * p[1] + view[8 + r] * p[2] + view[12 + r] * w;
    return out;
  };
  const D3 o = seen(box[0], box[1], 1), a = seen(box[2] - box[0], 0, 0), b = seen(0, box[3] - box[1], 0);
  const auto dot = [](const D3& p, const D3& q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
  const double aa = dot(a, a), ab = dot(a, b), bb = dot(b, b), oa = dot(o, a), ob = dot(o, b), det = aa * bb - ab * ab;
  const auto at = [&](double s, double t) { return std::sqrt(std::max(0., dot(o, o) + 2 * (s * oa + t * ob + s * t * ab) + s * s * aa + t * t * bb)); };
  const auto held = [](double v) { return v > 0 ? std::min(v, 1.) : 0.; };  // which also takes 0 / 0
  double least = INFINITY;
  for (const double e : {0., 1.}) least = std::min({least, at(e, held(-(ob + e * ab) / bb)), at(held(-(oa + e * ab) / aa), e)});
  if (const double s = (ab * ob - bb * oa) / det, t = (ab * oa - aa * ob) / det; s > 0 && s < 1 && t > 0 && t < 1) least = std::min(least, at(s, t));
  return least;
}

/// Puts an unseen sheet with the map of its drawing in the place of every card that throws a shadow, where a lamp's light can be missed.
void place_covers(PlacedViews& out, std::uint32_t width, std::uint32_t height, const OnSurfaces& on) {
  const std::shared_ptr<const scene::FrameDescription> own = out.frame;
  if (!on.box || !own->scene3) return;
  const scene::Scene3& s = *own->scene3;
  const auto lit = [](const scene::Card& c) { return c.domain == schema::RadiometricDomain::SceneReferred; };
  if (std::ranges::none_of(s.lamps, &scene::Lamp::casts_shadows) || (std::ranges::none_of(s.runs, [](const auto& p) { return p.run->lit; }) && std::ranges::none_of(s.cards, lit))) return;
  const scene::CameraStep& eye = own->view->steps[own->view->steps.size() / 2];
  constexpr std::uint32_t kMargin = 2, kMost = 16384;  // clear pixels round the drawing; and of a texture
  std::uint64_t casting = 0;
  for (std::size_t l = 0; l < std::min(s.lamps.size(), ir::kMostLampBits); ++l) casting |= std::uint64_t(s.lamps[l].casts_shadows) << l;
  scene::BlockArray<scene::Draw3> sheets;
  std::vector<std::uint32_t> of;  // the card of each
  auto frame = std::make_shared<scene::FrameDescription>(*own);
  for (std::uint32_t k = 0; k < s.cards.size(); ++k) {
    const scene::Card& card = s.cards[k];
    if (!card.casts_shadows || card.layer || card.content->draws.empty() || card.plane.empty()) continue;
    if (!s.lamps_of.empty() && !(s.lamps_at(s.draw_count + k).casts & casting)) continue;
    const auto box = on.box({card.content->draws, card.content->groups, card.content->hash});
    if (!box) continue;
    const double w = (*box)[2] - (*box)[0], h = (*box)[3] - (*box)[1], longer = std::max(w, h);
    const scene::Mat4& there = card.plane[card.plane.size() / 2];
    const auto length = [&](std::size_t column) { return std::hypot(double(there[column]), double(there[column + 1]), double(there[column + 2])); };
    const double metres = std::max(length(0), length(4));
    if (!(longer > 0) || !(metres > 0) || !std::isfinite(longer * metres)) continue;
    // Twice the pixels that a unit of it is seen at, in steps of a square root of two: however it is turned, and as if the camera looked its
    // way, as its shadow is seen where it is not.
    const double a_metre = height / (eye.projection == schema::Projection::Orthographic ? double(eye.ortho_height)
                                                                                      : 2 * std::tan(double(eye.vertical_fov) / 2) * std::max({distance_to(eye.view_from_world, there, *box), double(eye.near), 1e-6}));
    double unit = std::exp2(std::ceil(2 * std::log2(2 * metres * a_metre) - 1e-3) / 2);
    unit = std::max(std::min({unit, 2. * width / w, 2. * height / h}), 512 / longer);
    unit = std::min(unit, (kMost - 2. * kMargin) / longer);
    const auto pixels = [&](double side) { return std::min(std::uint32_t(std::ceil(side * unit)) + 2 * kMargin, kMost); };  // where rounding goes past
    const std::uint32_t across = pixels(w), down = pixels(h);
    const double wide = across / unit, high = down / unit, x0 = .5 * ((*box)[0] + (*box)[2] - wide), y0 = .5 * ((*box)[1] + (*box)[3] - high);

    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {float(wide), float(high)}, view.middle = {float(x0 + .5 * wide), float(y0 + .5 * high)};
    b.view(std::move(view));
    b.overlay_step(card.content->draws, std::nullopt, std::nullopt, card.content->groups);
    b.pin(own);  // its outlines may lie in what that holds
    auto use = std::make_shared<scene::ViewUse>();
    use->frame = b.finish(), use->size = {float(wide), float(high)}, use->width = across, use->height = down;
    // One picture can be asked for at two sizes: a map is named by both.
    const ir::Hash name = scene::Encoder("palladion.source.cover.v1").hash(use->frame->digest).u32(across).u32(down).done();
    if (std::ranges::find(frame->covers, name, &scene::ViewMap::image) == frame->covers.end()) {
      frame->covers.push_back({name, false, across, down, use});
      out.covers.push_back({use->frame, across, down});
    }

    scene::Draw3& d = sheets.emplace_back();
    d.mesh = scene::unit_sheet();
    for (const scene::Mat4& m : card.plane) {
      scene::Pose& p = d.model.emplace_back();
      const double by[3] = {wide, high, std::sqrt(wide * high)};
      for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) p.turn[4 * c + r] = float(m[4 * c + r] * by[c]);
        p.at[r] = s.origin[r] + m[12 + r] + m[r] * x0 + m[4 + r] * y0;
      }
      p.turn[15] = 1;
    }
    d.pivot = {float(-x0 / wide), float(-y0 / high), 0};
    d.material.base_color = {1, 1, 1, 1};
    d.maps = {{.kind = schema::SurfaceMapKind::Color, .image = name, .to_image = {1, 0, 0, 1, 0, 0}, .alpha = true, .view = use}};
    d.translucent = d.double_sided = d.casts_shadows = d.unseen = true;
    d.domain = schema::RadiometricDomain::SceneReferred;
    d.entity = card.entity;
    of.push_back(k);
  }
  if (of.empty()) return;
  const auto run = scene::make_run3(std::move(sheets));
  auto all = std::make_shared<scene::Scene3>(s);
  const std::uint32_t first = s.draw_count;
  all->add(run);
  if (!s.lamps_of.empty()) {  // the lamps have to do with a sheet as with its card
    std::vector<std::uint16_t> rows;
    for (const std::uint32_t k : of) rows.push_back(s.lamps_of[first + k]);
    all->lamps_of.insert(all->lamps_of.begin() + first, rows.begin(), rows.end());
  }
  for (scene::Lamp& l : all->lamps)
    for (std::uint32_t n = 0; n < of.size(); ++n)
      if (std::ranges::binary_search(l.in_cards, of[n])) l.stands_in.push_back(first + n);
  all->hash = scene::scene3_hash(*all);
  frame->scene3 = std::move(all);
  if (own->around) {  // which takes none of its light away for them
    auto around = std::make_shared<scene::Around>(*own->around);
    around->still.insert(around->still.end(), of.size(), 1);
    around->hash = scene::around_hash(*around);
    frame->around = std::move(around);
  }
  scene::seal(*frame);
  out.frame = std::move(frame);
}
}  // namespace

// A drawing among which views may be shown, and by step of the shutter how it lies on the frame's pixels.
struct Drawing {
  std::shared_ptr<const scene::OverlayStep> step;
  std::uint32_t of = 0;  // 0: the overlay, whose steps are one drawing that moves; else its own
  std::vector<std::pair<std::size_t, std::optional<Affine>>> seen;  // nullopt: as the step itself says
  double wide = -1;      // px: what the lens spreads a layer in the world by; else -1
};
std::vector<Drawing> drawings_of(const scene::FrameDescription& d, float unit, std::uint32_t width, std::uint32_t height) {
  std::vector<Drawing> all;
  for (std::size_t k = 0; k < d.overlay.size(); ++k) all.push_back({d.overlay[k], 0, {{k, std::nullopt}}});
  all.push_back({d.finish ? d.finish->fixed : nullptr, 1, {{0, std::nullopt}}});  // what lies over the finish, one for the whole shutter
  const auto aside = coverage2d::aside_of(*d.view, unit);
  for (std::size_t l = 0; l < d.world.size(); ++l) {
    const scene::SeenLayer& layer = d.world[l];
    Drawing& own = all.emplace_back(Drawing{layer.content, std::uint32_t(2 + l), {}, double(layer.blur) * unit});
    for (std::size_t k = 0; k < layer.seen.size(); ++k)
      own.seen.emplace_back(k, scene::composed_affine({unit, 0, 0, -unit, .5 * width + aside[0], .5 * height + aside[1]}, layer.seen[k].transform));
  }
  return all;
}

static PlacedViews place_on_screen(std::shared_ptr<const scene::FrameDescription> frame, std::uint32_t width, std::uint32_t height) {
  PlacedViews out{std::move(frame), {}, {}, {}};
  const scene::FrameDescription& d = *out.frame;
  const float unit = float(width) / d.view->frame_size[0];
  std::vector<Drawing> drawings = drawings_of(d, unit, width, height);
  for (Drawing& g : drawings)
    if (g.step && !graph::shows_views(*g.step)) g.step = nullptr;
  if (std::ranges::none_of(drawings, [](const Drawing& g) { return g.step != nullptr; })) return out;
  // One and the same showing at every step: the nth of the drawing that shows that view.
  using Name = std::tuple<ir::Hash, std::size_t, std::uint32_t>;
  std::map<Name, Seen> all;
  const auto each = [&](const Drawing& g, const auto& f) {
    std::map<ir::Hash, std::size_t> nth;
    for (const scene::Draw2* draw : g.step->draws)
      if (draw->picture && draw->picture->view) f(*draw, Name{draw->picture->image, nth[draw->picture->image]++, g.of});
  };
  for (const Drawing& g : drawings)
    if (g.step) each(g, [&](const scene::Draw2& draw, const auto& name) {
      Seen& s = all[name];
      s.use = draw.picture->view.get(), s.wide = g.wide;
      s.wraps = draw.picture->wrap_u != schema::Spread::Pad || draw.picture->wrap_v != schema::Spread::Pad;
      for (const auto& [k, map] : g.seen) {
        const Affine to = map ? scene::composed_affine(*map, {draw.transform[0], draw.transform[1], draw.transform[2], draw.transform[3], draw.transform[4], draw.transform[5]})
                              : coverage2d::to_pixels(draw, g.step->header, unit, int(width), int(height), coverage2d::aside_of(*d.view, unit));
        s.at[k] = scene::composed_affine(to, draw.picture->place);
      }
    });
  std::map<Name, std::array<double, 5>> drawn;  // scale, then where the drawn part's corner lies in the view, in its pixels; its index
  for (const auto& [name, s] : all) {
    const auto middle = std::next(s.at.begin(), std::ptrdiff_t(s.at.size() / 2))->second;
    const double scale = std::sqrt(std::fabs(middle[0] * middle[3] - middle[1] * middle[2]));
    if (!(scale > 0) || !std::isfinite(scale)) continue;
    const double w = snapped(scale * s.use->size[0]), h = snapped(scale * s.use->size[1]);
    if (s.wraps) {  // it is there again past its sides, or mirrored: all of it, of whole pixels
      const double by = std::min(1., std::min(16384., 2. * std::max(width, height)) / std::max(w, h));
      const double across = std::max(1., std::round(by * w)), down = std::max(1., std::round(by * h));
      drawn[name] = {across / s.use->size[0], down / s.use->size[1], 0, 0, double(out.shown.size())};
      out.shown.push_back({s.use->frame, std::uint32_t(across), std::uint32_t(down)});
      continue;
    }
    // On the frame's grid, where it stands so.
    const double x0 = snapped(middle[4]), y0 = snapped(middle[5]);
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;  // of the frame, in the view's pixels
    double least = INFINITY;  // the area of a unit where it is seen smallest
    bool exact = true;        // at every step a pixel of it is one of the frame's
    for (const auto& [step, m] : s.at) {
      const double det = m[0] * m[3] - m[1] * m[2];
      if (!(std::fabs(det) > 0)) continue;
      least = std::min(least, std::fabs(det));
      const auto whole = [](double v) { return snapped(v) == std::round(v); };
      exact = exact && whole(m[4] - middle[4]) && whole(m[5] - middle[5]);
      for (std::size_t k = 0; k < 4; ++k) exact = exact && std::fabs(m[k] - (k % 3 ? 0 : scale)) * std::max(s.use->size[0], s.use->size[1]) < kNear;
      for (const double px : {0., double(width)})
        for (const double py : {0., double(height)}) {
          const double x = px - m[4], y = py - m[5];
          const double u = scale * (m[3] * x - m[2] * y) / det, v = scale * (m[0] * y - m[1] * x) / det;
          left = std::min(left, u), right = std::max(right, u), top = std::min(top, v), bottom = std::max(bottom, v);
        }
    }
    // Between its pixels a place is read from two more on every side (coverage2d_view.slang), so what lies there past the frame is drawn too.
    if (!exact) left -= 2, right += 2, top -= 2, bottom += 2;
    if (s.wide >= 0) {  // the lens spreads it, and between its three places it goes a little past them
      const double per = scale / std::sqrt(least), more = per * (.5 * s.wide + 3);
      const double x = more + .25 * std::max(0., right - left - per * width), y = more + .25 * std::max(0., bottom - top - per * height);
      left -= x, right += x, top -= y, bottom += y;
    }
    // Another scene's glow comes from beyond the part that is seen, and its effects go by their place in the picture: so all of it
    // is drawn, unless it is shown so large that it would be many frames' work.
    const scene::FrameDescription& shot = *s.use->frame;
    if ((!shot.effects.empty() || (shot.finish && (shot.finish->bloom > 0 || shot.finish->halation > 0))) && w * h <= 4. * width * height)
      left = top = -1, right = w + 1, bottom = h + 1;
    // Only pixels that lie in the view whole: one on its edge reads the next, or what ends where the view does would end twice there.
    const auto ends = [](double at, double size, double from, double to) {
      const double first = snapped(from) > 0 ? std::floor(snapped(at + from)) : std::ceil(snapped(at)), last = snapped(to) < size ? std::ceil(snapped(at + to)) : std::floor(snapped(at + size));
      return std::pair{first - at, std::max(first + (std::min(size, to) > std::max(0., from)), last) - at};
    };
    const auto [a, c] = ends(x0, w, left, right);
    const auto [b, e] = ends(y0, h, top, bottom);
    if (!(c > a && e > b)) continue;
    if (c - a > 16384 || e - b > 16384) throw std::invalid_argument("a view is shown at more than 16384 pixels a side");
    const double px = scale;
    const scene::Vec2 size{float((c - a) / px), float((e - b) / px)};
    const scene::Vec2 at{float((.5 * (a + c)) / px - .5 * s.use->size[0]), float(.5 * s.use->size[1] - (.5 * (b + e)) / px)};
    const bool whole = a == 0 && b == 0 && c == w && e == h;
    const scene::View& own = *s.use->frame->view;
    drawn[name] = {scale, scale, a, b, double(out.shown.size())};
    out.shown.push_back({whole ? s.use->frame : part_of(*s.use->frame, {own.middle[0] + at[0], own.middle[1] + at[1]}, size), std::uint32_t(c - a), std::uint32_t(e - b)});
  }
  auto placed = std::make_shared<scene::FrameDescription>(d);
  for (const Drawing& g : drawings) {
    if (!g.step) continue;
    struct Own {
      std::vector<const scene::Draw2*> list;
      std::vector<std::unique_ptr<scene::Draw2>> made;
      std::shared_ptr<const scene::OverlayStep> of;
    };
    auto own = std::make_shared<Own>();
    own->of = g.step, own->list.assign(g.step->draws.begin(), g.step->draws.end());
    std::map<const scene::Draw2*, const scene::Draw2*> now;
    each(g, [&](const scene::Draw2& draw, const auto& name) {
      auto view = std::make_shared<scene::ViewUse>(*draw.picture->view);
      if (const auto it = drawn.find(name); it != drawn.end()) {
        const auto [across, down, a, b, index] = it->second;
        const auto& shown = out.shown[std::size_t(index)];
        view->index = std::uint32_t(index), view->width = shown.width, view->height = shown.height;
        view->scale = {across, down}, view->corner = {a, b};
      }
      auto use = std::make_shared<scene::PictureUse>(*draw.picture);
      use->view = std::move(view);
      own->made.push_back(std::make_unique<scene::Draw2>(draw));
      own->made.back()->picture = std::move(use);
      now[&draw] = own->made.back().get();
    });
    for (const scene::Draw2*& p : own->list)
      if (const auto it = now.find(p); it != now.end()) p = it->second;
    auto step = std::make_shared<scene::OverlayStep>(*g.step);
    step->draws = own->list;
    step->blocks.push_back(std::move(own));
    if (g.of == 0) placed->overlay[g.seen[0].first] = std::move(step);
    else if (g.of > 1) placed->world[g.of - 2].content = std::move(step);
    else {
      auto finish = std::make_shared<scene::Finish>(*d.finish);
      finish->fixed = std::move(step);
      placed->finish = std::move(finish);
    }
  }
  out.frame = std::move(placed);
  return out;
}

PlacedViews place_views(std::shared_ptr<const scene::FrameDescription> frame, std::uint32_t width, std::uint32_t height, const OnSurfaces& on) {
  PlacedViews out = place_on_screen(std::move(frame), width, height);
  place_maps(out, width, height, on);
  place_covers(out, width, height, on);
  return out;
}

std::shared_ptr<const regions::FrameContext> through_shutter(const std::shared_ptr<const regions::FrameContext>& flat, const schema::PresetSettingsT& settings) {
  auto through = settings;
  through.output_width = flat->settings.output_width, through.output_height = flat->settings.output_height;
  return std::make_shared<const regions::FrameContext>(flat->description, through, flat->resources, flat->producers, regions::Footprint{}, true);
}

}  // namespace palladion::render::source
