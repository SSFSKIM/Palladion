// PDL v1/v2 reader: the display-list format of the 2D fixtures (tests/reference/PDL-FORMAT.md).
// Written for the reference harness alone; renderers keep their own readers.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace palladion::reference::pdl {

enum Verb : uint8_t { MoveTo = 0, LineTo = 1, QuadTo = 2, CubicTo = 3, Close = 4 };
enum NodeType : uint32_t { Draw = 0, PushLayer = 1, PopLayer = 2 };
enum PaintKind : uint32_t { Solid = 0, Linear = 1, Radial = 2, FloatSolid = 3 };
enum Filter : uint32_t { None = 0, Blur = 1, DropShadow = 2 };
inline constexpr uint32_t kNoClip = 0xFFFFFFFFu;

struct Affine {  // SVG order: x' = a x + c y + e, y' = b x + d y + f
  float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
};

struct Path {
  uint32_t verb_start = 0, verb_count = 0, point_start = 0, point_count = 0;
  float bbox[4] = {0, 0, 0, 0};
};
struct Stop {
  float offset = 0;
  uint8_t rgba[4] = {0, 0, 0, 0};
};
struct Paint {
  uint32_t kind = Solid;
  uint8_t rgba[4] = {0, 0, 0, 0};
  float geom[6] = {0, 0, 0, 0, 0, 0};  // FloatSolid: straight sRGB r, g, b, alpha in the first four slots
  Affine xform;
  uint32_t stop_start = 0, stop_count = 0, spread = 0;
};
struct Node {
  uint32_t type = Draw;
  uint32_t group = 0;
  // DRAW
  uint32_t path = 0, paint = 0, fill_rule = 0;
  Affine local;
  float opacity = 1;
  uint32_t flags = 0;
  float stroke_width = 0;
  // PUSH_LAYER
  float layer_opacity = 1;
  uint32_t filter = None;
  float sigma = 0, dx = 0, dy = 0;
  uint8_t shadow_rgba[4] = {0, 0, 0, 0};
  uint32_t clip_path = kNoClip, clip_rule = 0;
  Affine clip_local;
};
struct Group {
  Affine m;
  float opacity = 1;
};

struct DisplayList {
  float width = 0, height = 0, fps = 0;
  uint32_t frame_count = 0, n_groups = 0;
  uint8_t background[4] = {0, 0, 0, 255};
  std::vector<uint8_t> verbs;
  std::vector<float> points;  // x, y pairs, path-local units
  std::vector<Path> paths;
  std::vector<Stop> stops;
  std::vector<Paint> paints;
  std::vector<Node> nodes;    // preorder
  std::vector<Group> groups;  // frame-major: groups[frame * n_groups + g]
  const Group& group(uint32_t frame, uint32_t g) const { return groups[size_t(frame) * n_groups + g]; }
};

// Parse and validate a PDL v1 buffer: every index in range, layers balanced, the file size
// equal to what the header implies. Throws std::runtime_error naming the defect.
DisplayList parse(const uint8_t* data, size_t size);
DisplayList load(const std::string& path);

}  // namespace palladion::reference::pdl
