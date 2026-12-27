// The pictures of footage (package.fbs Footage, a file's or a generated clip's): decoded by ffmpeg, and made colours by the numbers
// of the definition page ("Paints").
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/reference/picture.h"

namespace palladion::reference::scene {

/// What a file's numbers are, as H.273 has them.
struct ClipColour {
  unsigned primaries = 1, transfer = 13, matrix = 6;
  bool full = false;
  unsigned chroma_at = 0;  // 0 left, 1 in the middle, 2 upper left
};
/// A decoded frame: its planes' numbers, `bits` each.
struct ClipFrame {
  int width = 0, height = 0, bits = 8;
  bool half_across = true, half_down = true;  // of the colours' planes
  std::vector<std::uint16_t> y, cb, cr;
};
/// Three a pixel, encoded, 0 to 1.
std::vector<double> colours(const ClipFrame& frame, const ClipColour& colour);
/// The affine map, a row for each channel, that brings `got` nearest to `wanted`, both as `colours`.
std::array<double, 12> match(const std::vector<double>& got, const std::vector<double>& wanted);

/// While there is one, the 2D part draws footage. `blobs`: the store with the files, `sha256/<2 hex>/<64 hex>` in it.
class Clips {
 public:
  explicit Clips(std::filesystem::path blobs);
  ~Clips();
  Clips(const Clips&) = delete;
  Clips& operator=(const Clips&) = delete;
  /// The store that the author's tools use.
  static std::filesystem::path usual_blobs();
  /// The picture that the evaluator names (EvaluatedPaint::image), of the Footage node `footage` of `package`: each is made once.
  std::shared_ptr<const reference::Pixels> picture(const schema::ScenePackage& package, std::uint32_t footage, const ir::Hash& name) const;

 private:
  struct Store;
  std::shared_ptr<Store> store_;
};

}  // namespace palladion::reference::scene
