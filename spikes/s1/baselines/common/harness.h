// Shared C++ harness pieces: CLI, layer extents, timing stats, JSON. Used by pdl_blend2d.
// (pdl_vello mirrors the same logic in Rust: src/main.rs.)
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../../common/pdl.h"
#include "s1util.h"

namespace s1 {

struct Options {
  std::string input;
  float scale = 1;        // s
  int k = 1;              // supersampling factor
  int f0 = 0, f1 = -1;    // frame range [f0, f1)
  int threads = -1;       // -1: all cores; 0: synchronous / single thread
  int step = 1;           // frame stride within the range
  int repeat = 1;         // passes over the frame range (all timed after one warm-up frame)
  std::string out_dir;    // write .f32 + .png per frame when set
  std::string prefix = "frame";
  std::string json;       // timings JSON path
  bool quiet = false;
  int layer = -1;         // render only this PUSH_LAYER node, on transparent; also write .b4.f32
};

inline void usage(const char* argv0) {
  fprintf(stderr,
          "usage: %s FILE.pdl [--scale S] [--k K] [--frames A:B] [--step N] [--threads N] [--repeat R]\n"
          "          [--out DIR] [--prefix NAME] [--json PATH] [--quiet] [--layer NODE]\n"
          "  S: 1 = 1080p, 2 = 4K. K: supersampling (render at K*S, box-downsample K x K).\n"
          "  N: -1 all cores (default), 0 single-threaded/synchronous, n threads.\n"
          "  --layer NODE: render only that layer (isolated, on transparent) and also write\n"
          "    NAME_####.b4.f32: alpha at the 4 MSAA positions (the k x k supersample containing each).\n",
          argv0);
  exit(2);
}

inline Options parse_args(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() -> std::string { if (i + 1 >= argc) usage(argv[0]); return argv[++i]; };
    if (a == "--scale") o.scale = std::stof(next());
    else if (a == "--k") o.k = std::stoi(next());
    else if (a == "--frames") { auto v = next(); auto c = v.find(':'); o.f0 = std::stoi(v.substr(0, c)); o.f1 = std::stoi(v.substr(c + 1)); }
    else if (a == "--threads") o.threads = std::stoi(next());
    else if (a == "--repeat") o.repeat = std::stoi(next());
    else if (a == "--step") o.step = std::max(1, std::stoi(next()));
    else if (a == "--out") o.out_dir = next();
    else if (a == "--prefix") o.prefix = next();
    else if (a == "--json") o.json = next();
    else if (a == "--quiet") o.quiet = true;
    else if (a == "--layer") o.layer = std::stoi(next());
    else if (a[0] == '-') usage(argv[0]);
    else o.input = a;
  }
  if (o.input.empty()) usage(argv[0]);
  return o;
}

// Integer device-pixel rectangle [x0, x1) x [y0, y1).
struct IRect {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool empty() const { return x1 <= x0 || y1 <= y0; }
  int w() const { return x1 - x0; }
  int h() const { return y1 - y0; }
  IRect unite(const IRect& o) const {
    if (empty()) return o;
    if (o.empty()) return *this;
    return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
  }
  IRect intersect(const IRect& o) const {
    IRect r{std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)};
    if (r.empty()) return {};
    return r;
  }
  IRect expand(int dx0, int dy0, int dx1, int dy1) const {
    if (empty()) return *this;
    return {x0 - dx0, y0 - dy0, x1 + dx1, y1 + dy1};
  }
  IRect translate(int dx, int dy) const { if (empty()) return *this; return {x0 + dx, y0 + dy, x1 + dx, y1 + dy}; }
};

