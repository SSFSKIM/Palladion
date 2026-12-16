#include <gtest/gtest.h>

#include <stdexcept>
#include <thread>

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

}  // namespace
}  // namespace palladion::render::regions
