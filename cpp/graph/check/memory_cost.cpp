// graph-cost's memory arms (memory_arms.h; GraphCostMemory.*, PALLADION_GRAPH_COST=1, without validation, the job
// graph-cost's last launch): each line's forms timed alternately, kRounds each, every figure the median per pass (or
// per dispatch) between the graph's two timestamps, with the bytes read and written and the rate they imply.
// Indicative, like the rest of the job: no pass or fail on a time. Each form's outputs are read back after the second
// timestamp; a line whose forms wrote different bytes, or a form whose rounds did, fails (graph-check's
// GraphCheck.MemoryArmsWriteTheSameBytes holds the same graphs equal under validation first).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "memory_arms.h"
#include "palladion/gpu/testkit.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;

// A device per line: each line's forms start from a fresh device, none holding what an earlier line's frames returned
// (the Metal backend keeps up to 2 GB of it for reuse, and releases heaps beyond that).
void time_lines(const std::string& arm) {
  for (const memory::Line& l : memory::lines_of(arm)) {
    PLD_GPU_OPEN(d, testkit::options());
    ASSERT_TRUE(testkit::unvalidated(*d));
    if (!d->facts().timestamps) GTEST_SKIP() << "the device reports no timestamps";
    {
      const memory::Kernels k = memory::kernels(*d);
      ASSERT_EQ(k.error, "");
      std::vector<std::vector<double>> t(l.forms.size());
      std::vector<std::uint64_t> digests(l.forms.size(), 0);
      for (std::uint32_t round = 0; round < memory::kRounds; ++round)
        for (std::size_t i = 0; i < l.forms.size(); ++i) {
          const memory::Ran r = memory::run(*d, k, l.forms[i]);
          ASSERT_EQ(r.error, "");
          EXPECT_GT(r.ns, 0) << l.forms[i].arm << " " << l.forms[i].form << ": no timestamps";
          t[i].push_back(r.ns);
          if (round == 0) digests[i] = r.digest;
          EXPECT_EQ(r.digest, digests[i]) << l.forms[i].arm << " " << l.forms[i].form << ": a round wrote other bytes";
        }
      std::vector<double> ns;
      for (auto& v : t) {
        std::sort(v.begin(), v.end());
        ns.push_back(v[v.size() / 2]);
      }
      for (std::size_t i = 1; i < digests.size(); ++i)
        EXPECT_EQ(digests[i], digests[0]) << l.arm << ": " << l.forms[i].form << " wrote other bytes than "
                                          << l.forms[0].form;
      std::printf("graph-cost %s memory, %s; %s; median of %u rounds\n", testkit::executor().c_str(),
                  memory::line_text(l, ns, digests).c_str(), testkit::validationTag(*d).c_str(), memory::kRounds);
      std::fflush(stdout);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
  }
}

class GraphCostMemory : public ::testing::Test {
 protected:
  void SetUp() override {
    const char* v = std::getenv("PALLADION_GRAPH_COST");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  }
};

TEST_F(GraphCostMemory, FirstTouch) { time_lines("first touch"); }
TEST_F(GraphCostMemory, Chain) { time_lines("chain"); }
TEST_F(GraphCostMemory, Bands) { time_lines("bands"); }

}  // namespace
}  // namespace palladion::graph::check
