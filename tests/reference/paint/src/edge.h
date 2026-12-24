// A fill's soft edge (picture.h SoftEdge): the share of a round kernel that lies inside an outline, in closed form over the
// chords of its curves.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "image.h"
#include "net.h"
#include "palladion/reference/picture.h"
#include "ramp.h"

namespace palladion::reference::edge {

class Reader {
 public:
  /// `near`: how far from their curves the chords may lie at level 0, in the edge's coordinates; a quarter of it at each more.
  Reader(const SoftEdge& edge, double near);
  ~Reader();
  /// What the fill is multiplied by at a point of the edge's coordinates: colour and alpha, straight.
  struct By {
    std::array<double, 3> color{1, 1, 1};
    double alpha = 0;
  };
  By at(P2 p, int level) const;
  double share(P2 p, int level) const;
  /// Whether nothing shows in a box from which `m` leads to the edge's coordinates.
  bool nothing(P2 low, P2 high, const std::array<double, 6>& m) const;
  /// As Shader::seams has it. What the points of the box are asked for next at this level, by this thread, is then quick.
  double seams(P2 low, P2 high, const std::array<double, 6>& m, int level, std::vector<std::pair<P2, P2>>& chords) const;

 private:
  struct Outline;
  const Outline& outline(int level) const;
  double radius(P2 p) const;
  bool grained() const { return edge_.image != nullptr && edge_.grain > 0; }
  double value(P2 p, int level) const;
  double directly(P2 p, int level) const;
  void make_patch(P2 centre, P2 half, int level) const;
  double moved(P2 p, int level) const;
  std::array<double, 6> to_image(P2 p) const;
  double fineness(P2 low, P2 high, const std::array<double, 6>& m, std::vector<std::pair<P2, P2>>& lines) const;

  const SoftEdge& edge_;
  double near_, widest_;
  bool by_depth_;         // the depth t is what counts, not the share alone
  std::uint64_t serial_;  // no two readers share one
  std::optional<NetReader> net_;
  std::optional<mix::Ramp> ramp_;
  std::shared_ptr<const image::Light> light_;
  std::unique_ptr<std::array<Outline, 16>> outlines_;
};

}  // namespace palladion::reference::edge
