#include "views.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::source {
namespace {

using Affine = scene::Affine2d;
// A place this near a whole pixel is on it, so that a view which fills the frame is its scene's own picture.
constexpr double kNear = 1. / 512;
double snapped(double v) { return std::fabs(v - std::round(v)) < kNear ? std::round(v) : v; }

// Where one draw shows a view: by step, from the view's units (y down from its first corner) to pixels.
struct Seen {
  const scene::ViewUse* use = nullptr;
  std::map<std::size_t, Affine> at;
};

}  // namespace

std::shared_ptr<const scene::FrameDescription> part_of(const scene::FrameDescription& frame, const scene::Vec2& middle, const scene::Vec2& size) {
  const scene::View& own = *frame.view;
  if (middle == own.middle && size == own.frame_size) return std::make_shared<const scene::FrameDescription>(frame);
  auto view = std::make_shared<scene::View>(own);
  view->frame_size = size, view->middle = middle, view->whole = own.whole ? own.whole : frame.view;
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

PlacedViews place_views(std::shared_ptr<const scene::FrameDescription> frame, std::uint32_t width, std::uint32_t height) {
  PlacedViews out{std::move(frame), {}};
  const scene::FrameDescription& d = *out.frame;
  std::vector<std::shared_ptr<const scene::OverlayStep>> steps = d.overlay;
  const std::size_t in_frame = steps.size();
  if (d.finish && d.finish->fixed) steps.push_back(d.finish->fixed);  // what lies over the finish, one for the whole shutter
  if (std::ranges::none_of(steps, [](const auto& s) { return graph::shows_views(*s); })) return out;
  const float unit = float(width) / d.view->frame_size[0];
  // One and the same showing at every step: the nth of the step that shows that view; of what lies over the finish, another.
  using Name = std::tuple<ir::Hash, std::size_t, bool>;
  std::map<Name, Seen> all;
  const auto each = [&](std::size_t step, const auto& f) {
    std::map<ir::Hash, std::size_t> nth;
    for (const scene::Draw2* draw : steps[step]->draws)
      if (draw->picture && draw->picture->view) f(*draw, Name{draw->picture->image, nth[draw->picture->image]++, step == in_frame});
  };
  for (std::size_t k = 0; k < steps.size(); ++k)
    each(k, [&](const scene::Draw2& draw, const auto& name) {
      Seen& s = all[name];
      s.use = draw.picture->view.get();
      s.at[k] = scene::composed_affine(coverage2d::to_pixels(draw, steps[k]->header, unit, int(width), int(height), coverage2d::aside_of(*d.view, unit)), draw.picture->place);
    });
  std::map<Name, std::array<double, 4>> drawn;  // scale, then where the drawn part's corner lies in the view, in its pixels; its index
  for (const auto& [name, s] : all) {
    const auto middle = std::next(s.at.begin(), std::ptrdiff_t(s.at.size() / 2))->second;
    const double scale = std::sqrt(std::fabs(middle[0] * middle[3] - middle[1] * middle[2]));
    if (!(scale > 0) || !std::isfinite(scale)) continue;
    const double w = snapped(scale * s.use->size[0]), h = snapped(scale * s.use->size[1]);
    // On the frame's grid, where it stands so.
    const double x0 = snapped(middle[4]), y0 = snapped(middle[5]);
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;  // of the frame, in the view's pixels
    for (const auto& [step, m] : s.at) {
      const double det = m[0] * m[3] - m[1] * m[2];
      if (!(std::fabs(det) > 0)) continue;
      for (const double px : {0., double(width)})
        for (const double py : {0., double(height)}) {
          const double x = px - m[4], y = py - m[5];
          const double u = scale * (m[3] * x - m[2] * y) / det, v = scale * (m[0] * y - m[1] * x) / det;
          left = std::min(left, u), right = std::max(right, u), top = std::min(top, v), bottom = std::max(bottom, v);
        }
    }
    // Another scene's glow comes from beyond the part that is seen, and its effects go by their place in the picture: so all of it
    // is drawn, unless it is shown so large that it would be many frames' work.
    const scene::FrameDescription& shot = *s.use->frame;
    if ((!shot.effects.empty() || (shot.finish && (shot.finish->bloom > 0 || shot.finish->halation > 0))) && w * h <= 4. * width * height)
      left = top = -1, right = w + 1, bottom = h + 1;
    // Only pixels that lie in the view whole: one on its edge reads the next, or what ends where the view does would end twice there.
    const auto ends = [](double at, double size, double from, double to) {
      const double first = snapped(from) > 0 ? std::floor(at + from) : std::ceil(snapped(at)), last = snapped(to) < size ? std::ceil(at + to) : std::floor(snapped(at + size));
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
    drawn[name] = {scale, a, b, double(out.shown.size())};
    out.shown.push_back({whole ? s.use->frame : part_of(*s.use->frame, {own.middle[0] + at[0], own.middle[1] + at[1]}, size), std::uint32_t(c - a), std::uint32_t(e - b)});
  }
  auto placed = std::make_shared<scene::FrameDescription>(d);
  for (std::size_t k = 0; k < steps.size(); ++k) {
    if (!graph::shows_views(*steps[k])) continue;
    struct Own {
      std::vector<const scene::Draw2*> list;
      std::vector<std::unique_ptr<scene::Draw2>> made;
      std::shared_ptr<const scene::OverlayStep> of;
    };
    auto own = std::make_shared<Own>();
    own->of = steps[k], own->list.assign(steps[k]->draws.begin(), steps[k]->draws.end());
    std::map<const scene::Draw2*, const scene::Draw2*> now;
    each(k, [&](const scene::Draw2& draw, const auto& name) {
      auto view = std::make_shared<scene::ViewUse>(*draw.picture->view);
      if (const auto it = drawn.find(name); it != drawn.end()) {
        const auto [scale, a, b, index] = it->second;
        const auto& shown = out.shown[std::size_t(index)];
        const Affine m = all.at(name).at.at(k);
        const double det = m[0] * m[3] - m[1] * m[2];
        view->index = std::uint32_t(index);
        if (std::fabs(det) > 0) {
          view->width = shown.width, view->height = shown.height;
          std::array<double, 4> turn{scale * m[3] / det, -scale * m[1] / det, -scale * m[2] / det, scale * m[0] / det};
          for (double& t : turn) t = std::fabs(t - std::round(t)) < 1e-6 ? std::round(t) : t;
          for (std::size_t i = 0; i < 4; ++i) view->turn[i] = float(turn[i]);
          // The middle of pixel 0, to where the picture's pixels have theirs at whole numbers.
          const double x = .5 - m[4], y = .5 - m[5];
          view->from = {float(snapped(turn[0] * x + turn[2] * y - a - .5)), float(snapped(turn[1] * x + turn[3] * y - b - .5))};
        }
      }
      auto use = std::make_shared<scene::PictureUse>(*draw.picture);
      use->view = std::move(view);
      own->made.push_back(std::make_unique<scene::Draw2>(draw));
      own->made.back()->picture = std::move(use);
      now[&draw] = own->made.back().get();
    });
    for (const scene::Draw2*& p : own->list)
      if (const auto it = now.find(p); it != now.end()) p = it->second;
    auto step = std::make_shared<scene::OverlayStep>(*steps[k]);
    step->draws = own->list;
    step->blocks.push_back(std::move(own));
    if (k < in_frame) {
      placed->overlay[k] = std::move(step);
    } else {
      auto finish = std::make_shared<scene::Finish>(*d.finish);
      finish->fixed = std::move(step);
      placed->finish = std::move(finish);
    }
  }
  out.frame = std::move(placed);
  return out;
}

std::shared_ptr<const regions::FrameContext> through_shutter(const std::shared_ptr<const regions::FrameContext>& flat, const schema::PresetSettingsT& settings) {
  auto through = settings;
  through.output_width = flat->settings.output_width, through.output_height = flat->settings.output_height;
  return std::make_shared<const regions::FrameContext>(flat->description, through, flat->resources, flat->producers, regions::Footprint{}, true);
}

}  // namespace palladion::render::source
