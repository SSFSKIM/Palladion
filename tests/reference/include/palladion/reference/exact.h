// The exact-area 2D reference (root I4 reference strategy (1); C1 K4.a; a port of S1's
// exact_render). No sampling: every pixel row is cut into crossing-free trapezoids by every
// edge of every draw, each trapezoid has a constant set of covering draws, is composited
// exactly per pixel column and weighted by its exact area there. Compositing is premultiplied
// source-over in sRGB-encoded values (root I4), as PDL v1 specifies.
//
// Paths are flattened in double precision in device space within `flatten_tolerance_px`,
// so the only error left is that tolerance (0.001 px by default, a hundredth of Tier 0's)
// and double rounding.
//
// Supported: solid paints, nonzero and even-odd fills, draw and group opacity, and layers
// without filter or clip (an isolation group with an opacity). Gradients, filters and clips
// are C2's; a display list using them is refused rather than rendered approximately.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "palladion/reference/pdl.h"

namespace palladion::reference {

struct PixelRect {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int w() const { return x1 > x0 ? x1 - x0 : 0; }
  int h() const { return y1 > y0 ? y1 - y0 : 0; }
  bool empty() const { return x1 <= x0 || y1 <= y0; }
};

struct ExactOptions {
  double flatten_tolerance_px = 1e-3;  // chord tolerance in device pixels
  int threads = 0;                     // 0: min(8, hardware threads); the output never depends on it
};

// Premultiplied RGBA in sRGB-encoded values, row-major, 4 floats per pixel.
struct RgbaImage {
  int width = 0, height = 0;
  std::vector<float> px;
  const float* at(int x, int y) const { return &px[(size_t(y) * width + x) * 4]; }
};

// Frame size in pixels of a display list rendered at `scale` (1: 1080p for 1920x1080 units).
int frame_width(const pdl::DisplayList& dl, double scale);
int frame_height(const pdl::DisplayList& dl, double scale);

// Throws std::runtime_error naming the first feature the reference does not support.
void check_supported(const pdl::DisplayList& dl);

// The exact image of `frame` at `scale`, over `crop` (default: the whole frame).
RgbaImage render_exact(const pdl::DisplayList& dl, uint32_t frame, double scale, const ExactOptions& opt = {},
                       std::optional<PixelRect> crop = std::nullopt);

// Per pixel, the exact area coverage of each draw (its own fill rule, any winding), summed
// over the draws touching the pixel: on fixtures whose draws do not overlap (F-abut-*,
// F-coverage) that sum is the union's coverage. Draw opacity and paint do not enter.
struct CoverageResult {
  static constexpr uint32_t kNone = 0xFFFFFFFFu, kSeveral = 0xFFFFFFFEu;
  int width = 0, height = 0;
  std::vector<float> coverage;  // width * height
  std::vector<uint32_t> owner;  // node index of the only draw touching the pixel, kSeveral or kNone
  struct DrawArea {
    uint32_t node;
    double area_in_frame_px;
  };
  std::vector<DrawArea> draws;
  size_t pixels_touched_by_several = 0;
};
CoverageResult exact_coverage(const pdl::DisplayList& dl, uint32_t frame, double scale, const ExactOptions& opt = {});

// ---- geometry, exposed for the self-tests ------------------------------------------------

struct Edge {  // ya < yb; dir +1 when the original edge runs towards +y
  double xa, ya, xb, yb;
  int dir;
};
struct DevicePath {
  std::vector<Edge> edges;
  bool empty = true;
  double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;  // device bounds of the flattened outline
  int row0 = 0, row1 = 0;                     // pixel rows [row0, row1) its edges can reach, clamped to the frame
  std::vector<uint32_t> row_start, row_edges; // CSR: edges reaching each row
  PixelRect pixels() const;                   // pixels the outline's area can touch
};
// Flatten path `path_index` of `dl` under the device transform scale * G[frame][group] * local.
DevicePath flatten(const pdl::DisplayList& dl, uint32_t path_index, uint32_t frame, double scale, uint32_t group,
                   const pdl::Affine& local, int frame_height_px, double tolerance_px);
// Exact area of {fill_rule(winding) != 0} inside each pixel of R (row-major, R.w() * R.h()).
std::vector<double> exact_fill_area(const DevicePath& path, uint32_t fill_rule, const PixelRect& R, int threads = 1);
// Exact integral of the signed winding number over each pixel of R: an independent
// computation that equals the area when the winding is 0 or +-1.
std::vector<double> winding_integral(const DevicePath& path, const PixelRect& R);

}  // namespace palladion::reference
