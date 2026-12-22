#include "palladion/perf/pdl.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace palladion::perf::pdl {
namespace {

using render::tier0::FillRule;

constexpr uint32_t kNoClip = 0xFFFFFFFFu;

struct Cursor {
  std::span<const uint8_t> b;
  size_t off = 0;
  void need(size_t k) const {
    if (k > b.size() - off) throw std::runtime_error("pdl: truncated at byte " + std::to_string(off));
  }
  uint32_t u32() {
    need(4);
    uint32_t v;
    std::memcpy(&v, b.data() + off, 4);
    off += 4;
    return v;
  }
  float f32() {
    uint32_t u = u32();
    float v;
    std::memcpy(&v, &u, 4);
    return v;
  }
  void bytes(void* dst, size_t k) {
    need(k);
    if (k) std::memcpy(dst, b.data() + off, k);  // dst may be an empty vector's null
    off += k;
  }
  curve::Affine aff() {
    curve::Affine m;
    m.a = f32();
    m.b = f32();
    m.c = f32();
    m.d = f32();
    m.e = f32();
    m.f = f32();
    return m;
  }
};

[[noreturn]] void refuse(const std::string& what) { throw std::runtime_error("pdl: " + what); }

bool finite(const curve::Affine& m) {
  for (float v : {m.a, m.b, m.c, m.d, m.e, m.f})
    if (!std::isfinite(v)) return false;
  return true;
}
bool unit(float v) { return v >= 0 && v <= 1; }  // false for NaN

}  // namespace

File parse(std::span<const uint8_t> bytes) {
  Cursor c{bytes};
  char magic[4];
  c.bytes(magic, 4);
  if (std::memcmp(magic, "PDL1", 4) != 0) refuse("bad magic");
  const auto version = c.u32();
  if (version != 1 && version != 2) refuse("unsupported version");
  File f;
  f.width = c.f32();
  f.height = c.f32();
  f.frame_count = c.u32();
  f.fps = c.f32();
  uint32_t n_verbs = c.u32(), n_points = c.u32(), n_paths = c.u32(), n_stops = c.u32(), n_paints = c.u32(),
           n_nodes = c.u32();
  f.n_groups = c.u32();
  c.u32();  // flags
  c.bytes(f.background.data(), 4);
  c.u32();  // reserved
  if (!(f.width > 0 && f.height > 0 && std::isfinite(f.width) && std::isfinite(f.height))) refuse("bad canvas size");
  if (f.frame_count == 0 || f.n_groups == 0) refuse("no frames or no groups");
  if (f.background[3] != 255) refuse("background alpha must be 255");
  // Every section fits in what remains of the file before anything is allocated; each count is
  // checked against the remaining bytes by division, so no product can wrap.
  {
    uint64_t left = bytes.size() - 64;
    auto section = [&](uint64_t count, uint64_t size, const char* what) {
      if (count > left / size) refuse(std::string("the ") + what + " section runs past the end of the file");
      left -= count * size;
    };
    section((uint64_t(n_verbs) + 3) / 4, 4, "verb");
    section(n_points, 8, "point");
    section(n_paths, 32, "path");
    section(n_stops, 8, "stop");
    section(n_paints, 72, "paint");
    section(n_nodes, 64, "node");
    if (f.frame_count > left / 28) refuse("the group section runs past the end of the file");
    section(uint64_t(f.frame_count) * f.n_groups, 28, "group");
    if (left != 0) refuse("the file has " + std::to_string(left) + " bytes after its last section");
  }

  std::vector<uint8_t> verbs(n_verbs);
  c.bytes(verbs.data(), n_verbs);
  c.off = (c.off + 3) & ~size_t(3);
  std::vector<curve::Point> points(n_points);
  for (auto& p : points) {
    p.x = c.f32();
    p.y = c.f32();
  }
  f.paths.reserve(n_paths);
  for (uint32_t i = 0; i < n_paths; ++i) {
    uint32_t vs = c.u32(), vc = c.u32(), ps = c.u32(), pc = c.u32();
    c.off += 16;  // bbox
    if (uint64_t(vs) + vc > n_verbs || uint64_t(ps) + pc > n_points) refuse("path " + std::to_string(i) + " is out of range");
    std::vector<curve::Verb> v(vc);
    for (uint32_t k = 0; k < vc; ++k) {
      if (verbs[vs + k] > 4) refuse("path " + std::to_string(i) + " has an unknown verb");
      v[k] = curve::Verb(verbs[vs + k]);
    }
    try {
      f.paths.push_back(curve::Path::from(v, std::span(points).subspan(ps, pc)));
    } catch (const std::invalid_argument& e) {
      refuse("path " + std::to_string(i) + ": " + e.what());
    }
  }
  c.off += 8ull * n_stops;
  constexpr uint32_t kSolid = 0, kFloatSolid = 3;
  std::vector<uint32_t> kind(n_paints);
  f.solid.resize(n_paints);
  for (uint32_t i = 0; i < n_paints; ++i) {
    kind[i] = c.u32();
    uint8_t rgba[4];
    c.bytes(rgba, 4);
    if (kind[i] == kFloatSolid) {
      if (version != 2) refuse("float solid requires PDL v2");
      for (float& channel : f.solid[i]) {
        channel = c.f32();
        if (!unit(channel)) refuse("float solid channel outside [0, 1]");
      }
      c.off += 48;
    } else {
      for (int j = 0; j < 4; ++j) f.solid[i][j] = rgba[j] / 255.f;
      c.off += 64;  // geometry, gradient transform, stops, spread, pad
    }
  }
  int depth = 0;
  std::vector<std::pair<uint32_t, float>> layers;  // (group, opacity)
  for (uint32_t i = 0; i < n_nodes; ++i) {
    size_t start = c.off;
    uint32_t type = c.u32();
    std::string at = "node " + std::to_string(i);
    if (type == 0) {
      DrawNode d;
      d.node = i;
      d.path = c.u32();
      d.paint = c.u32();
      uint32_t rule = c.u32();
      d.group = c.u32();
      d.local = c.aff();
      d.opacity = c.f32();
      if (d.path >= n_paths || d.paint >= n_paints || d.group >= f.n_groups || rule > 1)
        refuse(at + " refers to a path, paint, group or fill rule that does not exist");
      if (kind[d.paint] != kSolid && kind[d.paint] != kFloatSolid)
        refuse(at + " draws with a gradient paint, which Tier 0 renders from C2 on");
      if (!finite(d.local) || !unit(d.opacity)) refuse(at + " has a non-finite transform or an opacity outside [0, 1]");
      d.rule = rule ? FillRule::EvenOdd : FillRule::NonZero;
      f.draws.push_back(d);
    } else if (type == 1) {
      uint32_t group = c.u32();
      float opacity = c.f32();
      uint32_t filter = c.u32();
      c.off += 16;  // sigma, dx, dy, shadow colour
      uint32_t clip = c.u32();
      if (group >= f.n_groups) refuse(at + " refers to a group that does not exist");
      if (filter != 0) refuse(at + " is a layer with a filter (blur or drop shadow), which Tier 0 renders from C2 on");
      if (clip != kNoClip) refuse(at + " is a layer with a clip, which Tier 0 renders from C2 on");
      layers.push_back({group, opacity});
      ++depth;
    } else if (type == 2) {
      if (--depth < 0) refuse(at + " pops a layer that was not pushed");
    } else {
      refuse(at + " has an unknown type");
    }
    c.off = start + 64;
  }
  if (depth != 0) refuse("a layer is not popped");
  f.groups.resize(size_t(f.frame_count) * f.n_groups);
  for (size_t i = 0; i < f.groups.size(); ++i) {
    f.groups[i].m = c.aff();
    f.groups[i].opacity = c.f32();
    if (!finite(f.groups[i].m) || !unit(f.groups[i].opacity))
      refuse("group record " + std::to_string(i) + " has a non-finite transform or an opacity outside [0, 1]");
  }
  // A layer is an isolation group: an identity only at opacity 1.
  for (auto [group, opacity] : layers)
    for (uint32_t fr = 0; fr < f.frame_count; ++fr)
      if (opacity * f.groups[size_t(fr) * f.n_groups + group].opacity != 1.f)
        refuse("a layer has opacity below 1 at frame " + std::to_string(fr) +
               "; Tier 0 renders one isolation group in C1, the overlay itself");
  f.layers = layers.size();
  return f;
}

