// A scene with layers that stand before the camera in ways of their own (package.fbs Node.world), for tests that ask how
// they are described, kept and drawn.
#pragma once
#include <array>
#include <optional>

#include "corpus.h"

namespace palladion::scene::test {

/// A camera 20 units ahead of the origin's plane, whose frame is 8 units high there, so that one unit on it is one of the
/// frame; and a view group.
struct World {
  Package s;
  Spans span{s, {}};
  std::uint32_t camera = 0, view = 0;

  World() {
    camera = s.camera();
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    s.base(camera, P::Translation, constant({0, 0, 20}));
    view = s.group();
    s.pkg->composition->view_group = view;
  }
  S::NodeT& node(std::uint32_t i) { return *s.pkg->composition->nodes[i]; }

  /// The next entry of node i; it counts from the scene's start.
  S::WorldLayerT& entry(std::uint32_t i, S::Stands stands = S::Stands::World, std::optional<std::uint32_t> from = {}, bool as_seen = false) {
    auto e = std::make_unique<S::WorldLayerT>();
    e->stands = stands;
    e->as_seen = as_seen;
    e->shutter = S::LayerShutter::Blurred;
    e->laid_out_at = std::make_unique<S::TimeAnchor>(from ? start(*from) : scene_start());
    node(i).world.push_back(std::move(e));
    return *node(i).world.back();
  }
  /// A group `distance` from the camera, laid out at the scene's start.
  std::uint32_t layer(double distance, std::uint32_t parent) {
    const std::uint32_t g = s.group(parent);
    stand(g, distance);
    return g;
  }
  std::uint32_t layer(double distance) { return layer(distance, view); }
  void stand(std::uint32_t i, double distance) {
    entry(i);
    s.base(i, P::WorldChoice, constant({1}));
    s.base(i, P::Distance, constant({distance}));
  }
  /// From frame `at` on, layer i holds by entry `choice`.
  void choose(std::uint32_t i, std::int64_t at, double choice) {
    s.tween(i, P::WorldChoice, span(at, 0), constant({0}), constant({choice}));
  }
  std::uint32_t square(std::uint32_t parent, double width = 0, double size = 1) {
    const std::uint32_t n = s.path(parent, unit_square());
    styled(s, n, width);
    s.base(n, P::Scale, constant({size, size, 1}));
    return n;
  }
};

}  // namespace palladion::scene::test
