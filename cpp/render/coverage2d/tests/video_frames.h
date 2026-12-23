// The frames of real videos that N5's measurements share, read from the
// packages tests/packages.py builds.
#pragma once
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

#include "palladion/eval/scene.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::coverage2d::testing {

// (i-1, i), i the median and the 90th percentile (nearest rank) of the
// frames that differ from the one before, by segments x tiles after the
// opaque cut; counted at c92665a63. illustration has only the median.
struct Pair {
  const char* scene;
  int frame;
  const char* rank;
};
inline constexpr Pair kPairs[] = {
    {"linearity_native", 1203, "median"}, {"linearity_native", 2163, "p90"},   {"recap_native", 604, "median"},
    {"recap_native", 899, "p90"},         {"projectile_native", 1474, "median"}, {"projectile_native", 2628, "p90"},
    {"illustration", 173, "median"}};

struct Video {
  std::shared_ptr<const scene::OpenedScene> opened;
  std::unique_ptr<scene::Worker> worker;

  Video(const std::string& packages, const std::string& name) {
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open_file(packages + "/" + name + ".pldn", diag);
    if (!opened) throw std::runtime_error("cannot open the package " + name);
    worker = std::make_unique<scene::Worker>(opened);
  }
  std::shared_ptr<const scene::FrameDescription> frame(int index, uint32_t steps = 1) {
    ir::Diagnostics diag;
    auto d = worker->describe(index, {steps}, diag);
    if (!d || diag.has_errors()) throw std::runtime_error("cannot describe frame " + std::to_string(index));
    return d;
  }
  // Holds the package open.
  auto resources() const {
    return [o = opened](const ir::Hash& h) -> std::span<const uint8_t> { return o->evaluator().resource(h).value(); };
  }
};

}  // namespace palladion::render::coverage2d::testing
