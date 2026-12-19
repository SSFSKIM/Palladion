#include <gtest/gtest.h>

#include <stdexcept>
#include <thread>

#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::regions {
namespace {

TEST(ProducerCounts, NestedAttemptAndOtherWorkerDoNotChargeTheOuterAttempt) {
  ASSERT_EQ(CounterScope::current(), nullptr);
  ProducerCounts first, retry, neighbour;
  {
    CounterScope outer(&first);
    ASSERT_EQ(CounterScope::current(), &first);
    ++CounterScope::current()->strip_builds;
    auto cancelled = [&] {
      CounterScope other(&retry);
      CounterScope::current()->overlay_stream_bytes += 128;
      ++CounterScope::current()->view_draws;
      CounterScope::current()->view_triangles += 6;
      throw std::runtime_error("discard");
    };
    EXPECT_THROW(cancelled(), std::runtime_error);
    std::jthread worker([&] {
      EXPECT_EQ(CounterScope::current(), nullptr);
      CounterScope here(&neighbour);
      ++CounterScope::current()->view_prepares;
      CounterScope::current()->view_draws += 2;
      CounterScope::current()->view_triangles += 8;
    });
    worker.join();
    EXPECT_EQ(CounterScope::current(), &first);
    ++CounterScope::current()->strip_builds;
  }
  EXPECT_EQ(CounterScope::current(), nullptr);
  EXPECT_EQ(first.strip_builds, 2u);
  EXPECT_EQ(first.overlay_stream_bytes, 0u);
  EXPECT_EQ(first.view_prepares, 0u);
  ProducerCounts total;
  total += first;
  total += retry;
  total += neighbour;
  EXPECT_EQ(total.strip_builds, 2u);
  EXPECT_EQ(total.overlay_stream_bytes, 128u);
  EXPECT_EQ(total.view_prepares, 1u);
  EXPECT_EQ(total.view_draws, 3u);
  EXPECT_EQ(total.view_triangles, 14u);
}

TEST(ProducerCounts, CompositeCountsWritesNotReservationsAndCanDisableInstrumentation) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  const auto& exec = r.implementation("engine.composite", "motion.composite")->exec;
  schema::PresetSettingsT p;
  p.output_width = p.output_height = p.shutter_steps = 1;
  p.samples_3d = 4;
  CompositeFrame frame({}, p);
  Node n;
  n.params = {Value::f32s(scene::Vec3{1,0,0})};
  const Node* nodes[]{&n};
  Sizes sizes;
  sizes.slots = {16,4};
  sizes.reserve = {256,256};
  float bg[4]{};
  U tile = 42;
  std::span<std::byte> streams[]{std::as_writable_bytes(std::span(bg)), std::as_writable_bytes(std::span(&tile,1))};
  ProducerCounts counts;
  CounterScope scope(&counts);
  exec.cpu({nodes,sizes,streams,&frame});
  EXPECT_EQ(counts.composite_stream_bytes, 20u);
  EXPECT_EQ(bg[0], 1.f);
  EXPECT_EQ(tile, 0u);
  {
    CounterScope off(nullptr);
    tile = 42;
    exec.cpu({nodes,sizes,streams,&frame});
    EXPECT_EQ(tile, 0u);
  }
  EXPECT_EQ(counts.composite_stream_bytes, 20u);
  exec.cpu({nodes,sizes,streams,&frame});
  EXPECT_EQ(counts.composite_stream_bytes, 40u);
}
}  // namespace
}  // namespace palladion::render::regions
