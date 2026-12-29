// A frame of a package that is not built yet, such as rust/palladion_vector's of an SVG file: `file@frame`, or `file` for its first.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d::testing {

struct WireFrame {
  std::shared_ptr<const scene::OpenedScene> scene;
  std::shared_ptr<const scene::FrameDescription> frame;
  CpuResources resources() const {
    return [scene = scene](const ir::Hash& h) { return scene->evaluator().resource(h).value(); };
  }
  int width(int height) const { return std::max(1, int(std::lround(double(height) * frame->view->frame_size[0] / frame->view->frame_size[1]))); }
};
inline WireFrame read_wire(const std::string& named) {
  const size_t at = named.rfind('@');
  const std::string file = named.substr(0, at);
  std::ifstream in(file, std::ios::binary);
  const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
  ir::Diagnostics d;
  const auto must = [&](auto&& made) {
    if (made) return std::move(made);
    std::string all = file;
    for (const auto& x : d.items()) all += ": " + x.message;
    throw std::runtime_error(all);
  };
  WireFrame out;
  const auto built = must(ir::build_package(bytes, d));
  out.scene = must(scene::OpenedScene::open(built->file, d));
  out.frame = must(scene::Worker(out.scene).describe(at == std::string::npos ? 0 : std::stoll(named.substr(at + 1)), {1}, d));
  return out;
}

// The frame with each of its overlays' draws as `f` leaves it; `f` says whether it changed one. `what` tells such frames apart.
template <class F>
std::shared_ptr<const scene::FrameDescription> with_draws(const scene::FrameDescription& frame, uint8_t what, F&& f) {
  auto out = std::make_shared<scene::FrameDescription>(frame);
  for (auto& step : out->overlay) {
    struct Own {
      std::vector<scene::Draw2> draws;
      std::vector<const scene::Draw2*> list;
    };
    const auto own = std::make_shared<Own>();
    for (const auto* d : step->draws) own->draws.push_back(*d);
    size_t changed = 0;
    for (auto& d : own->draws) changed += f(d);
    for (const auto& d : own->draws) own->list.push_back(&d);
    auto made = std::make_shared<scene::OverlayStep>(*step);
    made->draws = own->list;
    made->blocks = {own, step};
    for (auto* h : {&made->list, &made->hash}) h->bytes[0] ^= what;
    std::fprintf(stderr, "%zu of %zu draws changed\n", changed, own->draws.size());
    step = made;
  }
  std::vector<scene::Hash> steps;
  for (const auto& o : out->overlay) steps.push_back(o->hash);
  out->digest = scene::sections_digest(out->view->hash, out->scene3->hash, steps);
  return out;
}

// The frame with its draws' gradients or pictures as plain colours, as opaque or not as they were: what those paints cost
// is the difference.
inline std::shared_ptr<const scene::FrameDescription> plainer(const scene::FrameDescription& frame, bool gradients, bool pictures) {
  return with_draws(frame, uint8_t(1 + gradients + 2 * pictures), [&](scene::Draw2& d) {
    if (d.gradient && gradients) {
      const bool opaque = std::ranges::all_of(d.gradient->stops->stops, [](const auto& s) { return s.color[3] == 1; });
      d.color = {.4f, .5f, .6f, opaque ? d.color[3] : .5f * d.color[3]};
      d.gradient = nullptr;
    } else if (d.picture && pictures) {
      d.color = {.4f, .5f, .6f, .5f * d.color[3]};
      d.picture = nullptr;
    } else return false;
    d.paint = scene::PaintKind::Solid;
    return true;
  });
}

// The frame with a limb of three capsules across the middle of each form, a third of its size before it, that shades all of its
// lights; in about a half of its places something is before one of them.
inline std::shared_ptr<const scene::FrameDescription> shaded(const scene::FrameDescription& frame) {
  return with_draws(frame, 8, [](scene::Draw2& d) {
    if (!d.form || d.form->lights.empty()) return false;
    scene::FormUse f = *d.form;
    std::array<double, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
    double top = -INFINITY;
    const auto holds = [&](double x, double y, double r, double z) {
      box = {std::min(box[0], x - r), std::min(box[1], y - r), std::max(box[2], x + r), std::max(box[3], y + r)}, top = std::max(top, z);
    };
    for (const scene::FormPiece& p : f.form->pieces) {
      if (p.shape != scene::FormPiece::Shape::Picture) {
        for (const auto& m : {p.from, p.to}) holds(m[0], m[1], m[3], m[2] + (p.shape == scene::FormPiece::Shape::Swell ? 0 : p.flat * m[3]));
        continue;
      }
      for (const double x : {0., p.width})
        for (const double y : {0., p.height}) holds(p.place[0] * x + p.place[2] * y + p.place[4], p.place[1] * x + p.place[3] * y + p.place[5], 0, p.from[2] + p.high);
    }
    const double size = std::min(box[2] - box[0], box[3] - box[1]);
    if (!(size > 0)) return false;
    std::vector<scene::FormPiece> limb;
    const auto mark = [&](int k) { return std::array{box[0] + (box[2] - box[0]) * k / 3, box[1] + (box[3] - box[1]) * (k % 2 ? .4 : .7), top + size / 3, size * (.14 - .02 * k)}; };
    for (int k = 0; k < 3; ++k) limb.push_back({.from = mark(k), .to = mark(k + 1)});
    f.casters = {{scene::make_form(0, std::move(limb))}}, f.shadow_reach = .6 * size, f.shadow_softness = .02 * size;
    for (scene::FormLight& l : f.lights) l.shadowed = 1;
    d.form = scene::make_form_use(std::move(f));
    return true;
  });
}

/// The frame with the borders of its light torn along the strokes of every form that has some.
inline std::shared_ptr<const scene::FrameDescription> torn(const scene::FrameDescription& frame) {
  return with_draws(frame, 9, [](scene::Draw2& d) {
    if (!d.form || d.form->strokes.is_zero()) return false;
    scene::FormUse f = *d.form;
    f.torn = .8;
    d.form = scene::make_form_use(std::move(f));
    return true;
  });
}

}  // namespace palladion::render::coverage2d::testing
