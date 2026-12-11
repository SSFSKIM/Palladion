// The card data of a 2D path, in the path's own units, as tier1_card.slang reads it: the path's curves as
// quadratic Bezier curves, each monotone in y, and horizontal bands of them. The bands are Slug's
// (Lengyel, "GPU-Centered Font Rendering Directly from Glyph Outlines", JCGT 6(2), 2017; the reference
// shaders are MIT OR Apache-2.0, credited in shaders/tier1/tier1_card.slang; the patent is dedicated
// to the public domain), ported from S3's gen/slug_build.cpp, with the data in two linear buffers
// instead of 4096-wide textures, control points in float32 instead of half, and cubic segments
// converted here. K6.h: curves are cut at their extrema in y, and Slug's vertical bands, which only its
// two-ray coverage read, are no longer built.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::render::tier1::detail {

struct SlugShape {
  // Per curve two float4: (x1, y1, x2, y2), (x3, y3, 0, 0). A line is {p1, midpoint, p2}. Every curve's
  // y is monotone (y2 between y1 and y3), so a curve meets each height at most once.
  std::vector<float> curves;
  // The band headers, (curve count, offset of the list from the shape's first word) for each
  // horizontal band from the bottom; then the lists, curve indices from the shape's first curve, each
  // sorted by descending largest x. A horizontal line is left out (it bounds no area along y).
  std::vector<std::uint32_t> words;
  std::uint32_t bands = 1;
  float box[4] = {};  // x0, y0, x1, y1 over the control points; zeros when empty
  // Band index = y scale + offset (scale, offset); band j spans [y0 + j h, y0 + (j + 1) h] (y0, h),
  // each list holding every curve within 1/1024 of the path's extent of its band.
  float band[4] = {};
  std::uint32_t curve_count() const { return std::uint32_t(curves.size() / 8); }
  bool empty() const { return curves.empty(); }
};

// The card data of a path of PathVerb values (MoveTo 0, LineTo 1, QuadTo 2, CubicTo 3, Close 4)
// over x, y pairs, every subpath closed. A cubic segment becomes quadratics whose distance from it
// is at most `tolerance` in path units; a quadratic whose y turns inside it is cut there. Throws std::invalid_argument for a verb without its points,
// a verb out of range, or a point that is not finite.
SlugShape build_slug(std::span<const std::uint8_t> verbs, std::span<const double> points, double tolerance);

// Slug data by the hash of its path (a PathData resource's, or an inline path's content), built once
// and kept while frames use it: a shape unused for `keep` frames leaves at the next eviction.
class SlugCache {
 public:
  explicit SlugCache(std::uint64_t keep) : keep_(keep) {}
  void next_frame() { ++frame_; }
  std::shared_ptr<const SlugShape> get(const ir::Hash& h, const std::function<SlugShape()>& make) {
    auto it = shapes_.find(h);
    if (it == shapes_.end()) it = shapes_.emplace(h, Entry{std::make_shared<const SlugShape>(make()), 0}).first;
    it->second.last_used = frame_;
    return it->second.shape;
  }
  void evict() {
    std::erase_if(shapes_, [&](const auto& e) { return e.second.last_used + keep_ < frame_; });
  }

 private:
  struct Entry {
    std::shared_ptr<const SlugShape> shape;
    std::uint64_t last_used;
  };
  std::uint64_t keep_, frame_ = 0;
  std::map<ir::Hash, Entry> shapes_;
};

}  // namespace palladion::render::tier1::detail
