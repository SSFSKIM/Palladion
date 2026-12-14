#include "palladion/render/regions/mesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace palladion::render::regions {
namespace {

using F = std::numeric_limits<float>;
constexpr U kLeafIndices = 64 * 3;

// A dirty rectangle is four inward-facing clip planes. Pull them back to mesh space
// once per query: no perspective divides, vertex reads or pixel rounding per node.
struct Plane {
  std::array<double, 3> normal;
  double offset;
};

enum class Hit { Outside, Partial, Inside };

Hit classify(const Plane& p, const Box& b) {
  double lo = p.offset, hi = p.offset;
  for (int j = 0; j < 3; ++j) {
    const double a = p.normal[j] * b.lo[j], z = p.normal[j] * b.hi[j];
    lo += std::min(a, z);
    hi += std::max(a, z);
  }
  if (hi < 0) return Hit::Outside;
  return lo > 0 ? Hit::Inside : Hit::Partial;
}

using Frustum = std::array<Plane, 4>;

Hit classify(std::span<const Frustum> frusta, const Box& b) {
  Hit result = Hit::Outside;
  for (const auto& planes : frusta) {
    Hit hit = Hit::Inside;
    for (const auto& p : planes) {
      auto side = classify(p, b);
      if (side == Hit::Outside) {
        hit = Hit::Outside;
        break;
      }
      if (side == Hit::Partial) hit = Hit::Partial;
    }
    if (hit == Hit::Inside) return hit;
    if (hit == Hit::Partial) result = hit;
  }
  return result;
}

struct Projection {
  const scene::Mat4& m;
  double error[4];

  // sign * clip[row] + w * clip.w >= 0. Widen for rejection, narrow for safety checks.
  Plane plane(int row, double sign, double w, double margin = 1) const {
    Plane p;
    for (int j = 0; j < 3; ++j) p.normal[j] = sign * m[j * 4 + row] + w * m[j * 4 + 3];
    p.offset = sign * m[12 + row] + w * m[15] + margin * (error[row] + std::abs(w) * error[3]);
    return p;
  }

  bool prepare(const Box& root) {
    for (float c : m)
      if (!std::isfinite(c) || std::fpclassify(c) == FP_SUBNORMAL) return false;
    for (int i = 0; i < 4; ++i) {
      double scale = std::abs(m[12 + i]);
      for (int j = 0; j < 3; ++j) {
        const double extent = std::max(std::abs(root.lo[j]), std::abs(root.hi[j]));
        scale += std::abs(m[j * 4 + i]) * extent;
      }
      if (!(scale < F::max() / 2)) return false;
      // As in project(), cover the shader's float dot products and flush-to-zero.
      // Use a draw-wide bound and leave slack for folding rows into double planes.
      error[i] = 16 * (scale * F::epsilon() + F::min());
    }
    // Positive w and on the visible side of the native reversed-Z near plane (z < w).
    return classify(plane(3, 1, 0, -1), root) == Hit::Inside &&
           classify(plane(2, -1, 1, -1), root) == Hit::Inside;
  }

  Frustum rectangle(Rect r, U width, U height) const {
    // project()'s sample, raster snap and viewport pad expressed in NDC.
    const double dx = 4. / width + 16 * F::epsilon(), dy = 4. / height + 16 * F::epsilon();
    return {plane(0, 1, 1 - 2. * r.x0 / width + dx), plane(0, -1, 2. * r.x1 / width - 1 + dx),
            plane(1, -1, 1 - 2. * r.y0 / height + dy), plane(1, 1, 2. * r.y1 / height - 1 + dy)};
  }
};

}  // namespace

PackedDraw pack_draw(std::span<const IndexRange> ranges) {
  PackedDraw draw;
  U end = 0;
  for (auto r : ranges) {
    if (draw.vertices % kLeafIndices || !r.index_count || r.index_count % 3 || r.first_index % 3 ||
        r.first_index < end || r.index_count > UINT32_MAX - r.first_index)
      throw std::invalid_argument("invalid order, alignment or extent of mesh runs");
    end = r.first_index + r.index_count;
    draw.vertices += r.index_count;
  }
  if (draw.vertices) draw.blocks.reserve(1 + (draw.vertices - 1) / kLeafIndices);
  for (auto r : ranges)
    for (std::uint64_t i = 0; i < r.index_count; i += kLeafIndices)
      draw.blocks.push_back(r.first_index + U(i));
  return draw;
}

