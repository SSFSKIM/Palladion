// Slug data of a 2D path (Lengyel, "GPU-Centered Font Rendering Directly from Glyph Outlines",
// JCGT 6(2), 2017; the reference shaders are MIT OR Apache-2.0, credited in
// shaders/tier1/tier1_card.slang; the patent is dedicated to the public domain): the path's curves
// as quadratic Bezier curves and its bands, in the path's own units, as tier1_card.slang reads them.
// Ported from S3's gen/slug_build.cpp, with the data in two linear buffers instead of 4096-wide
// textures, control points in float32 instead of half, and cubic segments converted here.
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
  // Per curve two float4: (x1, y1, x2, y2), (x3, y3, 0, 0). A line is {p1, midpoint, p2}.
  std::vector<float> curves;
  // The band headers, (curve count, offset of the list from the shape's first word) for each
  // horizontal band from the bottom, then each vertical band from the left; then the lists, curve
  // indices from the shape's first curve. A horizontal band's list is sorted by descending largest x,
  // a vertical band's by descending largest y; a straight curve parallel to a band's axis is left out.
  std::vector<std::uint32_t> words;
  std::uint32_t h_bands = 1, v_bands = 1;
  float box[4] = {};  // x0, y0, x1, y1 over the control points; zeros when empty
  float band_scale[2] = {}, band_offset[2] = {};  // band index = position x scale + offset, per axis
  std::uint32_t curve_count() const { return std::uint32_t(curves.size() / 8); }
  bool empty() const { return curves.empty(); }
};

// The Slug data of a path of PathVerb values (MoveTo 0, LineTo 1, QuadTo 2, CubicTo 3, Close 4)
// over x, y pairs, every subpath closed. A cubic segment becomes quadratics whose distance from it
// is at most `tolerance` in path units. Throws std::invalid_argument for a verb without its points,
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
