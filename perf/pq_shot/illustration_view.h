// Private authored CPU witness. No retained overlay plane in the
// candidate. "last" is independent evidence for cells it didn't read.
#pragma once
#include "motion_fold.h"
#include "motion_gate.h"

namespace palladion::pq::motion {
struct Backdrop {
  struct Output {
    shutter::Sample colour;
    uint32_t owner,view;
  };
  std::vector<Output> receiver;
  std::vector<shutter::Raw> last;
  int previous=0;
  void compare(const Frame&,render::tier0::ThreadPool&,const shutter::Background&,
               const Exposure*,Gate*,int position,int edge8);
};
} // namespace palladion::pq::motion