File read(const std::string& path) {
  FILE* fp = std::fopen(path.c_str(), "rb");
  if (!fp) throw std::runtime_error("pdl: cannot open " + path);
  std::vector<uint8_t> buf;
  uint8_t tmp[1 << 16];
  size_t k;
  while ((k = std::fread(tmp, 1, sizeof tmp, fp)) > 0) buf.insert(buf.end(), tmp, tmp + k);
  bool bad = std::ferror(fp);
  std::fclose(fp);
  if (bad) throw std::runtime_error("pdl: cannot read " + path);
  return parse(buf);
}

namespace {
int frame_pixels(float units, float scale) {
  if (!(scale > 0) || !std::isfinite(scale)) refuse("render scale must be positive and finite");
  double px = std::ceil(double(units) * scale - 1e-6);
  if (!(px >= 1 && px <= double(kMaxFramePixels)))
    refuse("a frame of " + std::to_string(px) + " pixels is outside 1 to " + std::to_string(kMaxFramePixels));
  return int(px);
}
}  // namespace

int frame_width(const File& f, float scale) { return frame_pixels(f.width, scale); }
int frame_height(const File& f, float scale) { return frame_pixels(f.height, scale); }

render::tier0::DisplayList frame(const File& f, uint32_t fr, float scale) {
  if (fr >= f.frame_count) throw std::out_of_range("pdl: no frame " + std::to_string(fr));
  render::tier0::DisplayList dl;
  dl.width = frame_width(f, scale);
  dl.height = frame_height(f, scale);
  dl.draws.reserve(f.draws.size());
  const Group* g = &f.groups[size_t(fr) * f.n_groups];
  for (const DrawNode& d : f.draws) {
    render::tier0::Draw out;
    out.path = &f.paths[d.path];
    out.transform = curve::Affine::scale(scale) * g[d.group].m * d.local;
    const auto& rgba = f.solid[d.paint];
    float a = rgba[3] * (d.opacity * g[d.group].opacity);
    out.color = {rgba[0] * a, rgba[1] * a, rgba[2] * a, a};
    out.rule = d.rule;
    out.entity = d.node + 1;
    dl.draws.push_back(out);
  }
  return dl;
}

std::array<float, 4> background(const File& f) {
  return {float(f.background[0]) / 255.f, float(f.background[1]) / 255.f, float(f.background[2]) / 255.f, 1.f};
}

}  // namespace palladion::perf::pdl