// Conservative device bbox of a path's control-point bbox under m, plus a 1 px AA margin.
inline IRect device_bbox(const float bb[4], const pdl::Affine& m) {
  float xs[4] = {bb[0], bb[2], bb[0], bb[2]}, ys[4] = {bb[1], bb[1], bb[3], bb[3]};
  float mnx = 1e30f, mny = 1e30f, mxx = -1e30f, mxy = -1e30f;
  for (int i = 0; i < 4; i++) {
    float x = m.a * xs[i] + m.c * ys[i] + m.e, y = m.b * xs[i] + m.d * ys[i] + m.f;
    mnx = std::min(mnx, x); mny = std::min(mny, y); mxx = std::max(mxx, x); mxy = std::max(mxy, y);
  }
  if (!(mnx <= mxx) || !(mny <= mxy)) return {};
  auto cl = [](float v) { return int(std::max(-1e8f, std::min(1e8f, v))); };
  return {cl(std::floor(mnx)) - 1, cl(std::floor(mny)) - 1, cl(std::ceil(mxx)) + 1, cl(std::ceil(mxy)) + 1};
}

inline int blur_radius(float sigma_px) { return sigma_px > 0 ? int(std::ceil(3.0 * sigma_px)) : 0; }

// Layer geometry for one frame: where the layer's pixels can be non-zero after
// filter + clip (`extent`) and the work buffer the content must be rendered into so that the
// filter is exact inside `extent` (`work`). Both clipped to the canvas.
struct LayerBox { IRect extent, work; };

struct Scene {
  const pdl::DisplayList& d;
  std::vector<uint32_t> pop;  // pop[i] = index of the POP matching PUSH i
  float sc;                   // device scale s*k
  IRect canvas;
  explicit Scene(const pdl::DisplayList& dl, float s, int k) : d(dl), sc(s * k) {
    pop.assign(d.nodes.size(), 0);
    std::vector<uint32_t> st;
    for (uint32_t i = 0; i < d.nodes.size(); i++) {
      if (d.nodes[i].type == pdl::PushLayer) st.push_back(i);
      else if (d.nodes[i].type == pdl::PopLayer) { pop[st.back()] = i; st.pop_back(); }
    }
    canvas = {0, 0, int(std::lround(d.width * sc)), int(std::lround(d.height * sc))};
  }
  pdl::Affine device(uint32_t f, uint32_t g, const pdl::Affine& local) const { return d.device(f, sc, g, local); }

  // Device bbox of nodes [i0, i1) at frame f (layers contribute their extent).
  IRect content_bbox(uint32_t f, uint32_t i0, uint32_t i1) const {
    IRect r;
    for (uint32_t i = i0; i < i1; i++) {
      const auto& n = d.nodes[i];
      if (n.type == pdl::Draw) {
        if (n.opacity * d.group(f, n.group).opacity <= 0) continue;
        r = r.unite(device_bbox(d.paths[n.path].bbox, device(f, n.group, n.local)));
      } else if (n.type == pdl::PushLayer) {
        r = r.unite(layer_box(f, i).extent);
        i = pop[i];
      }
    }
    return r;
  }

  LayerBox layer_box(uint32_t f, uint32_t i) const {
    const auto& L = d.nodes[i];
    IRect c = content_bbox(f, i + 1, pop[i]).intersect(canvas.expand(1 << 20, 1 << 20, 1 << 20, 1 << 20));
    int r = 0, ddx = 0, ddy = 0;
    IRect F = c;
    if (L.filter == pdl::Blur) {
      r = blur_radius(L.sigma * sc);
      F = c.expand(r, r, r, r);
    } else if (L.filter == pdl::DropShadow) {
      r = blur_radius(L.sigma * sc);
      float dx = L.dx * sc, dy = L.dy * sc;
      ddx = int(std::ceil(std::fabs(dx))) + 1; ddy = int(std::ceil(std::fabs(dy))) + 1;
      IRect sh = c.expand(r, r, r + 1, r + 1).translate(int(std::floor(dx)), int(std::floor(dy)));
      F = c.unite(sh);
    }
    IRect E = F.intersect(canvas);
    if (L.clip_path != pdl::kNoClip)
      E = E.intersect(device_bbox(d.paths[L.clip_path].bbox, device(f, L.group, L.clip_local)));
    IRect W = E;
    if (L.filter != pdl::None) W = E.expand(r + ddx, r + ddy, r + ddx, r + ddy).intersect(F).intersect(canvas);
    return {E, W};
  }
};

