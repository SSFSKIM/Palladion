#include "palladion/reference/pdl.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace palladion::reference::pdl {
namespace {

struct Cursor {
  const uint8_t* p;
  size_t n, off = 0;
  void need(size_t k) const {
    if (k > n || off > n - k) throw std::runtime_error("pdl: truncated");
  }
  uint32_t u32() {
    need(4);
    uint32_t v;
    std::memcpy(&v, p + off, 4);
    off += 4;
    return v;
  }
  float f32() {
    need(4);
    float v;
    std::memcpy(&v, p + off, 4);
    off += 4;
    return v;
  }
  void bytes(void* dst, size_t k) {
    need(k);
    std::memcpy(dst, p + off, k);
    off += k;
  }
  Affine aff() {
    Affine m;
    m.a = f32(); m.b = f32(); m.c = f32(); m.d = f32(); m.e = f32(); m.f = f32();
    return m;
  }
};

[[noreturn]] void bad(const std::string& what) { throw std::runtime_error("pdl: " + what); }

}  // namespace

DisplayList parse(const uint8_t* data, size_t size) {
  Cursor c{data, size};
  char magic[4];
  c.bytes(magic, 4);
  if (std::memcmp(magic, "PDL1", 4) != 0) bad("bad magic");
  const auto version = c.u32();
  if (version != 1 && version != 2) bad("unsupported version");
  DisplayList d;
  d.width = c.f32();
  d.height = c.f32();
  d.frame_count = c.u32();
  d.fps = c.f32();
  uint32_t nv = c.u32(), np = c.u32(), npath = c.u32(), ns = c.u32(), npaint = c.u32(), nn = c.u32();
  d.n_groups = c.u32();
  c.u32();
  c.bytes(d.background, 4);
  c.u32();
  if (!(d.width > 0) || !(d.height > 0)) bad("canvas size must be positive");
  if (d.frame_count == 0 || d.n_groups == 0) bad("no frames or no groups");
  if (d.background[3] != 255) bad("background alpha must be 255");
  // Sizes first, so a corrupt count fails before any allocation.
  uint64_t want = 64 + ((uint64_t(nv) + 3) & ~uint64_t(3)) + uint64_t(np) * 8 + uint64_t(npath) * 32 +
                  uint64_t(ns) * 8 + uint64_t(npaint) * 72 + uint64_t(nn) * 64 +
                  uint64_t(d.frame_count) * d.n_groups * 28;
  if (want != size) bad("file size " + std::to_string(size) + " disagrees with the header (" + std::to_string(want) + ")");
  d.verbs.resize(nv);
  c.bytes(d.verbs.data(), nv);
  c.off = (c.off + 3) & ~size_t(3);
  d.points.resize(size_t(np) * 2);
  c.bytes(d.points.data(), size_t(np) * 8);
  d.paths.resize(npath);
  for (auto& p : d.paths) {
    p.verb_start = c.u32(); p.verb_count = c.u32(); p.point_start = c.u32(); p.point_count = c.u32();
    for (float& b : p.bbox) b = c.f32();
    if (uint64_t(p.verb_start) + p.verb_count > nv || uint64_t(p.point_start) + p.point_count > np) bad("path out of range");
  }
  d.stops.resize(ns);
  for (auto& s : d.stops) { s.offset = c.f32(); c.bytes(s.rgba, 4); }
  d.paints.resize(npaint);
  for (auto& p : d.paints) {
    p.kind = c.u32();
    c.bytes(p.rgba, 4);
    for (float& g : p.geom) g = c.f32();
    p.xform = c.aff();
    p.stop_start = c.u32(); p.stop_count = c.u32(); p.spread = c.u32();
    c.u32();
    if (p.kind == FloatSolid && version == 1) bad("float solid requires PDL v2");
    if (p.kind > FloatSolid) bad("bad paint kind");
    if (p.kind == FloatSolid) {
      for (int i = 0; i < 4; ++i)
        if (!(p.geom[i] >= 0 && p.geom[i] <= 1)) bad("float solid channel outside [0, 1]");
    }
    if (uint64_t(p.stop_start) + p.stop_count > ns) bad("paint stops out of range");
  }
  d.nodes.resize(nn);
  int depth = 0;
  for (auto& n : d.nodes) {
    size_t start = c.off;
    n = Node{};
    n.type = c.u32();
    if (n.type == Draw) {
      n.path = c.u32(); n.paint = c.u32(); n.fill_rule = c.u32(); n.group = c.u32(); n.local = c.aff();
      n.opacity = c.f32(); n.flags = c.u32(); n.stroke_width = c.f32();
      if (n.path >= npath || n.paint >= npaint || n.group >= d.n_groups || n.fill_rule > 1) bad("draw out of range");
    } else if (n.type == PushLayer) {
      n.group = c.u32(); n.layer_opacity = c.f32(); n.filter = c.u32(); n.sigma = c.f32(); n.dx = c.f32(); n.dy = c.f32();
      c.bytes(n.shadow_rgba, 4);
      n.clip_path = c.u32(); n.clip_rule = c.u32(); n.clip_local = c.aff();
      if (n.group >= d.n_groups || n.filter > DropShadow || (n.clip_path != kNoClip && n.clip_path >= npath) || n.clip_rule > 1)
        bad("layer out of range");
      ++depth;
    } else if (n.type == PopLayer) {
      if (--depth < 0) bad("unbalanced POP_LAYER");
    } else {
      bad("bad node type");
    }
    c.off = start + 64;
  }
  if (depth != 0) bad("unbalanced PUSH_LAYER");
  d.groups.resize(size_t(d.frame_count) * d.n_groups);
  for (auto& g : d.groups) { g.m = c.aff(); g.opacity = c.f32(); }
  for (const auto& p : d.paths) {  // verbs valid, a current point first, exactly the path's points
    if (p.verb_count && d.verbs[p.verb_start] != MoveTo) bad("a path must begin with MoveTo");
    uint64_t need = 0;
    for (uint32_t v = 0; v < p.verb_count; ++v) {
      uint8_t verb = d.verbs[p.verb_start + v];
      if (verb > Close) bad("bad verb");
      need += verb == QuadTo ? 2 : verb == CubicTo ? 3 : verb == Close ? 0 : 1;
    }
    if (need != p.point_count) bad("path verbs and point count disagree");
  }
  return d;
}

DisplayList load(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) throw std::runtime_error("pdl: cannot open " + path);
  std::vector<uint8_t> buf;
  uint8_t tmp[1 << 16];
  size_t k;
  while ((k = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + k);
  std::fclose(f);
  return parse(buf.data(), buf.size());
}

}  // namespace palladion::reference::pdl
