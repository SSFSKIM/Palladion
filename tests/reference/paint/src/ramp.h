// The colours between stops, and what maps after one another make.
#pragma once
#include <array>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::mix {

inline double held(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/// `m` after `n`, in SVG's order.
inline std::array<double, 6> after(const std::array<double, 6>& m, const std::array<double, 6>& n) {
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3], m[1] * n[2] + m[3] * n[3],
          m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}
inline P2 on(const std::array<double, 6>& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }

class Ramp {
 public:
  Ramp(const std::vector<Paint::Stop>& stops, Paint::Space space, bool premultiplied);
  struct Color {
    std::array<double, 3> v{};  // encoded, straight
    double alpha = 0;
  };
  /// Past the first and the last stop their colours go on.
  Color at(double t) const;

 private:
  std::vector<double> places_;
  std::vector<std::array<double, 4>> mixed_;  // the stops' colours in the space they mix in
  Paint::Space space_;
  bool premultiplied_;
};

}  // namespace palladion::reference::mix
