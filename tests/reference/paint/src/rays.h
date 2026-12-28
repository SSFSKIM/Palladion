// Pixels in which each ray has to meet each drawing at its own place (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md,
// "The picture", 5). For one place of the lens and one moment every drawing on a plane lies on the frame by a map that takes
// lines to lines, and where two of them change places is a line too: the pixel's mean is then exact, by area. What is left is
// the mean over the lens, by many of its places.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "order.h"
#include "slant.h"

namespace palladion::reference {

class Rays {
 public:
  /// A pixel to be drawn so, or a square part of one.
  struct Pixel {
    std::size_t at;                     // j width + i; of parts, as many to a row as lie across the frame
    std::vector<Shown> of;              // as Order takes it
    std::vector<std::size_t> passed;    // from Order::by_rays
  };
  /// `sheets`: by layer; of those on planes and of any that may be passed by one, which have the identity for a plane where they
  /// are on none; nothing of one that shows nothing. With each one's opacity, brightness and blend.
  Rays(const World& world, const std::vector<std::vector<std::size_t>>& drawings, std::vector<std::optional<Slant::Sheet>> sheets);
  /// In so many parts, each of places of its own that lie evenly in the lens, comes the light of a pixel: how far they are from
  /// one another says how near their mean is.
  static constexpr int kParts = 4;
  /// The light of each of `pixels`, three numbers for each part, at moment `s`, the `moment`th of `moments`, with cells halved so
  /// many times, and with twice as many places of the lens for each of `more`. `first`: the first part alone. `across`: so many of `pixels` lie along
  /// the side of one of the frame's.
  std::vector<double> light(const Order& order, const std::vector<std::optional<Stance>>& stances, double s, int moment, int moments,
                            const std::vector<Pixel>& pixels, const std::array<double, 3>& behind, int halved, int more, bool first, int threads, int across = 1) const;

 private:
  struct Piece {
    std::size_t layer;
    std::size_t drawing;                // kNone: of one on no plane
    std::size_t first;                  // the layer that is first in its plane
    Slant::Disc disc;
  };
  static constexpr std::size_t kNone = ~std::size_t(0);
  const World& world_;
  std::vector<std::optional<Slant::Sheet>> sheets_;
  std::vector<Piece> pieces_;
  std::shared_ptr<const area::Ready> ready_;  // all of them
};

}  // namespace palladion::reference
