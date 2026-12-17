#pragma once
#include "consumer.h"

namespace palladion::direct_rows {
// Only the experimental colour comparator may match a replacement
// entity. Keep the ordinary ConsumerBook as a distinct type and domain.
struct ColourOnly : Consumer {
  using Consumer::Consumer;
  ir::Hash block(unsigned start, unsigned stride, Charges& c) const {
    return records<false>(start,stride,c);
  }
};

// Advisory only: the opening frame can select exactly one earlier part
// to test. It never licenses reuse or backtracking.
struct OpeningHint {
  unsigned back=0, comparisons=0, dominated=0;
  uint64_t inspected=0, encoded_bytes=0;
  std::vector<ir::Hash> signature;

  template<class Reader>
  void choose(const Reader& reader, unsigned part, const std::vector<std::vector<ir::Hash>>& ring) {
    const unsigned depth=ring.size();
    require(depth>0 && depth<=4,"hint depth");
    Charges probe;
    if (reader.valid()) {
      for (unsigned j=0;j<std::min(reader.size(),16u);++j)
        signature.push_back(reader.block(j,1,probe));
    }
    inspected=reader.inspected;
    encoded_bytes=reader.bytes;
    unsigned best=0;
    for (unsigned d=1;d<=std::min(part,depth);++d) {
      const auto& old=ring[(part-d)%depth];
      unsigned score=0;
      for (size_t j=0;j<std::min(signature.size(),old.size());++j) {
        ++comparisons;
        score+=old[j]==signature[j];
      }
      // A prefix can only tie or lose to the newer hint from now on.
      // This does not prevent it from supplying the current part.
      if (score==old.size()) dominated|=1u<<(d-1);
      if (d==1 || score>best) {
        back=d;
        best=score;
      }
    }
  }
};
}  // namespace palladion::direct_rows
