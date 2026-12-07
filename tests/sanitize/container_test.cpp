// See CMakeLists.txt. GoogleTest's registration grows a std::vector<int>; so do
// these tests, through the same instantiations, which the linker may then share
// with GoogleTest. With an uninstrumented GoogleTest, libc++'s container marks
// disagree and ASan reports a heap-buffer-overflow before any test runs.
#include <gtest/gtest.h>

#include <vector>

namespace {

std::vector<int> grown(int n) {
  std::vector<int> v;
  for (int i = 0; i < n; ++i) v.emplace_back(i);
  v.push_back(n);
  v.insert(v.begin(), -1);
  return v;
}

#define PLD_GROW_TEST(N) \
  TEST(GrowsVectorsBesideGoogleTest, Grows##N) { EXPECT_EQ(grown(N).size(), static_cast<size_t>(N) + 2); }
PLD_GROW_TEST(1) PLD_GROW_TEST(2) PLD_GROW_TEST(3) PLD_GROW_TEST(5) PLD_GROW_TEST(8)
PLD_GROW_TEST(13) PLD_GROW_TEST(21) PLD_GROW_TEST(34) PLD_GROW_TEST(55) PLD_GROW_TEST(89)

TEST(ContainerOverflow, ReadingPastSizeIsReported) {
#if defined(_LIBCPP_VERSION) || defined(_GLIBCXX_SANITIZE_VECTOR)
  std::vector<int> v;
  v.reserve(8);
  v.push_back(1);
  const int* p = v.data();
  EXPECT_DEATH({ volatile int x = p[3]; (void)x; }, "container-overflow");
#else
  GTEST_SKIP() << "this standard library does not mark vector capacity for ASan";
#endif
}

}  // namespace
