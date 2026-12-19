// The sweep's synthetic frames (pld-overlay2d-sweep's patterns; its header says what each varies), shared with
// pld-overlay2d-strips --sweep-depth, which rebuilds a logged chunk's strips from the same frame.
#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "fixtures.h"

namespace palladion::render::overlay2d::test {

/// `crossing`'s shift of layer i, in eighths of a pixel: 0 for the first pair (rows, then columns), then 1, 2, 3 in
/// turn. Never 4 or more: a stripe shifted by 4 / 8 covers the complement of the first pair's halves (and from 5 / 8
/// wraps into the next pixel, which the top and left edges lack), and one shifted by 0 again repeats them; neither
/// cuts a fragment the first three layers left (a merge changes colours only, never a fragment's samples).
inline std::uint32_t crossing_shift(std::uint32_t i) { return i < 2 ? 0 : 1 + (i / 2 - 1) % 3; }

/// The synthetic frames (the header's patterns), at `width` x `height` pixels (stripes follow the pixel rows), with
/// square pixels: the view's frame is 8 wide and as tall as the raster's aspect makes it (4.5 at 16:9).
/// `sparse`: one pixel-sized square every 8 columns and 4 rows, in one path (a command in every tile of every width,
/// almost no coverage work: groups nearly alone, identical in every tile). `crossing_full`: `crossing` over the whole
/// frame, every tile alike.
/// `n2` (non-zero) sets a second depth apart from `n`. `mixed`: the stripes over the top two fifths `n2` layers deep, the
/// fills below `n` deep, so the two lists' depths move apart; 0, both `n` (the frame it always was). `stripes`: `n2`
/// translucent fills over the whole frame interleaved with the `n` stripe layers (from the first), so a complex tile's
/// commands are n + n2 while its thread reads the stripes' words alone (a fill covering the tile is no mask): the depth
/// commands move apart from the depth data words, which every other complex shape keeps at 2 a command.
/// `stripes_opaque` and `crossing_full_opaque`: the same frames with every stripe layer opaque (alpha 1, kPaintOpaque),
/// so each MASK takes Fragments::applyMask's opaque path (tier0_resolve_common.slang: the samples leave every fragment and
/// join one of their colour, or a free one, or merge into the nearest colour): stripes' one colour a layer pattern reuses
/// the fragment of its colour; crossing's 16 colours fill the six fragments and merge from there. Production's 2D content
/// is mostly opaque; the translucent patterns alone would leave that path unswept.
inline std::shared_ptr<const scene::FrameDescription> pattern(const std::string& name, std::uint32_t n,
                                                              std::uint32_t width, std::uint32_t height,
                                                              std::uint32_t n2 = 0) {
  constexpr std::string_view kOpaque = "_opaque";
  const bool opaque = name.size() > kOpaque.size() && name.ends_with(kOpaque);
  const std::string kind = opaque ? name.substr(0, name.size() - kOpaque.size()) : name;
  if (opaque && kind != "stripes" && kind != "crossing_full") throw std::invalid_argument("no opaque " + kind + " pattern");
  const float layer_alpha = opaque ? 1.f : 0.3f;  // the stripe layers'
  const float fw = 8.f, fh = fw * float(height) / float(width), px = fh / float(height), pxw = fw / float(width);
  // Half-pixel stripes on pixel rows [r0, r1) (or columns, `vertical`, over the top `rows` pixel rows), each shifted by
  // `shift` of a pixel.
  const auto stripes_of = [&](std::uint32_t r0, std::uint32_t r1, bool vertical, float shift, std::uint32_t rows = 0) {
    std::vector<std::uint8_t> verbs;
    std::vector<scene::Vec2> points;
    for (std::uint32_t r = r0; r < r1; ++r) {
      verbs.insert(verbs.end(), {M, L, L, L, Z});
      if (vertical) {
        const float left = -fw / 2 + (float(r) + shift) * pxw, right = left + 0.5f * pxw;
        const float bottom = fh / 2 - float(rows) * px;
        points.insert(points.end(), {{left, bottom}, {right, bottom}, {right, fh}, {left, fh}});
      } else {
        const float top = fh / 2 - (float(r) + shift) * px, bottom = top - 0.5f * px;
        points.insert(points.end(), {{-fw, bottom}, {fw, bottom}, {fw, top}, {-fw, top}});
      }
    }
    return scene::make_path32(verbs, points);
  };
  const scene::Affine2 id{1, 0, 0, 1, 0, 0};  // a default Affine2 is all zeros: every path would collapse to a point
  std::vector<Draw2> draws;
  if (kind == "dot") {
    const float x0 = -fw / 2, y0 = fh / 2;
    const auto dot = scene::make_path32({M, L, L, L, Z}, {{x0, y0 - px}, {x0 + px, y0 - px}, {x0 + px, y0}, {x0, y0}});
    draws.push_back(fill(dot, id, {0.2f, 0.5f, 0.8f, 1.f}, 1, 10));
  } else if (kind == "solid") {
    const auto full = scene::make_path32({M, L, L, L, Z}, {{-fw, -fh}, {fw, -fh}, {fw, fh}, {-fw, fh}});
    for (std::uint32_t i = 0; i < n; ++i) draws.push_back(fill(full, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, 10 + i));
  } else if (kind == "stripes") {
    const auto stripes = stripes_of(0, height, false, 0.f);
    const auto full = scene::make_path32({M, L, L, L, Z}, {{-fw, -fh}, {fw, -fh}, {fw, fh}, {-fw, fh}});
    for (std::uint32_t i = 0, z = 10; i < std::max(n, n2); ++i) {
      if (i < n) draws.push_back(fill(stripes, id, {0.8f, 0.4f, 0.2f, layer_alpha}, 1, z++));
      if (i < n2) draws.push_back(fill(full, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, z++));
    }
  } else if (kind == "mixed") {
    // Stripes over the top two fifths (the complex list at n >= 8), translucent fills over the rest (the simple list):
    // a chunk across the lists' boundary records both lists' dispatches in one bracket, as production's node does.
    const std::uint32_t split = height * 2 / 5;
    const auto stripes = stripes_of(0, split, false, 0.f);
    const float y = fh / 2 - float(split) * px;
    const auto rest = scene::make_path32({M, L, L, L, Z}, {{-fw, -fh}, {fw, -fh}, {fw, y}, {-fw, y}});
    if (n2 == 0) {
      for (std::uint32_t i = 0; i < n; ++i) {
        draws.push_back(fill(stripes, id, {0.8f, 0.4f, 0.2f, 0.3f}, 1, 10 + 2 * i));
        draws.push_back(fill(rest, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, 11 + 2 * i));
      }
    } else {
      // Each part at its own depth, interleaved while both have layers (as above), then the deeper part's rest.
      for (std::uint32_t i = 0; i < std::max(n, n2); ++i) {
        if (i < n2) draws.push_back(fill(stripes, id, {0.8f, 0.4f, 0.2f, 0.3f}, 1, 10 + 2 * i));
        if (i < n) draws.push_back(fill(rest, id, {0.2f, 0.5f, 0.8f, 0.3f}, 1, 11 + 2 * i));
      }
    }
  } else if (kind == "sparse") {
    std::vector<std::uint8_t> verbs;
    std::vector<scene::Vec2> points;
    for (std::uint32_t y = 0; y < height; y += 4)
      for (std::uint32_t x = 0; x < width; x += 8) {
        const float l = -fw / 2 + float(x) * pxw, t = fh / 2 - float(y) * px;
        verbs.insert(verbs.end(), {M, L, L, L, Z});
        points.insert(points.end(), {{l, t - px}, {l + pxw, t - px}, {l + pxw, t}, {l, t}});
      }
    draws.push_back(fill(scene::make_path32(verbs, points), id, {0.2f, 0.5f, 0.8f, 1.f}, 1, 10));
  } else if (kind == "crossing_sparse") {
    // One 4 x 4 sub-tile complex in each 64-pixel span of a 4-row band (each width-64 wide tile's first): n translucent
    // layers alternating two 2 x 2 pixel squares at its top-left corner, the second half a pixel right of and below
    // the first, every other pixel empty. A complex group then carries a sixteenth of crossing_full's complex pixels,
    // its words, cuts and depths set by n alone: the group term apart from the bound's cuts, which every full-tile
    // pattern grows with its groups.
    std::vector<std::uint8_t> verbs[2];
    std::vector<scene::Vec2> points[2];
    for (std::uint32_t y = 0; y < height; y += 4)
      for (std::uint32_t x = 0; x < width; x += 64)
        for (int k = 0; k < 2; ++k) {
          const float l = -fw / 2 + (float(x) + 0.5f + 0.5f * float(k)) * pxw;
          const float t = fh / 2 - (float(y) + 0.5f + 0.5f * float(k)) * px;
          verbs[k].insert(verbs[k].end(), {M, L, L, L, Z});
          points[k].insert(points[k].end(), {{l, t - 2 * px}, {l + 2 * pxw, t - 2 * px}, {l + 2 * pxw, t}, {l, t}});
        }
    const auto first = scene::make_path32(verbs[0], points[0]), second = scene::make_path32(verbs[1], points[1]);
    for (std::uint32_t i = 0; i < n; ++i)
      draws.push_back(fill(i % 2 ? second : first, id, {0.3f, 0.4f, 0.6f, 0.3f}, 1, 10 + i));
  } else if (kind == "crossing" || kind == "crossing_full") {
    // Over the top fifth of the frame (the rest empty: the band holds the heaviest groups, at a fifth of the strip
    // building), layers alternate rows (even i) and columns (odd i) of half-pixel stripes, shifted by crossing_shift(i)
    // eighths of a pixel (0 for the first pair, then 1, 2, 3 in turn). Every 4 x 4 tile of the band holds edges of
    // every layer, so it is complex and each layer reaches each pixel as a 64-sample MASK (strips.h); a translucent
    // MASK goes through Fragments::applyMask's non-opaque path (tier0_resolve_common.slang:162-186). The pattern
    // (pattern.h) puts one sample in each cell of an 8 x 8 grid, sample k in row k, so a row stripe shifted by j / 8
    // covers grid rows j..j+3 (j <= 3: no wrap) and a column stripe grid columns j..j+3. Layer 0 (rows 0-3) cuts the
    // one fragment: split (:169-171 the cut test, :174 the free-slot search), two fragments. Layer 1 (columns 0-3) cuts
    // both: four, the grid's quadrants. Layer 2 (rows 1-4) cuts all four (rows 1-3 of the top ones, row 4 of the bottom
    // ones): the first two take the last free slots (KF = 6, :34), the other two find none and merge (:183-184, the
    // sample-weighted mean). A translucent layer never frees a fragment (a split keeps outM, :180-182) and a merge
    // changes only a colour, so from layer 2 on every fragment a layer cuts merges, and every later layer (rows or
    // columns 1-4, 2-5, 3-6) cuts one: 6 of the 8 layers merge at n = 8, 30 of 32 at n = 32, each at stripes' command
    // and data-word counts (Overlay2dSweep.CrossingMergesFromItsThirdLayer checks it on the sample pattern).
    const std::uint32_t band = kind == "crossing_full" ? height : std::max<std::uint32_t>(4, height / 5);
    std::vector<std::shared_ptr<const scene::Path32>> rows(8), cols(8);
    for (std::uint32_t i = 0; i < n; ++i) {
      const std::uint32_t j = crossing_shift(i);
      auto& p = i % 2 ? cols[j] : rows[j];
      if (!p) p = i % 2 ? stripes_of(0, width, true, float(j) / 8.f, band) : stripes_of(0, band, false, float(j) / 8.f);
      draws.push_back(fill(p, id, {0.3f + 0.02f * float(i % 16), 0.4f, 0.6f, layer_alpha}, 1, 10 + i));
    }
  }
  scene::DescriptionBuilder b;
  b.view(view(fw, fh));
  b.overlay_step(std::move(draws));
  return b.finish();
}

}  // namespace palladion::render::overlay2d::test