MeshClusters::MeshClusters(std::span<const float> vertices, std::span<const U> indices, U stride)
    : index_count_(U(indices.size())) {
  if (stride < 3 || vertices.size() % stride || indices.size() % 3 || indices.size() > UINT32_MAX)
    throw std::invalid_argument("invalid mesh vertex or index stream");
  if (!index_count_) return;
  const auto vertex_count = vertices.size() / stride;
  const U leaves = 1 + (index_count_ - 1) / kLeafIndices;
  nodes_.reserve(2 * leaves - 1);
  bool known = true;
  auto build = [&](auto&& self, U first, U count) -> Box {
    const U n = U(nodes_.size());
    nodes_.emplace_back();
    Box b{{F::max(), F::max(), F::max()}, {F::lowest(), F::lowest(), F::lowest()}};
    if (count > kLeafIndices) {
      const U left = ((count / kLeafIndices + 1) / 2) * kLeafIndices;
      b = self(self, first, left);
      const Box right = self(self, first + left, count - left);
      for (int j = 0; j < 3; ++j) {
        b.lo[j] = std::min(b.lo[j], right.lo[j]);
        b.hi[j] = std::max(b.hi[j], right.hi[j]);
      }
    } else {
      for (U index : indices.subspan(first, count)) {
        if (index >= vertex_count) throw std::invalid_argument("mesh index past the last vertex");
        const float* p = vertices.data() + std::size_t(index) * stride;
        for (int j = 0; j < 3; ++j) {
          if (!std::isfinite(p[j])) known = false;
          b.lo[j] = std::min(b.lo[j], p[j]);
          b.hi[j] = std::max(b.hi[j], p[j]);
        }
      }
      // A device may flush a subnormal vertex component to zero.
      for (int j = 0; j < 3; ++j) {
        if (b.lo[j] > 0 && b.lo[j] < F::min()) b.lo[j] = 0;
        if (b.hi[j] < 0 && b.hi[j] > -F::min()) b.hi[j] = 0;
      }
    }
    nodes_[n] = {b, first + count, U(nodes_.size())};
    return b;
  };
  build(build, 0, index_count_);
  if (!known) {
    nodes_.clear();
    return;
  }
  // Index order is often excellent for draw ranges but awful for projection:
  // a torus spends most of its local AABB in empty space. Bound its vertices in
  // 4^3 spatial bins once. project() encloses their union, including crossing faces.
  if (leaves == 1) return;
  std::array<Box, 64> bins;
  for (auto& b : bins) {
    b.lo.fill(F::max());
    b.hi.fill(F::lowest());
  }
  const Box& root = nodes_.front().box;
  for (U index : indices) {
    const float* p = vertices.data() + std::size_t(index) * stride;
    U cell = 0;
    for (int j = 0; j < 3; ++j) {
      const double range = double(root.hi[j]) - root.lo[j];
      cell = cell * 4 + (range > 0 ? std::min(3u, U(4 * (double(p[j]) - root.lo[j]) / range)) : 0);
    }
    auto& b = bins[cell];
    for (int j = 0; j < 3; ++j) {
      b.lo[j] = std::min(b.lo[j], p[j]);
      b.hi[j] = std::max(b.hi[j], p[j]);
    }
  }
  for (const auto& b : bins) if (b.lo[0] <= b.hi[0]) bins_.push_back(b);
}

std::span<const Box> MeshClusters::bounds() const {
  if (!bins_.empty()) return bins_;
  if (nodes_.empty()) return {};
  return {&nodes_.front().box, 1};
}

void MeshClusters::select(const scene::Mat4& clip, U width, U height, std::span<const Rect> dirty,
                          std::vector<IndexRange>& out) const {
  out.clear();
  if (!index_count_ || !width || !height) return;
  auto active = [=](Rect r) { return !r.empty() && r.x0 < width && r.y0 < height; };
  if (std::none_of(dirty.begin(), dirty.end(), active)) return;

  Projection projection{clip, {}};
  if (nodes_.empty() || !projection.prepare(nodes_.front().box)) {
    out.push_back({0, index_count_});
    return;
  }
  std::array<Frustum, 4> local;
  std::vector<Frustum> overflow;
  std::span<Frustum> frusta(local);
  if (dirty.size() > local.size()) {
    overflow.resize(dirty.size());
    frusta = overflow;
  }
  std::size_t size = 0;
  for (auto r : dirty)
    if (active(r)) frusta[size++] = projection.rectangle(r, width, height);

  U first = 0;
  for (U i = 0; i < nodes_.size();) {
    const auto& n = nodes_[i];
    const Hit hit = classify(frusta.first(size), n.box);
    if (hit == Hit::Partial && n.skip_to != i + 1) {
      ++i;
      continue;
    }
    if (hit != Hit::Outside) {
      // A one-cluster hole isn't worth splitting a command. Filling it only submits
      // extra triangles from this same draw, in place and under the original scissor.
      if (!out.empty() && first - (out.back().first_index + out.back().index_count) <= kLeafIndices)
        out.back().index_count = n.end_index - out.back().first_index;
      else
        out.push_back({first, n.end_index - first});
    }
    first = n.end_index;
    i = n.skip_to;
  }
}

}  // namespace palladion::render::regions
