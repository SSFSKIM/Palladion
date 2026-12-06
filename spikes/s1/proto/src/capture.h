// Captured strip buffer: everything the GPU resolve of one frame needs, in one file.
// Layout documented in spikes/s1/publish/README.md.
#pragma once
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "strips.h"

namespace s1 {

struct CapTarget {  // 64 bytes (+ CapTarget2, 32 bytes)
  int32_t x0, y0, x1, y1;
  uint32_t tiles_x, tiles_y, tile_base, out_offset;
  uint32_t depth, filter;
  float sigma_px, dx_px, dy_px;
  float shadow[3];  // rgb premultiplied; alpha is in shadow_a
};
struct CapTarget2 { float shadow_a; uint32_t has_content; uint32_t simple_base, n_simple, complex_base, n_complex, pad[2]; };

inline void write_capture(const std::string& path, const FrameBuffers& fb) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + path);
  auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
  fwrite("S1CAP001", 1, 8, f);
  u32(2);
  u32(uint32_t(fb.width)); u32(uint32_t(fb.height)); u32(uint32_t(fb.mode)); u32(uint32_t(fb.samples));
  u32(uint32_t(fb.mw32)); u32(fb.msaa_bits);
  u32(uint32_t(fb.targets.size())); u32(uint32_t(fb.order.size()));
  u32(uint32_t(fb.cmds.size())); u32(uint32_t(fb.data.size())); u32(uint32_t(fb.paints.size())); u32(uint32_t(fb.ramps.size()));
  u32(fb.pool_words[0]); u32(fb.pool_words[1]); u32(fb.pool_words[2]);
  fwrite(fb.background, 4, 4, f);
  // header so far: 8 + 16*4 + 16 = 88 bytes; then wide-tile width and one zero word = 96
  u32(uint32_t(fb.wide_w)); u32(0);
  for (const Target& t : fb.targets) {
    CapTarget c{t.x0, t.y0, t.x1, t.y1, uint32_t(t.tiles_x), uint32_t(t.tiles_y), t.tile_base, t.out_offset,
                uint32_t(t.depth), t.filter, t.sigma_px, t.dx_px, t.dy_px, {t.shadow[0], t.shadow[1], t.shadow[2]}};
    CapTarget2 c2{t.shadow[3], t.has_content ? 1u : 0u, t.simple_base, t.n_simple, t.complex_base, t.n_complex, {0, 0}};
    fwrite(&c, sizeof c, 1, f); fwrite(&c2, sizeof c2, 1, f);
  }
  for (int o : fb.order) u32(uint32_t(o));
  fwrite(fb.cmds.data(), 4, fb.cmds.size(), f);
  fwrite(fb.data.data(), 4, fb.data.size(), f);
  fwrite(fb.paints.data(), sizeof(GpuPaint), fb.paints.size(), f);
  fwrite(fb.ramps.data(), 4, fb.ramps.size(), f);
  fclose(f);
}

inline FrameBuffers read_capture(const std::string& path) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) throw std::runtime_error("cannot read " + path);
  auto u32 = [&]() { uint32_t v = 0; if (fread(&v, 4, 1, f) != 1) throw std::runtime_error("short capture"); return v; };
  char magic[8];
  if (fread(magic, 1, 8, f) != 8 || memcmp(magic, "S1CAP001", 8)) throw std::runtime_error("bad capture");
  if (u32() != 2) throw std::runtime_error("capture version != 2");
  FrameBuffers fb;
  fb.width = int(u32()); fb.height = int(u32()); fb.mode = Mode(u32()); fb.samples = int(u32());
  fb.mw32 = int(u32()); fb.msaa_bits = u32();
  uint32_t nt = u32(), no = u32(), nc = u32(), nd = u32(), np = u32(), nr = u32();
  fb.pool_words[0] = u32(); fb.pool_words[1] = u32(); fb.pool_words[2] = u32();
  if (fread(fb.background, 4, 4, f) != 4) throw std::runtime_error("short capture");
  fb.wide_w = int(u32()); if (fb.wide_w == 0) fb.wide_w = 64;
  u32();
  fb.targets.resize(nt);
  for (auto& t : fb.targets) {
    CapTarget c; CapTarget2 c2;
    if (fread(&c, sizeof c, 1, f) != 1 || fread(&c2, sizeof c2, 1, f) != 1) throw std::runtime_error("short capture");
    t.x0 = c.x0; t.y0 = c.y0; t.x1 = c.x1; t.y1 = c.y1; t.tiles_x = int(c.tiles_x); t.tiles_y = int(c.tiles_y);
    t.tile_base = c.tile_base; t.out_offset = c.out_offset; t.depth = int(c.depth); t.filter = c.filter;
    t.sigma_px = c.sigma_px; t.dx_px = c.dx_px; t.dy_px = c.dy_px;
    for (int i = 0; i < 3; i++) t.shadow[i] = c.shadow[i];
    t.shadow[3] = c2.shadow_a; t.has_content = c2.has_content != 0;
    t.simple_base = c2.simple_base; t.n_simple = c2.n_simple; t.complex_base = c2.complex_base; t.n_complex = c2.n_complex;
  }
  fb.order.resize(no);
  for (auto& o : fb.order) o = int(u32());
  fb.cmds.resize(nc); fb.data.resize(nd); fb.paints.resize(np); fb.ramps.resize(nr);
  if (fread(fb.cmds.data(), 4, nc, f) != nc || fread(fb.data.data(), 4, nd, f) != nd ||
      fread(fb.paints.data(), sizeof(GpuPaint), np, f) != np || fread(fb.ramps.data(), 4, nr, f) != nr)
    throw std::runtime_error("short capture");
  fclose(f);
  return fb;
}

}  // namespace s1