struct FrameTime { int frame; double total, raster, filter, downsample; };

inline double pct(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  double idx = p * (v.size() - 1);
  size_t lo = size_t(std::floor(idx)), hi = size_t(std::ceil(idx));
  return v[lo] + (v[hi] - v[lo]) * (idx - lo);
}

inline void write_json(const Options& o, const char* lib, const char* version, int threads, int w, int h,
                       const std::vector<FrameTime>& t, double setup_ms, const std::string& extra) {
  auto stats = [&](double FrameTime::*m) {
    std::vector<double> v;
    for (auto& x : t) v.push_back(x.*m);
    char b[256];
    snprintf(b, sizeof b, "{\"median\": %.4f, \"p10\": %.4f, \"p90\": %.4f, \"min\": %.4f, \"max\": %.4f, \"mean\": %.4f}",
             pct(v, 0.5), pct(v, 0.1), pct(v, 0.9), pct(v, 0), pct(v, 1),
             v.empty() ? 0.0 : [&] { double s = 0; for (double x : v) s += x; return s / v.size(); }());
    return std::string(b);
  };
  std::string s = "{\n";
  char b[1024];
  snprintf(b, sizeof b,
           "  \"lib\": \"%s\", \"version\": \"%s\", \"input\": \"%s\", \"scale\": %g, \"k\": %d,\n"
           "  \"width\": %d, \"height\": %d, \"render_width\": %d, \"render_height\": %d, \"threads\": %d,\n"
           "  \"frames\": [%d, %d], \"step\": %d, \"repeat\": %d, \"setup_ms\": %.3f, \"peak_rss_mb\": %.1f,\n",
           lib, version, o.input.c_str(), o.scale, o.k, w, h, w * o.k, h * o.k, threads, o.f0, o.f1, o.step, o.repeat,
           setup_ms, s1_peak_rss_mb());
  s += b;
  s += "  \"total_ms\": " + stats(&FrameTime::total) + ",\n";
  s += "  \"raster_ms\": " + stats(&FrameTime::raster) + ",\n";
  s += "  \"filter_ms\": " + stats(&FrameTime::filter) + ",\n";
  s += "  \"downsample_ms\": " + stats(&FrameTime::downsample) + ",\n";
  if (!extra.empty()) s += "  " + extra + ",\n";
  s += "  \"per_frame\": [";
  for (size_t i = 0; i < t.size(); i++) {
    snprintf(b, sizeof b, "%s[%d, %.4f, %.4f, %.4f, %.4f]", i ? ", " : "", t[i].frame, t[i].total, t[i].raster,
             t[i].filter, t[i].downsample);
    s += b;
  }
  s += "],\n  \"per_frame_fields\": [\"frame\", \"total\", \"raster\", \"filter\", \"downsample\"]\n}\n";
  if (o.json.empty()) { if (!o.quiet) fputs(s.c_str(), stdout); return; }
  FILE* f = fopen(o.json.c_str(), "w");
  fputs(s.c_str(), f);
  fclose(f);
}

inline void summary_line(const char* lib, const Options& o, int threads, const std::vector<FrameTime>& t) {
  std::vector<double> tot, fil;
  for (auto& x : t) { tot.push_back(x.total); fil.push_back(x.filter); }
  fprintf(stderr, "%s %s s=%g k=%d threads=%d frames=%zu: total median %.2f ms [p10 %.2f, p90 %.2f], filter median %.2f ms, rss %.0f MB\n",
          lib, o.input.c_str(), o.scale, o.k, threads, t.size(), pct(tot, 0.5), pct(tot, 0.1), pct(tot, 0.9), pct(fil, 0.5),
          s1_peak_rss_mb());
}

}  // namespace s1
