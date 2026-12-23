// The first frame of a package that is not built yet, such as rust/palladion_vector's of an SVG file.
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

namespace palladion::render::coverage2d::testing {

struct WireFrame {
  std::shared_ptr<const scene::OpenedScene> scene;
  std::shared_ptr<const scene::FrameDescription> frame;
  CpuResources resources() const {
    return [scene = scene](const ir::Hash& h) { return scene->evaluator().resource(h).value(); };
  }
  int width(int height) const { return std::max(1, int(std::lround(double(height) * frame->view->frame_size[0] / frame->view->frame_size[1]))); }
};
inline WireFrame read_wire(const std::string& file) {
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
  out.frame = must(scene::Worker(out.scene).describe(0, {1}, d));
  return out;
}

// The frame with its draws' gradients or pictures as plain colours, as opaque or not as they were: what those paints cost
// is the difference.
inline std::shared_ptr<const scene::FrameDescription> plainer(const scene::FrameDescription& frame, bool gradients, bool pictures) {
  auto out = std::make_shared<scene::FrameDescription>(frame);
  for (auto& step : out->overlay) {
    struct Own {
      std::vector<scene::Draw2> draws;
      std::vector<const scene::Draw2*> list;
    };
    const auto own = std::make_shared<Own>();
    for (const auto* d : step->draws) own->draws.push_back(*d);
    size_t changed = 0;
    for (auto& d : own->draws) {
      if (d.gradient && gradients) {
        const bool opaque = std::ranges::all_of(d.gradient->stops->stops, [](const auto& s) { return s.color[3] == 1; });
        d.color = {.4f, .5f, .6f, opaque ? d.color[3] : .5f * d.color[3]};
        d.gradient = nullptr;
      } else if (d.picture && pictures) {
        d.color = {.4f, .5f, .6f, .5f * d.color[3]};
        d.picture = nullptr;
      } else continue;
      d.paint = scene::PaintKind::Solid;
      ++changed;
    }
    for (const auto& d : own->draws) own->list.push_back(&d);
    auto made = std::make_shared<scene::OverlayStep>(*step);
    made->draws = own->list;
    made->blocks = {own, step};
    for (auto* h : {&made->list, &made->hash}) h->bytes[0] ^= uint8_t(1 + gradients + 2 * pictures);
    std::fprintf(stderr, "%zu of %zu draws made plain\n", changed, own->draws.size());
    step = made;
  }
  std::vector<scene::Hash> steps;
  for (const auto& o : out->overlay) steps.push_back(o->hash);
  out->digest = scene::sections_digest(out->view->hash, out->scene3->hash, steps);
  return out;
}

}  // namespace palladion::render::coverage2d::testing
