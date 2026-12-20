// Private N1 input. Not the S1 PDL: the benchmark builds bench_builder.scene()
// with pld-ir and asks for eight instants *within* each 60 Hz frame.
#pragma once

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <utility>

#include "palladion/eval/time.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/path_bounds.h"

namespace palladion::pq {

struct MathPackage : testing::Test {
  std::shared_ptr<const scene::OpenedScene> opened, independent;
  std::unique_ptr<scene::Worker> worker;
  std::unique_ptr<scene::PathBounds> bounds;
  std::shared_ptr<const scene::FrameDescription> description;
  static constexpr std::uint32_t width = 1920, height = 1080, steps = 8;

  void SetUp() override {
    const auto* path = std::getenv("PLD_W_MATH");
    if (!path) GTEST_SKIP() << "set PLD_W_MATH to the built N1 w_math.pldn";
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open_file(path, diag);
    for (const auto& item : diag.items()) ADD_FAILURE() << item.message;
    ASSERT_TRUE(opened);
    ASSERT_FALSE(opened->package_hash().is_zero());
    ASSERT_EQ(opened->duration(), 47 * 60);
    const auto& clock = opened->evaluator().grid();
    ASSERT_EQ(clock.num(), 60 * clock.den());
    std::cout << "w_math package=" << opened->package_hash().hex() << '\n';
    bounds = std::make_unique<scene::PathBounds>(*opened);
    std::cout << "index entries=" << bounds->size() << " retained=" << bounds->storage_bytes() << '\n';
    ASSERT_EQ(bounds->size(), 2337u);
    worker = std::make_unique<scene::Worker>(opened);
  }

  void describe(std::int64_t frame) {
    const auto times = opened->evaluator().step_times(frame, steps);
    ASSERT_EQ(times.size(), steps);
    for (std::int64_t k = 0; k < steps; ++k)
      ASSERT_EQ(times[k], (frame * steps + k) * (eval::kFlicksPerSecond / (60 * steps)));
    ir::Diagnostics diag;
    description = worker->describe(frame, steps, diag);
    for (const auto& item : diag.items()) ADD_FAILURE() << item.message;
    ASSERT_TRUE(description);
    ASSERT_TRUE(description->view && description->view->steps.size() == 1);
    ASSERT_EQ(description->view->background, scene::Vec3{});
    ASSERT_TRUE(description->scene3 && description->scene3->draws.empty() && description->scene3->cards.empty());
    ASSERT_EQ(description->overlay.size(), steps);
    for (const auto& step : description->overlay) {
      ASSERT_TRUE(step && !step->header && !step->draws.empty());
      for (const auto* d : step->draws) {
        if (!d || d->stroke || d->place != scene::Place::Direct ||
            d->geometry.kind != scene::GeometryRef::Kind::Resource || d->geometry.path)
          FAIL() << "expected only directly placed resource fills";
      }
    }
  }

  // Resolve through the same full key as the frame pipeline. Keep the
  // specific package that owns the borrowed resource bytes pinned.
  static render::tier0::PathResource paths(std::shared_ptr<const scene::OpenedScene> owner) {
    return [owner = std::move(owner)](const schema::Hash256& h) {
      ir::Hash key;
      std::memcpy(key.bytes.data(), h.bytes()->data(), key.bytes.size());
      return owner->evaluator().resource(key).value();
    };
  }

  void oracle(std::int64_t frame, render::tier0::OverlayLists& lists) {
    ir::Diagnostics diag;
    if (!independent) independent = scene::OpenedScene::open_file(std::getenv("PLD_W_MATH"), diag);
    ASSERT_TRUE(independent);
    ASSERT_EQ(independent->package_hash(), opened->package_hash());
    const auto fresh = independent->evaluator().snapshot(frame, steps, diag);
    for (const auto& item : diag.items()) ADD_FAILURE() << item.message;
    ASSERT_TRUE(fresh);
    ASSERT_EQ(*fresh, scene::to_snapshot(*description)) << "production snapshot vs N1, including entity IDs";
    render::tier0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(fresh->data()), width, height,
                                 paths(independent), render::tier0::kFlattenTolerance, lists);
    ASSERT_EQ(lists.steps.size(), steps);
  }
};

}  // namespace palladion::pq
