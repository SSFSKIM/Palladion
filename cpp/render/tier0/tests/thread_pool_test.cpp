#include <gtest/gtest.h>

#include <atomic>
#include <stdexcept>

#include "palladion/render/tier0/thread_pool.h"

using palladion::render::tier0::ThreadPool;

TEST(ThreadPool, AJobsExceptionReachesTheCallerAndThePoolStaysUsable) {
  ThreadPool pool(4);
  for (int round = 0; round < 20; ++round) {
    std::atomic<int> ran{0};
    EXPECT_THROW(pool.parallel_for(1000,
                                   [&](int i, int) {
                                     ran.fetch_add(1);
                                     if (i == 37 + round) throw std::runtime_error("job failed");
                                   }),
                 std::runtime_error);
    EXPECT_LE(ran.load(), 1000);
    std::atomic<long> sum{0};
    pool.parallel_for(1000, [&](int i, int) { sum.fetch_add(i); });
    EXPECT_EQ(sum.load(), 999 * 1000 / 2);
  }
}
