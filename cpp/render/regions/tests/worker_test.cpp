#include <gtest/gtest.h>

#include <stdexcept>
#include <thread>

#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::regions {
namespace {

void expect_lease(tier0::StripBuilder* strips, view3d::ShapeCache* shapes) {
  WorkerLease lease;
  EXPECT_EQ(lease.strips(), strips);
  EXPECT_EQ(lease.shapes(), shapes);
  EXPECT_EQ(lease.paths(), nullptr);
}

TEST(WorkerLease, NeighbourOrRetryUsesOnlyTheExecutingWorkersBuilders) {
  tier0::ThreadPool pool(1);
  tier0::StripBuilder strips(pool);
  view3d::ShapeCache shapes;
  expect_lease(nullptr, nullptr);
  // An opaque identity, never dereferenced: this reader does not link overlay2d.
  auto* paths = reinterpret_cast<overlay2d::PathCache*>(&strips);
  {
    WorkerScope invocation(&strips, &shapes, paths);
    WorkerLease original;
    EXPECT_EQ(original.strips(), &strips);
    EXPECT_EQ(original.shapes(), &shapes);
    EXPECT_EQ(original.paths(), paths);
    std::jthread retry([&] {
      expect_lease(nullptr, nullptr);
      tier0::ThreadPool other_pool(1);
      tier0::StripBuilder other(other_pool);
      WorkerScope local(&other, nullptr);
      expect_lease(&other, nullptr);
    });
    retry.join();
    EXPECT_EQ(original.strips(), &strips);
    expect_lease(nullptr, nullptr);
  }
  expect_lease(nullptr, nullptr);
}

TEST(WorkerLease, ReentryCannotReuseActiveScratchAndFailureReturnsIt) {
  tier0::ThreadPool pool(1);
  tier0::StripBuilder strips(pool);
  WorkerScope invocation(&strips, nullptr);
  auto prepare = [&] {
    WorkerLease lease;
    EXPECT_EQ(lease.strips(), &strips);
    expect_lease(nullptr, nullptr);
    WorkerScope nested(&strips, nullptr);
    expect_lease(nullptr, nullptr);
    throw std::runtime_error("preparation failed");
  };
  EXPECT_THROW(prepare(), std::runtime_error);
  expect_lease(&strips, nullptr);
  {
    WorkerScope without(nullptr, nullptr);
    expect_lease(nullptr, nullptr);
  }
  expect_lease(&strips, nullptr);
}

}  // namespace
}  // namespace palladion::render::regions
