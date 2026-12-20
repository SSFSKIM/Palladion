// Included after the authored package harness. Only the original
// display list and full stock resolve are exposed, for one pose.
#include "beam_stock.h"

namespace pqbeam {
void stock_pair(int first,const Borrow& borrow) {
  using namespace palladion::pq::motion;
  using namespace palladion::render::tier0;
  static_assert(width==1920 && height==1080 && steps==8);
  ASSERT_TRUE(first==200 || first==535);
  const bool zoom=first==535;
  const char* path=std::getenv(zoom ? "PLD_MOTION_LINEARITY" : "PLD_MOTION_ILLUSTRATION");
  const char* hash=std::getenv(zoom ? "PLD_LINEARITY_HASH" : "PLD_MOTION_HASH");
  ASSERT_TRUE(path && *path && hash && *hash);
  AuthoredInput input(path,zoom ? Subject::Linearity : Subject::Illustration);
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer program;
  Overlay image;
  for (unsigned f=0;f<2;++f) {
    const auto& frame=input.expand(first+int(f),nullptr);
    ASSERT_FALSE(input.collapsed());
    for (unsigned j=0;j<steps;++j) {
      builder.build(frame[j],{},program);
      resolve(program,pool,image);
      borrow(f*steps+j,frame[j],image);
      if (::testing::Test::HasFatalFailure()) return;
    }
  }
}
} // namespace pqbeam
