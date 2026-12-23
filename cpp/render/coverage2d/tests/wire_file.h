// The first frame of a package that is not built yet, such as rust/palladion_vector's of an SVG file.
#pragma once
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/frame_program.h"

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

}  // namespace palladion::render::coverage2d::testing
