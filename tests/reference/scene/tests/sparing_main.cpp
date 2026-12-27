// The tests' start. Under a sanitizer every case walks its way once with few points, and what it expects of figures is left to the release
// build, case by case and by name: there a sanitizer's report fails, and an exception that nobody caught.
#include <gtest/gtest.h>

#include <cstdio>

#include "frame.h"
#include "sparing.h"

namespace {

class Unjudged : public testing::EmptyTestEventListener {
 public:
  int thrown = 0;

 private:
  void OnTestStart(const testing::TestInfo&) override { figures_ = 0; }
  void OnTestPartResult(const testing::TestPartResult& r) override {
    if (!r.failed()) return;
    if (r.file_name()) ++figures_;
    else ++thrown, std::printf("%s\n", r.message());  // an exception has no line
  }
  void OnTestEnd(const testing::TestInfo& t) override {
    std::printf("%s.%s: %lld ms, %d figures not judged here\n", t.test_suite_name(), t.name(), static_cast<long long>(t.result()->elapsed_time()), figures_);
    std::fflush(stdout);
  }
  int figures_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  if (!palladion::reference::scene::kSanitized) return RUN_ALL_TESTS();
  palladion::reference::scene::sparing = 16;
  testing::TestEventListeners& all = testing::UnitTest::GetInstance()->listeners();
  delete all.Release(all.default_result_printer());
  Unjudged* unjudged = new Unjudged;  // the listeners own it
  all.Append(unjudged);
  (void)RUN_ALL_TESTS();
  return testing::UnitTest::GetInstance()->test_to_run_count() == 0 || unjudged->thrown > 0;
}
