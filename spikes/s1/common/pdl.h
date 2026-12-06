// PDL v1 reader (header-only, C++17). Format and semantics: PDL-FORMAT.md.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace pdl {

enum Verb : uint8_t { MoveTo = 0, LineTo = 1, QuadTo = 2, CubicTo = 3, Close = 4 };
enum NodeType : uint32_t { Draw = 0, PushLayer = 1, PopLayer = 2 };
enum PaintKind : uint32_t { Solid = 0, Linear = 1, Radial = 2 };
enum Filter : uint32_t { None = 0, Blur = 1, DropShadow = 2 };
constexpr uint32_t kNoClip = 0xFFFFFFFFu;

struct Affine {  // SVG order: x' = a x + c y + e, y' = b x + d y + f
  float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  Affine operator*(const Affine& o) const {  // this ∘ o
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d,
            b * o.c + d * o.d, a * o.e + c * o.f + e, b * o.e + d * o.f + f};
  }
  static Affine scale(float s) { return {s, 0, 0, s, 0, 0}; }
};

struct Path { uint32_t verb_start, verb_count, point_start, point_count; float bbox[4]; };
struct Stop { float offset; uint8_t rgba[4]; };
struct Paint {
  uint32_t kind; uint8_t rgba[4]; float geom[6]; Affine xform;
  uint32_t stop_start, stop_count, spread, pad;
};
struct Node {
  uint32_t type;
  // DRAW
  uint32_t path, paint, fill_rule, group; Affine local; float opacity; uint32_t flags; float stroke_width;
  // PUSH_LAYER (group shared)
  float layer_opacity; uint32_t filter; float sigma, dx, dy; uint8_t shadow_rgba[4];
  uint32_t clip_path, clip_rule; Affine clip_local;
};
struct Group { Affine m; float opacity; };

struct DisplayList {
  float width = 0, height = 0, fps = 0;
  uint32_t frame_count = 0, n_groups = 0;
  uint8_t background[4] = {0, 0, 0, 255};
  std::vector<uint8_t> verbs;
  std::vector<float> points;  // x,y pairs
  std::vector<Path> paths;
  std::vector<Stop> stops;
  std::vector<Paint> paints;
  std::vector<Node> nodes;
  std::vector<Group> groups;  // frame-major
  const Group& group(uint32_t frame, uint32_t g) const { return groups[size_t(frame) * n_groups + g]; }
  // Device transform of a draw / clip at a frame and render scale.
  Affine device(uint32_t frame, float scale, uint32_t g, const Affine& local) const {
    return Affine::scale(scale) * group(frame, g).m * local;
  }
};

namespace detail {
struct Cursor {
  const uint8_t* p; size_t n, off = 0;
  void need(size_t k) { if (off + k > n) throw std::runtime_error("pdl: truncated"); }
  uint32_t u32() { need(4); uint32_t v; memcpy(&v, p + off, 4); off += 4; return v; }
  float f32() { need(4); float v; memcpy(&v, p + off, 4); off += 4; return v; }
  void bytes(void* dst, size_t k) { need(k); memcpy(dst, p + off, k); off += k; }
  void align4() { off = (off + 3) & ~size_t(3); }
  Affine aff() { Affine m; m.a = f32(); m.b = f32(); m.c = f32(); m.d = f32(); m.e = f32(); m.f = f32(); return m; }
};
}  // namespace detail

inline DisplayList parse(const uint8_t* data, size_t size) {
  detail::Cursor c{data, size};
  char magic[4]; c.bytes(magic, 4);
  if (memcmp(magic, "PDL1", 4) != 0) throw std::runtime_error("pdl: bad magic");
  if (c.u32() != 1) throw std::runtime_error("pdl: bad version");
  DisplayList d;
  d.width = c.f32(); d.height = c.f32(); d.frame_count = c.u32(); d.fps = c.f32();
  uint32_t nv = c.u32(), np = c.u32(), npath = c.u32(), ns = c.u32(), npaint = c.u32(), nn = c.u32();
  d.n_groups = c.u32(); c.u32(); c.bytes(d.background, 4); c.u32();
  d.verbs.resize(nv); c.bytes(d.verbs.data(), nv); c.align4();
  d.points.resize(size_t(np) * 2); c.bytes(d.points.data(), size_t(np) * 8);
  d.paths.resize(npath);
  for (auto& p : d.paths) { p.verb_start = c.u32(); p.verb_count = c.u32(); p.point_start = c.u32(); p.point_count = c.u32(); for (float& b : p.bbox) b = c.f32(); }
  d.stops.resize(ns);
  for (auto& s : d.stops) { s.offset = c.f32(); c.bytes(s.rgba, 4); }
  d.paints.resize(npaint);
  for (auto& p : d.paints) {
    p.kind = c.u32(); c.bytes(p.rgba, 4); for (float& g : p.geom) g = c.f32(); p.xform = c.aff();
    p.stop_start = c.u32(); p.stop_count = c.u32(); p.spread = c.u32(); p.pad = c.u32();
  }
  d.nodes.resize(nn);
  for (auto& n : d.nodes) {
    size_t start = c.off; n = Node{}; n.type = c.u32();
    if (n.type == Draw) {
      n.path = c.u32(); n.paint = c.u32(); n.fill_rule = c.u32(); n.group = c.u32(); n.local = c.aff();
      n.opacity = c.f32(); n.flags = c.u32(); n.stroke_width = c.f32();
    } else if (n.type == PushLayer) {
      n.group = c.u32(); n.layer_opacity = c.f32(); n.filter = c.u32(); n.sigma = c.f32(); n.dx = c.f32(); n.dy = c.f32();
      c.bytes(n.shadow_rgba, 4); n.clip_path = c.u32(); n.clip_rule = c.u32(); n.clip_local = c.aff();
    } else if (n.type != PopLayer) throw std::runtime_error("pdl: bad node type");
    c.off = start + 64; c.need(0);
  }
  d.groups.resize(size_t(d.frame_count) * d.n_groups);
  for (auto& g : d.groups) { g.m = c.aff(); g.opacity = c.f32(); }
  if (c.off != size) throw std::runtime_error("pdl: size mismatch");
  return d;
}

inline DisplayList load(const std::string& path) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) throw std::runtime_error("pdl: cannot open " + path);
  std::vector<uint8_t> buf; uint8_t tmp[1 << 16]; size_t k;
  while ((k = fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + k);
  fclose(f);
  return parse(buf.data(), buf.size());
}

}  // namespace pdl
