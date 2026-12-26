// What covers what at a pixel, at one moment, where some layers lie on planes: a plane changes its place among the others
// across the screen, by the ray (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 5).
#pragma once
#include <array>
#include <optional>
#include <vector>

#include "palladion/reference/world.h"
#include "slant.h"

namespace palladion::reference {

/// The layers on planes, by drawing: all that lie in one plane at the three instants, and so throughout the shutter, are one, in the order in which they are
/// laid on one another: of all whose ground is already there, or that have none, the one painted first is next.
std::vector<std::vector<std::size_t>> drawings(const World& world);

/// What one layer or drawing does at a pixel to what is behind it, b: light + through b, channel by channel.
struct Shown {
  std::array<double, 3> light{0, 0, 0}, through{1, 1, 1};
  bool operator==(const Shown&) const = default;
};

class Order {
 public:
  /// `stances`: by layer; of one on a plane, how it stands at moment `s`, or nothing where it is seen from its edge.
  Order(const World& world, const std::vector<std::vector<std::size_t>>& drawings, const std::vector<std::optional<Stance>>& stances, double s);
  /// The light of pixel (i, j) over `behind` from what is shown there `of` each layer that is on no plane, by its index, and of
  /// each drawing, after all of the world's layers. `off` grows by what it may be off by, in
  /// codes, where it had to look at rays one by one. Right where `by_rays` says no.
  std::array<double, 3> light(int i, int j, const std::vector<Shown>& of, const std::array<double, 3>& behind, double& off) const;
  /// Whether what the drawings have at each ray's own place counts in a square of the frame, a pixel most often, beside their means there: where they change
  /// places, and where one's cover and another's light go together. `each`: asked for each place of it by itself, for which it counts too that they
  /// change places where each is the same all over. `even`: of each in `of`, whether all rays meet the same.
  /// `passed`: the layers on no plane, by `upright`, that a drawing passes among the rays: they are asked by the ray too.
  bool by_rays(P2 corner, double side, const std::vector<Shown>& of, const std::vector<Slant::Even>& even, std::vector<std::size_t>& passed, bool each = false) const;
  /// The light of one ray, which meets `of`, and each drawing at a nearness of `near`.
  std::array<double, 3> by_ray(const std::vector<Shown>& of, const std::vector<double>& near, const std::array<double, 3>& behind) const;
  /// Where, on the frame, those drawings change places with one another and with the others: on lines. `near`: a drawing, and its nearness there.
  std::vector<Row> divides(const std::vector<std::pair<std::size_t, Row>>& near) const;
  std::size_t uprights() const { return uprights_.size(); }
  std::size_t upright(std::size_t k) const { return uprights_[k].layer; }
  double nearness_of(std::size_t k) const { return uprights_[k].nearness; }

 private:
  struct Ground {                     // a drawing
    std::size_t item;                 // its place in `of`
    const Plane* plane;
    const Stance* stance;
    std::size_t painted;
    double scale;                     // of its nearness, for what counts as the same
  };
  struct Upright {
    std::size_t layer;
    double nearness;
    std::size_t painted;
    std::size_t ground;               // it stands on, by its place in `grounds_`; or kNone
  };
  static constexpr std::size_t kNone = ~std::size_t(0);
  using Sequence = std::vector<std::size_t>;  // from the back: an upright one, or uprights_.size() and a ground's

  bool alike(const Ground& a, const Ground& b) const;  // whether they are one plane at this moment
  bool before(const Upright& u, double nearness, const Ground& g) const;  // whether it hides that point of the ground
  std::array<double, 3> laid(const Sequence& order, const std::vector<Shown>& of, const std::vector<std::uint8_t>& there,
                             const std::array<double, 3>& behind) const;
  const World& world_;
  std::vector<Ground> grounds_;
  std::vector<Upright> uprights_;  // from the back
};

}  // namespace palladion::reference
