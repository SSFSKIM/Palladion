// Private FFV1 part geometry: 1080p in 64x4 cells, six positions per key.
#pragma once
#include "plan.h"

namespace palladion::direct_rows {

class HistoryGrid {
  int nx, w, h;
  std::vector<bool> used;
 public:
  explicit HistoryGrid(unsigned slices)
      : nx(slices == 100 ? 10 : slices == 225 ? 15 : 30), w(30/nx),
        h(slices == 100 ? 27 : 18), used(nx*(270/h)) {
    require(slices == used.size(), "unsupported slice grid");
  }
  unsigned size() const { return used.size(); }
  void mark(unsigned t) {
    used.at(t/30/h*nx + t%30/w) = true;
  }
  bool hits(Box q, uint64_t& probes) const {
    for (int y=q.t/h; y*h<q.b; ++y)
      for (int x=q.l/w; x*w<q.r; ++x) {
        ++probes;
        if (used.at(y*nx+x)) return true;
      }
    return false;
  }
  struct Order {
    std::vector<unsigned> ids, screen, source;
  };
  Order order() const {
    Order out;
    for (int y=0; y<270/h; ++y) {
      const auto start=out.ids.size();
      for (int x=0; x<nx; ++x)
        if (used[y*nx+x]) out.ids.push_back(y*nx+x);
      // Producer needs increasing screen indices. Consumer needs complete
      // slices, each row-major. The sorted slice IDs fix both orders.
      out.source.resize(out.ids.size()*w*h);
      for (int r=0; r<h; ++r)
        for (auto k=start; k<out.ids.size(); ++k)
          for (int c=0; c<w; ++c) {
            out.source[(k*h+r)*w+c]=out.screen.size();
            out.screen.push_back((y*h+r)*30 + out.ids[k]%nx*w+c);
          }
    }
    return out;
  }
};
}  // namespace palladion::direct_rows
