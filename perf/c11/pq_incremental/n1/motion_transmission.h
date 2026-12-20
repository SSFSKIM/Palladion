// Control: do not claim any transmission geometry.
#pragma once
#include "transmission.h"
#include <cstddef>

namespace pqfilm::reduction {
struct Anatomy { std::size_t draws=0,legs=0,whole=0; };
struct Census {
  void reduce(Step& s,const auto&,bool,Anatomy) {
    s.kind=Kind::Uncertain;
    s.x=s.y=s.b=s.opacity=0;
    s.scale=1;
  }
  void report(int,const std::vector<Site>& = {}) const {}
};
} // namespace pqfilm::reduction
