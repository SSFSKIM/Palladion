// tier0n-g2-diff: how far G2's pixels are from production's, and why (diag.h). CPU only.
//
//   tier0n-g2-diff attr FILE.pdl [--frames LIST|all | --every N] [--scales 1,2] [--threads N]
//       Per frame and scale one JSON line: pixels differing from production, the histogram in codes, and every
//       differing pixel's causes (the steps of diag.h's chain that changed it): exclusive (one cause, or several),
//       by the dominant step, by involvement, by combination; the classes of the differing pixels; the worst pixel;
//       the two checks (the diagnostic's V0 against the real model, its replica of production's resolve against the
//       oracle's mirror). A summary line per scale closes.
//   tier0n-g2-diff pixel FILE.pdl FRAME SCALE X Y [--threads N] [--tolerance PX] [--ss N]
//       One pixel: each side's class and draws, the chain's values, and the box-filtered exact value (the reference
//       harness's exact-area renderer over that pixel, `--tolerance` px chords, default 1e-5) with each render's
//       distance from it in codes; `--ss N` adds a binary64 N x N point-sampled estimate of the same pixel from the
//       renderer's own flattened paths (a cross-check of the exact value).
//   tier0n-g2-diff truth FILE.pdl FRAME SCALE [--tolerance PX] [--threads N]
//       Both renders against the exact-area image of the whole frame (pld-exact's renderer, default 1e-3 px chords):
//       RMS and maxima in codes over every pixel, and over the differing pixels by dominant cause which render is
//       nearer the exact value.
//   tier0n-g2-diff render FILE.pdl FRAME SCALE OUT [--grid F] [--threads N]
//       G2's RGBA8 frame at a snap grid of 2^-F px (the FD15 shim's command form, as tier0n-g2-model render).
//   Every command takes --grid F (8..12; 8 is G2's function, checked against the real model) and --oracle 0|1 (the
//   FXP oracle at the same grid, default on for F <= 10, which FxpBuilder takes); each waits before every frame
//   while the one-minute load is 30 or above.
//   tier0n-g2-diff view FILE.pdl FRAME SCALE OUTDIR [--gain G] [--crops N] [--crop-size S] [--zoom Z] [--threads N]
//       PNGs for looking: production's frame, G2's, |G2 - production| per channel times G, a map of each differing
//       pixel's dominant cause, and Z x nearest-neighbour crops (production | G2 | difference) around the N worst
//       pixels; a JSON of the frame's figures. Images never enter the repository.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "diag.h"
#include "model.h"
#include "palladion/curve/flatten.h"
#include "palladion/perf/pdl.h"
#include "palladion/reference/exact.h"
#include "palladion/reference/image.h"
#include "palladion/reference/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "tier0n/fxp.h"
#include "tier0n/judge.h"

namespace pdl = palladion::perf::pdl;
namespace ref = palladion::reference;
namespace jd = tier0n::judge;
namespace gd = tier0n::g2diff;
namespace g2 = tier0n::g2;
namespace t0 = palladion::render::tier0;
namespace curve = palladion::curve;

namespace {

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) out.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return out;
}

struct Opts {
  std::vector<std::string> pos;
  std::map<std::string, std::string> kv;
};
Opts parse(int argc, char** argv, int from) {
  Opts o;
  for (int i = from; i < argc; ++i) {
    std::string a = argv[i];
    if (a.rfind("--", 0) == 0) {
      if (i + 1 >= argc) throw std::runtime_error(a + " needs a value");
      o.kv[a] = argv[++i];
    } else {
      o.pos.push_back(a);
    }
  }
  return o;
}
std::string get(const Opts& o, const std::string& k, const std::string& def) {
  auto it = o.kv.find(k);
  return it == o.kv.end() ? def : it->second;
}
std::vector<uint32_t> frames_of(const Opts& o, const pdl::File& f) {
  std::vector<uint32_t> out;
  if (o.kv.count("--every")) {
    const uint32_t n = uint32_t(std::stoul(o.kv.at("--every")));
    for (uint32_t i = 0; i < f.frame_count; i += n) out.push_back(i);
    return out;
  }
  const std::string s = get(o, "--frames", "0");
  if (s == "all") {
    for (uint32_t i = 0; i < f.frame_count; ++i) out.push_back(i);
    return out;
  }
  for (const std::string& t : split(s)) out.push_back(uint32_t(std::stoul(t)));
  return out;
}

// ------------------------------------------------------------------ the load rule
// The MacBook's rule (CLAUDE.md, the coordinator's brief): start a run only below a one-minute load of 30. Checked
// before every frame; waits while it is 30 or above.
void wait_load() {
  for (;;) {
    double l[1] = {0};
    if (getloadavg(l, 1) != 1 || l[0] < 30.0) return;
    std::fprintf(stderr, "tier0n-g2-diff: one-minute load %.1f, waiting\n", l[0]);
    std::this_thread::sleep_for(std::chrono::seconds(30));
  }
}

// ------------------------------------------------------------------ one frame through the four functions
struct Frame {
  t0::DisplayList dl;
  gd::Background bg{};
  t0::StripBuffer sp, sx;
  std::vector<uint8_t> rp, rx;  // production's and the oracle's RGBA8 (the judge's composite)
  std::vector<float> bp, bx;    // their b_s
  g2::Output g;                 // G2's real model (grid 8 only)
  gd::Output d;                 // the diagnostic
  int grid = 8;
  bool oracle = true;
  uint64_t g2_mismatch = 0;     // pixels where the diagnostic's V0 != the real model (grid 8)
  uint64_t bs_model_mismatch = 0;  // pixels where its b_s != the real model's (grid 8)
  uint64_t bs_prod = 0, bs_oracle = 0;  // pixels whose b_s differs from production's, from the oracle's (bits)
};

// The snap grid of the real model this build links (g2/src/model.h): 2^-kModelGrid px.
const int kModelGrid = std::countr_zero(uint64_t(g2::kGrid));

struct RunOpts {
  int grid = 8;
  bool oracle = true;  // the FXP oracle at the same grid (FxpBuilder takes F <= 10)
};
RunOpts run_opts(const std::map<std::string, std::string>& kv) {
  RunOpts r;
  auto it = kv.find("--grid");
  if (it != kv.end()) r.grid = std::stoi(it->second);
  if (r.grid < 8 || r.grid > 12) throw std::runtime_error("--grid takes 8..12");
  it = kv.find("--oracle");
  r.oracle = it == kv.end() ? r.grid <= 10 : it->second != "0";
  if (r.oracle && r.grid > 10) throw std::runtime_error("the FXP oracle takes a grid of at most 2^-10 (--oracle 0)");
  return r;
}

void run_frame(const pdl::File& f, uint32_t frame, float scale, t0::ThreadPool& pool, Frame& fr, const RunOpts& ro,
               int dbg_x = -1, int dbg_y = -1, gd::PixelDebug* dbg = nullptr) {
  wait_load();
  fr.grid = ro.grid, fr.oracle = ro.oracle;
  fr.dl = pdl::frame(f, frame, scale);
  const auto bgf = pdl::background(f);
  for (int k = 0; k < 4; ++k) fr.bg[size_t(k)] = bgf[size_t(k)];
  const t0::Config cfg{t0::Mode::Hybrid64, 64, nullptr, t0::kFlattenTolerance};
  {
    t0::StripBuilder b(pool);
    b.build(fr.dl, cfg, fr.sp);
    t0::Overlay ov;
    t0::resolve(fr.sp, pool, ov);
    jd::composite(ov, bgf, fr.rp);
    fr.bp = std::move(ov.alpha_at);
  }
  if (ro.oracle) {
    tier0n::fxp::FxpBuilder b(pool);
    b.build(fr.dl, cfg, fr.sx, ro.grid, true);  // the judge's FXP oracle (judge.cpp: float setup) at this grid
    t0::Overlay ov;
    t0::resolve(fr.sx, pool, ov);
    jd::composite(ov, bgf, fr.rx);
    fr.bx = std::move(ov.alpha_at);
  }
  if (ro.grid == kModelGrid) {  // the real model's own grid: the diagnostic must equal it
    g2::Model m(pool);
    m.render(fr.dl, bgf, fr.g, nullptr);
  }
  gd::Diag dg(pool);
  dg.grid(ro.grid);
  if (dbg_x >= 0) dg.debug_pixel(dbg_x, dbg_y);
  const gd::Inputs in{ro.oracle ? &fr.sx : nullptr, &fr.sp, ro.oracle ? fr.rx.data() : nullptr, fr.rp.data()};
  dg.render(fr.dl, fr.bg, in, fr.d);
  if (dbg) *dbg = dg.debug();
  fr.g2_mismatch = fr.bs_model_mismatch = fr.bs_prod = fr.bs_oracle = 0;
  const size_t n = size_t(fr.d.width) * size_t(fr.d.height);
  for (size_t p = 0; p < n; ++p) {
    if (ro.grid == kModelGrid) {
      fr.g2_mismatch += std::memcmp(&fr.d.g2[4 * p], &fr.g.rgba8[4 * p], 4) != 0;
      fr.bs_model_mismatch += std::memcmp(&fr.d.bs[4 * p], &fr.g.bs[4 * p], 16) != 0;
    }
    fr.bs_prod += std::memcmp(&fr.d.bs[4 * p], &fr.bp[4 * p], 16) != 0;
    if (ro.oracle) fr.bs_oracle += std::memcmp(&fr.d.bs[4 * p], &fr.bx[4 * p], 16) != 0;
  }
}

// ------------------------------------------------------------------ the tables
// Causes as the report names them: the two merge steps are one cause.
enum Label : int { LMerge, LComplexity, LComposite, LPrecision, LRule, LArea, LEdge, LDraws, NL };
const char* kLabel[NL] = {"merge", "complexity", "composite", "precision", "rule", "area", "edge", "draws"};
constexpr int kStepLabel[gd::kSteps] = {LMerge, LComplexity, LComposite, LPrecision, LRule, LArea, LEdge, LMerge, LDraws};
constexpr int NB = 5;
int bucket(int d) { return d <= 1 ? 0 : d == 2 ? 1 : d <= 5 ? 2 : d <= 13 ? 3 : 4; }

uint16_t labels_of(uint16_t steps) {
  uint16_t m = 0;
  for (int s = 0; s < gd::kSteps; ++s)
    if ((steps >> s) & 1) m |= uint16_t(1u << kStepLabel[s]);
  return m;
}
std::string label_set(uint16_t m) {
  std::string s;
  for (int l = 0; l < NL; ++l)
    if ((m >> l) & 1) s += (s.empty() ? "" : "+") + std::string(kLabel[l]);
  return s.empty() ? "none" : s;
}

struct Worst {
  int d = -1;
  uint32_t frame = 0;
  int x = -1, y = -1;
  uint16_t causes = 0;
  uint8_t dom = 255, cls = 0;
};

struct Agg {
  uint64_t frames = 0, pixels = 0, differing = 0;
  uint64_t by_code[256] = {};
  uint64_t buckets[NB] = {};
  uint64_t excl[NL + 1][NB] = {};  // one cause, or (NL) more than one
  uint64_t dom[NL][NB] = {};       // by the dominant step's cause
  uint64_t inv[NL][NB] = {};       // every pixel the cause takes part in
  std::map<uint16_t, std::array<uint64_t, NB>> combos;
  uint64_t cls[4][NB] = {};  // differing pixels by (G2 complex, production complex)
  uint64_t xp_by_code[256] = {};  // the FXP oracle against production (the edge rule under one resolve)
  uint64_t merged_x = 0, merged_g = 0, merged_p = 0;  // differing pixels whose fragments merged on that side
  uint64_t g2_mismatch = 0, replica_mismatch = 0, bs_model_mismatch = 0, bs_prod = 0, bs_oracle = 0;
  uint64_t lane_edges = 0, lane_long = 0;
  Worst worst, worst_edge;  // the largest difference; the largest among pixels the edge step moved

  void add_frame(const Frame& fr, uint32_t frame) {
    ++frames;
    g2_mismatch += fr.g2_mismatch;
    replica_mismatch += fr.d.replica_mismatch;
    bs_model_mismatch += fr.bs_model_mismatch, bs_prod += fr.bs_prod, bs_oracle += fr.bs_oracle;
    lane_edges += fr.d.lane_edges, lane_long += fr.d.lane_long;
    const gd::Output& o = fr.d;
    const size_t n = size_t(o.width) * size_t(o.height);
    pixels += n;
    for (size_t p = 0; p < n; ++p) {
      ++xp_by_code[o.dx[p]];
      const int d = o.d[p];
      ++by_code[d];
      if (d == 0) continue;
      ++differing;
      const int b = bucket(d);
      ++buckets[b];
      const uint16_t lm = labels_of(o.causes[p]);
      const int nl = std::popcount(lm);
      if (nl == 1) ++excl[std::countr_zero(lm)][b];
      else ++excl[NL][b];
      if (nl == 0) throw std::logic_error("a differing pixel with no cause (the chain does not end on production's)");
      ++dom[kStepLabel[o.dom[p]]][b];
      for (int l = 0; l < NL; ++l)
        if ((lm >> l) & 1) ++inv[l][b];
      if (nl > 1) {
        auto& c = combos[lm];
        ++c[size_t(b)];
      }
      ++cls[(o.cls[p] & 1) | ((o.cls[p] >> 1) & 2)][b];
      merged_g += (o.cls[p] >> 3) & 1, merged_x += (o.cls[p] >> 4) & 1, merged_p += (o.cls[p] >> 5) & 1;
      const Worst here{d, frame, int(p % size_t(o.width)), int(p / size_t(o.width)), o.causes[p], o.dom[p], o.cls[p]};
      if (d > worst.d) worst = here;
      if (((o.causes[p] >> gd::kEdge) & 1) && d > worst_edge.d) worst_edge = here;
    }
  }
};

std::string arr(const uint64_t* v, int n) {
  std::string s = "[";
  for (int i = 0; i < n; ++i) s += (i ? "," : "") + std::to_string(v[i]);
  return s + "]";
}

std::string to_json(const std::string& key, const Agg& a) {
  std::string s = "{\"key\":\"" + key + "\",\"frames\":" + std::to_string(a.frames) + ",\"pixels\":" +
                  std::to_string(a.pixels) + ",\"differing\":" + std::to_string(a.differing);
  char b[64];
  std::snprintf(b, sizeof b, ",\"share\":%.4e", a.pixels ? double(a.differing) / double(a.pixels) : 0.0);
  s += b;
  s += ",\"buckets\":" + arr(a.buckets, NB);
  s += ",\"by_code\":{";
  bool first = true;
  for (int k = 1; k < 256; ++k)
    if (a.by_code[k]) s += (first ? "" : ",") + ("\"" + std::to_string(k) + "\":" + std::to_string(a.by_code[k])), first = false;
  s += "}";
  for (auto [name, tab, rows] : {std::tuple{"exclusive", &a.excl[0][0], int(NL) + 1}, std::tuple{"dominant", &a.dom[0][0], int(NL)},
                                 std::tuple{"involved", &a.inv[0][0], int(NL)}}) {
    s += ",\"" + std::string(name) + "\":{";
    for (int l = 0; l < rows; ++l)
      s += (l ? "," : "") + ("\"" + std::string(l < NL ? kLabel[l] : "several") + "\":" + arr(tab + l * NB, NB));
    s += "}";
  }
  s += ",\"combos\":{";
  first = true;
  for (const auto& [m, c] : a.combos)
    s += (first ? "" : ",") + ("\"" + label_set(m) + "\":" + arr(c.data(), NB)), first = false;
  s += "}";
  s += ",\"classes\":{\"simple/simple\":" + arr(a.cls[0], NB) + ",\"g2c/simple\":" + arr(a.cls[1], NB) +
       ",\"simple/prodc\":" + arr(a.cls[2], NB) + ",\"g2c/prodc\":" + arr(a.cls[3], NB) + "}";
  {
    uint64_t xb[NB] = {}, xd = 0;
    int xm = 0;
    for (int k = 1; k < 256; ++k)
      if (a.xp_by_code[k]) xb[bucket(k)] += a.xp_by_code[k], xd += a.xp_by_code[k], xm = k;
    s += ",\"oracle_vs_prod\":{\"differing\":" + std::to_string(xd) + ",\"buckets\":" + arr(xb, NB) +
         ",\"max\":" + std::to_string(xm) + "}";
  }
  s += ",\"merged\":{\"g2\":" + std::to_string(a.merged_g) + ",\"oracle\":" + std::to_string(a.merged_x) +
       ",\"prod\":" + std::to_string(a.merged_p) + "}";
  s += ",\"checks\":{\"g2_mismatch\":" + std::to_string(a.g2_mismatch) + ",\"replica_mismatch\":" +
       std::to_string(a.replica_mismatch) + "}";
  s += ",\"bs\":{\"vs_model\":" + std::to_string(a.bs_model_mismatch) + ",\"vs_prod\":" + std::to_string(a.bs_prod) +
       ",\"vs_oracle\":" + std::to_string(a.bs_oracle) + "}";
  s += ",\"lanes\":{\"edge_tests\":" + std::to_string(a.lane_edges) + ",\"too_long\":" + std::to_string(a.lane_long) + "}";
  for (auto [name, wp] : {std::pair{"worst", &a.worst}, std::pair{"worst_edge", &a.worst_edge}}) {
    const Worst& w = *wp;
    s += ",\"" + std::string(name) + "\":{\"d\":" + std::to_string(w.d) + ",\"frame\":" + std::to_string(w.frame) +
         ",\"x\":" + std::to_string(w.x) + ",\"y\":" + std::to_string(w.y) + ",\"causes\":\"" +
         label_set(labels_of(w.causes)) + "\",\"dominant\":\"" +
         std::string(w.dom < gd::kSteps ? gd::step_name(w.dom) : "none") + "\",\"cls\":" + std::to_string(w.cls) + "}";
  }
  return s + "}";
}

int cmd_attr(const Opts& o) {
  if (o.pos.size() != 1) throw std::runtime_error("attr FILE.pdl [--frames LIST|all | --every N] [--scales 1,2]");
  const pdl::File f = pdl::read(o.pos[0]);
  const std::vector<uint32_t> frames = frames_of(o, f);
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "4")));
  const RunOpts ro = run_opts(o.kv);
  std::string name = o.pos[0].substr(o.pos[0].find_last_of('/') + 1) + (ro.grid == 8 ? "" : "@g" + std::to_string(ro.grid));
  for (const std::string& st : split(get(o, "--scales", "1"))) {
    const float scale = std::stof(st);
    Agg sum;
    for (uint32_t fi : frames) {
      Frame fr;
      run_frame(f, fi, scale, pool, fr, ro);
      Agg one;
      one.add_frame(fr, fi);
      sum.add_frame(fr, fi);
      std::printf("%s\n", to_json(name + " f" + std::to_string(fi) + " s" + st, one).c_str());
      std::fflush(stdout);
    }
    std::printf("%s\n", to_json(name + " all s" + st, sum).c_str());
    std::fflush(stdout);
  }
  return 0;
}

// ------------------------------------------------------------------ one pixel
const char* kind_name(int k) { return k == 1 ? "solid" : k == 2 ? "uniform" : k == 3 ? "analytic" : k == 4 ? "mask" : "?"; }
const char* op_name(int op) { return op == t0::kOpFill ? "FILL" : op == t0::kOpMask ? "MASK" : op == t0::kOpAlpha ? "ALPHA" : "?"; }

// The pixel's box-filtered value by point sampling in binary64: N x N stratified points (cell centres), each draw's
// winding at the point from its path flattened in float by production's flatten at a fine tolerance (the
// renderer's own transform and path), then composited in paint order (premultiplied source-over, sRGB-encoded) over
// the background. A cross-check of the exact-area value; its error is the flatten tolerance and 1/N^2 per edge.
std::array<double, 4> supersample(const t0::DisplayList& dl, const gd::Background& bg, int px, int py, int N) {
  struct E {
    double x0, y0, x1, y1;
  };
  std::vector<std::vector<E>> es(dl.draws.size());
  std::vector<int> rules(dl.draws.size());
  const curve::Bounds view{float(px - 2), float(py - 2), float(px + 3), float(py + 3)};
  for (size_t d = 0; d < dl.draws.size(); ++d) {
    const t0::Draw& dr = dl.draws[d];
    if (dr.color[3] == 0 || !dr.path || dr.path->empty()) continue;
    std::vector<curve::Segment> segs;
    curve::Bounds bb;
    curve::flatten(*dr.path, dr.transform, 1e-4f, segs, {&bb, &view, nullptr});
    if (!(bb.x1 >= px - 1 && bb.x0 <= px + 2 && bb.y1 >= py - 1 && bb.y0 <= py + 2)) continue;
    for (const auto& s : segs) es[d].push_back({s.x0, s.y0, s.x1, s.y1});
    rules[d] = dr.rule == t0::FillRule::EvenOdd ? 1 : 0;
  }
  std::array<double, 4> acc{0, 0, 0, 0};
  for (int j = 0; j < N; ++j)
    for (int i = 0; i < N; ++i) {
      const double x = px + (i + 0.5) / N, y = py + (j + 0.5) / N;
      double c[4] = {bg[0], bg[1], bg[2], bg[3]};
      for (size_t d = 0; d < dl.draws.size(); ++d) {
        if (es[d].empty()) continue;
        long w = 0;
        for (const E& e : es[d]) {
          if ((e.y0 <= y) == (e.y1 <= y)) continue;
          const double xc = e.x0 + (y - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0);
          if (xc < x) w += e.y1 > e.y0 ? 1 : -1;
        }
        const bool in = rules[d] ? (w & 1) != 0 : w != 0;
        if (!in) continue;
        const auto& col = dl.draws[d].color;
        const double k = 1.0 - double(col[3]);
        for (int q = 0; q < 4; ++q) c[q] = double(col[size_t(q)]) + k * c[q];
      }
      for (int q = 0; q < 4; ++q) acc[size_t(q)] += c[q];
    }
  for (double& v : acc) v /= double(N) * double(N);
  return acc;
}

int cmd_pixel(const Opts& o) {
  if (o.pos.size() != 5) throw std::runtime_error("pixel FILE.pdl FRAME SCALE X Y");
  const pdl::File f = pdl::read(o.pos[0]);
  const uint32_t frame = uint32_t(std::stoul(o.pos[1]));
  const float scale = std::stof(o.pos[2]);
  const int x = std::stoi(o.pos[3]), y = std::stoi(o.pos[4]);
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "4")));
  Frame fr;
  gd::PixelDebug dbg;
  run_frame(f, frame, scale, pool, fr, run_opts(o.kv), x, y, &dbg);
  const size_t p = size_t(y) * size_t(fr.d.width) + size_t(x);
  std::printf("pixel %s f%u s%s (%d, %d): d = %d codes, causes %s, dominant %s\n", o.pos[0].c_str(), frame,
              o.pos[2].c_str(), x, y, fr.d.d[p], label_set(labels_of(fr.d.causes[p])).c_str(),
              fr.d.dom[p] < gd::kSteps ? gd::step_name(fr.d.dom[p]) : "none");
  std::printf("classes: G2 %s, FXP oracle %s, production %s; fragments merged: G2 %d, oracle %d, production %d\n",
              dbg.cg ? "complex (per pixel)" : "simple", dbg.cx ? "complex (4x4 tile)" : "simple",
              dbg.cp ? "complex (4x4 tile)" : "simple", int(dbg.g_over), int(dbg.x_over),
              int((fr.d.cls[size_t(y) * size_t(fr.d.width) + size_t(x)] >> 5) & 1));
  auto paint = [&](uint32_t d) {
    const auto& c = fr.dl.draws[d].color;
    char b[160];
    std::snprintf(b, sizeof b, "draw %u (entity %u) rgba(premul) %.4f %.4f %.4f a=%.4f%s", d, fr.dl.draws[d].entity, c[0],
                  c[1], c[2], c[3], fr.dl.draws[d].rule == t0::FillRule::EvenOdd ? " evenodd" : "");
    return std::string(b);
  };
  std::printf("G2's draws from the cut (paint order):\n");
  for (const gd::GEntry& g : dbg.g) {
    std::printf("  %s: %s%s, kind-if-simple %s, cov %.5f, winding-integral %.5f, mask %d/64\n", paint(g.draw).c_str(),
                g.edged ? "edged" : "solid", g.touch ? " touching" : "", kind_name(g.kind), g.cov / 65536.0,
                g.a16 / 65536.0, std::popcount(g.mask));
  }
  for (auto [name, prog] : {std::pair{"FXP oracle", &dbg.xp}, std::pair{"production", &dbg.pp}}) {
    std::printf("%s's commands:\n", name);
    for (const gd::Cmd& c : prog->cmds)
      std::printf("  %s: %s cov %s\n", paint(c.draw).c_str(), op_name(c.op),
                  c.op == t0::kOpMask    ? (std::to_string(std::popcount(c.mask)) + "/64").c_str()
                  : c.op == t0::kOpAlpha ? (std::to_string(c.cov255) + "/255").c_str()
                                         : "1");
  }
  static const char* vn[10] = {"V0 G2",   "V1 merge(G2)", "V2 complexity", "V3 composite",  "V4 precision",
                               "V5 rule", "V6 area",      "V7 edge",       "V8 merge(prod)", "V9 production"};
  for (int k = 0; k < 10; ++k)
    std::printf("  %-18s %3d %3d %3d %3d\n", vn[k], dbg.v[size_t(k)][0], dbg.v[size_t(k)][1], dbg.v[size_t(k)][2],
                dbg.v[size_t(k)][3]);
  // the truth
  const double tol = std::stod(get(o, "--tolerance", "1e-5"));
  const ref::pdl::DisplayList rdl = ref::pdl::load(o.pos[0]);
  ref::ExactOptions eo;
  eo.flatten_tolerance_px = tol;
  eo.threads = 1;
  const ref::RgbaImage ex = ref::render_exact(rdl, frame, scale, eo, ref::PixelRect{x, y, x + 1, y + 1});
  double t[4];
  for (int k = 0; k < 4; ++k) t[k] = double(ex.px[size_t(k)]);
  auto dist = [&](const gd::RGBA8& v) {
    double m = 0;
    for (int k = 0; k < 3; ++k) m = std::max(m, std::fabs(double(v[size_t(k)]) - 255.0 * t[k]));
    return m;
  };
  std::printf("  %-18s %3d %3d %3d %3d\n", "FXP oracle", dbg.vx[0], dbg.vx[1], dbg.vx[2], dbg.vx[3]);
  std::printf("  %-18s %3d %3d %3d %3d\n", "oracle, no merge", dbg.x64[0], dbg.x64[1], dbg.x64[2], dbg.x64[3]);
  std::printf("  %-18s %3d %3d %3d %3d\n", "prod, no merge", dbg.p64[0], dbg.p64[1], dbg.p64[2], dbg.p64[3]);
  std::printf("exact (pld-exact over the pixel, %.0e px chords): %.3f %.3f %.3f %.3f codes\n", tol, 255 * t[0],
              255 * t[1], 255 * t[2], 255 * t[3]);
  std::printf("distance from exact (largest of r, g, b, codes): G2 %.3f, FXP oracle %.3f, production %.3f; "
              "without the merge: G2 %.3f, oracle %.3f, production %.3f\n",
              dist(dbg.v[0]), dist(dbg.vx), dist(dbg.v[9]), dist(dbg.v[1]), dist(dbg.x64), dist(dbg.p64));
  for (int k = 0; k < 3; ++k)
    std::printf("  channel %d: exact %.3f, G2 %d (%+.3f), oracle %d (%+.3f), production %d (%+.3f)\n", k, 255 * t[k],
                dbg.v[0][size_t(k)], dbg.v[0][size_t(k)] - 255 * t[k], dbg.vx[size_t(k)],
                dbg.vx[size_t(k)] - 255 * t[k], dbg.v[9][size_t(k)], dbg.v[9][size_t(k)] - 255 * t[k]);
  const int ss = std::stoi(get(o, "--ss", "0"));
  if (ss > 0) {
    const auto s = supersample(fr.dl, fr.bg, x, y, ss);
    std::printf("supersampled (%d x %d, binary64, renderer's paths at 1e-4 px): %.3f %.3f %.3f %.3f codes\n", ss, ss,
                255 * s[0], 255 * s[1], 255 * s[2], 255 * s[3]);
  }
  std::printf("checks: diagnostic V0 vs real model %llu px, replica vs oracle %llu px\n",
              (unsigned long long)fr.g2_mismatch, (unsigned long long)fr.d.replica_mismatch);
  return 0;
}

// ------------------------------------------------------------------ against the exact image, every pixel
// Each render's distance from the box-filtered exact value (the reference harness's exact-area renderer over the
// whole frame): per pixel the largest of |render - 255 exact| over r, g, b, in codes. Over all pixels: the RMS and
// the share beyond half a code and beyond one code; over the differing pixels, by dominant cause: which render is
// nearer, and the mean distances.
int cmd_truth(const Opts& o) {
  if (o.pos.size() != 3) throw std::runtime_error("truth FILE.pdl FRAME SCALE [--tolerance PX]");
  const pdl::File f = pdl::read(o.pos[0]);
  const uint32_t frame = uint32_t(std::stoul(o.pos[1]));
  const float scale = std::stof(o.pos[2]);
  const int threads = std::stoi(get(o, "--threads", "4"));
  t0::ThreadPool pool(threads);
  Frame fr;
  const RunOpts ro = run_opts(o.kv);
  run_frame(f, frame, scale, pool, fr, ro);
  const ref::pdl::DisplayList rdl = ref::pdl::load(o.pos[0]);
  ref::ExactOptions eo;
  eo.flatten_tolerance_px = std::stod(get(o, "--tolerance", "1e-3"));
  eo.threads = threads;
  const ref::RgbaImage ex = ref::render_exact(rdl, frame, scale, eo);
  const int W = fr.d.width, H = fr.d.height;
  if (ex.width != W || ex.height != H) throw std::runtime_error("the exact image's size differs");
  const size_t n = size_t(W) * size_t(H);
  struct Acc {
    uint64_t n = 0, g_near = 0, p_near = 0, tie = 0;
    double eg = 0, ep = 0;
  };
  Acc by[NL + 1];  // by dominant cause; [NL] all differing pixels
  // the pixels the edge step moved (G2 differing from production, the step among its causes): whether the step's
  // FXP-grid side (V6) is farther from exact than production's side (V7): "away" (the grid moved it away from exact),
  // "toward", or equal; by the pixel's difference bucket
  uint64_t e_away[NB] = {}, e_toward[NB] = {}, e_equal[NB] = {};
  uint64_t e_away_half = 0, e_toward_half = 0;  // ... by more than half a code (not a rounding coin flip)
  double e_pre = 0, e_post = 0;
  struct EW {
    int d = -1;
    size_t p = 0;
    double eg = 0, ep = 0;
  } ew;
  double sg = 0, sp = 0, mg = 0, mp = 0;
  uint64_t g_half = 0, p_half = 0, g_one = 0, p_one = 0;
  for (size_t p = 0; p < n; ++p) {
    double eg = 0, ep = 0;
    for (int k = 0; k < 3; ++k) {
      const double t = 255.0 * double(ex.px[4 * p + size_t(k)]);
      const double a = std::fabs(double(fr.d.g2[4 * p + size_t(k)]) - t), b = std::fabs(double(fr.rp[4 * p + size_t(k)]) - t);
      sg += a * a, sp += b * b;
      eg = std::max(eg, a), ep = std::max(ep, b);
    }
    mg = std::max(mg, eg), mp = std::max(mp, ep);
    g_half += eg > 0.5 + 1e-6, p_half += ep > 0.5 + 1e-6, g_one += eg > 1.0, p_one += ep > 1.0;
    if (!fr.d.d[p]) continue;
    if ((fr.d.causes[p] >> gd::kEdge) & 1) {
      double a = 0, b = 0;
      for (int k = 0; k < 3; ++k) {
        const double t = 255.0 * double(ex.px[4 * p + size_t(k)]);
        a = std::max(a, std::fabs(double(fr.d.pre_edge[4 * p + size_t(k)]) - t));
        b = std::max(b, std::fabs(double(fr.d.post_edge[4 * p + size_t(k)]) - t));
      }
      const int bk = bucket(fr.d.d[p]);
      e_away_half += a > b + 0.5, e_toward_half += b > a + 0.5;
      if (a > b) ++e_away[bk];
      else if (a < b) ++e_toward[bk];
      else ++e_equal[bk];
      e_pre += a, e_post += b;
      if (fr.d.d[p] > ew.d) ew = EW{fr.d.d[p], p, eg, ep};
    }
    for (Acc* a : {&by[kStepLabel[fr.d.dom[p]]], &by[NL]}) {
      ++a->n;
      a->eg += eg, a->ep += ep;
      if (eg < ep) ++a->g_near;
      else if (ep < eg) ++a->p_near;
      else ++a->tie;
    }
  }
  char b[512];
  std::snprintf(b, sizeof b,
                "{\"key\":\"%s f%u s%s\",\"tolerance\":%g,\"pixels\":%zu,\"rms\":{\"g2\":%.4f,\"prod\":%.4f},"
                "\"max\":{\"g2\":%.3f,\"prod\":%.3f},\"beyond_half\":{\"g2\":%llu,\"prod\":%llu},"
                "\"beyond_one\":{\"g2\":%llu,\"prod\":%llu},\"by_dominant\":{",
                o.pos[0].substr(o.pos[0].find_last_of('/') + 1).c_str(), frame, o.pos[2].c_str(),
                eo.flatten_tolerance_px, n, std::sqrt(sg / double(3 * n)), std::sqrt(sp / double(3 * n)), mg, mp,
                (unsigned long long)g_half, (unsigned long long)p_half, (unsigned long long)g_one,
                (unsigned long long)p_one);
  std::string s = b;
  for (int l = 0; l <= NL; ++l) {
    const Acc& a = by[l];
    if (!a.n) continue;
    std::snprintf(b, sizeof b,
                  "%s\"%s\":{\"n\":%llu,\"g2_nearer\":%llu,\"prod_nearer\":%llu,\"equal\":%llu,\"mean_g2\":%.3f,"
                  "\"mean_prod\":%.3f}",
                  s.back() == '{' ? "" : ",", l < NL ? kLabel[l] : "all", (unsigned long long)a.n,
                  (unsigned long long)a.g_near, (unsigned long long)a.p_near, (unsigned long long)a.tie,
                  a.eg / double(a.n), a.ep / double(a.n));
    s += b;
  }
  s += "}";
  {
    uint64_t ne = 0;
    for (int k = 0; k < NB; ++k) ne += e_away[k] + e_toward[k] + e_equal[k];
    std::snprintf(b, sizeof b, ",\"edge_step\":{\"n\":%llu,\"away\":%s,\"toward\":%s,\"equal\":%s,"
                  "\"away_by_half\":%llu,\"toward_by_half\":%llu,\"mean_fxp_side\":%.4f,\"mean_prod_side\":%.4f,\"worst\":{\"d\":%d,\"x\":%d,\"y\":%d,"
                  "\"g2_from_exact\":%.3f,\"prod_from_exact\":%.3f}}",
                  (unsigned long long)ne, arr(e_away, NB).c_str(), arr(e_toward, NB).c_str(), arr(e_equal, NB).c_str(),
                  (unsigned long long)e_away_half, (unsigned long long)e_toward_half, ne ? e_pre / double(ne) : 0.0, ne ? e_post / double(ne) : 0.0, ew.d, int(ew.p % size_t(W)),
                  int(ew.p / size_t(W)), ew.eg, ew.ep);
    s += b;
  }
  s += ",\"grid\":" + std::to_string(ro.grid) + "}";
  std::printf("%s\n", s.c_str());
  return 0;
}

// ------------------------------------------------------------------ G2's frame at a grid (the FD15 shim's command)
// render FILE.pdl FRAME SCALE OUT [--grid F] [--threads N]: OUT gets width * height * 4 bytes of RGBA8 over the
// background (tier0n-g2-model render's form), from the diagnostic at grid 2^-F (G2 itself at 8).
int cmd_render(const Opts& o) {
  if (o.pos.size() != 4) throw std::runtime_error("render FILE.pdl FRAME SCALE OUT");
  wait_load();
  const pdl::File f = pdl::read(o.pos[0]);
  const t0::DisplayList dl = pdl::frame(f, uint32_t(std::stoul(o.pos[1])), std::stof(o.pos[2]));
  const auto bgf = pdl::background(f);
  gd::Background bg;
  for (int k = 0; k < 4; ++k) bg[size_t(k)] = bgf[size_t(k)];
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "4")));
  gd::Diag dg(pool);
  dg.grid(run_opts(o.kv).grid);
  gd::Output out;
  dg.render(dl, bg, gd::Inputs{}, out);
  std::FILE* fp = std::fopen(o.pos[3].c_str(), "wb");
  if (!fp || std::fwrite(out.g2.data(), 1, out.g2.size(), fp) != out.g2.size()) throw std::runtime_error("cannot write " + o.pos[3]);
  std::fclose(fp);
  std::printf("{\"grid\":%s,\"size\":[%d,%d]}\n", get(o, "--grid", "8").c_str(), out.width, out.height);
  return 0;
}

// ------------------------------------------------------------------ the viewing set
void png_rgb(const std::string& path, int w, int h, const std::vector<uint8_t>& rgb) {
  ref::ImageU8 im{w, h, 3, rgb};
  ref::write_png(path, im);
}

int cmd_view(const Opts& o) {
  if (o.pos.size() != 4) throw std::runtime_error("view FILE.pdl FRAME SCALE OUTDIR");
  const pdl::File f = pdl::read(o.pos[0]);
  const uint32_t frame = uint32_t(std::stoul(o.pos[1]));
  const float scale = std::stof(o.pos[2]);
  const std::string dir = o.pos[3];
  const int gain = std::stoi(get(o, "--gain", "32"));
  const int ncrops = std::stoi(get(o, "--crops", "4"));
  const int cs = std::stoi(get(o, "--crop-size", "24"));
  const int zoom = std::stoi(get(o, "--zoom", "8"));
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "4")));
  Frame fr;
  run_frame(f, frame, scale, pool, fr, run_opts(o.kv));
  const int W = fr.d.width, H = fr.d.height;
  const size_t n = size_t(W) * size_t(H);
  std::string base = o.pos[0].substr(o.pos[0].find_last_of('/') + 1);
  base = base.substr(0, base.rfind('.')) + "_f" + std::to_string(frame) + "_s" + o.pos[2];
  std::vector<uint8_t> prod(3 * n), g2v(3 * n), diff(3 * n), cause(3 * n);
  // a colour per dominant cause (the map): merge red, complexity orange, composite blue, precision cyan, rule
  // magenta, area green, edge yellow, draws white
  static const uint8_t kCol[NL][3] = {{230, 40, 40}, {255, 150, 0}, {60, 110, 255}, {0, 220, 220},
                                      {220, 0, 220}, {40, 200, 60}, {240, 240, 0}, {255, 255, 255}};
  for (size_t p = 0; p < n; ++p) {
    for (int k = 0; k < 3; ++k) {
      prod[3 * p + size_t(k)] = fr.rp[4 * p + size_t(k)];
      g2v[3 * p + size_t(k)] = fr.d.g2[4 * p + size_t(k)];
      const int dd = std::abs(int(fr.d.g2[4 * p + size_t(k)]) - int(fr.rp[4 * p + size_t(k)]));
      diff[3 * p + size_t(k)] = uint8_t(std::min(255, dd * gain));
    }
    if (fr.d.d[p]) {
      const int l = kStepLabel[fr.d.dom[p]];
      for (int k = 0; k < 3; ++k) cause[3 * p + size_t(k)] = kCol[l][k];
    }
  }
  png_rgb(dir + "/" + base + "_production.png", W, H, prod);
  png_rgb(dir + "/" + base + "_g2.png", W, H, g2v);
  png_rgb(dir + "/" + base + "_diff_x" + std::to_string(gain) + ".png", W, H, diff);
  png_rgb(dir + "/" + base + "_cause.png", W, H, cause);
  // the worst pixels, each at least a crop apart
  std::vector<size_t> order;
  for (size_t p = 0; p < n; ++p)
    if (fr.d.d[p]) order.push_back(p);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return fr.d.d[a] > fr.d.d[b]; });
  std::vector<std::pair<int, int>> picks;
  for (size_t p : order) {
    const int x = int(p % size_t(W)), y = int(p / size_t(W));
    bool far = true;
    for (auto [a, b] : picks) far &= std::abs(a - x) >= cs || std::abs(b - y) >= cs;
    if (far) picks.push_back({x, y});
    if (int(picks.size()) >= ncrops) break;
  }
  Agg a;
  a.add_frame(fr, frame);
  std::string js = "{\"frame\":" + to_json(base, a) + ",\"size\":[" + std::to_string(W) + "," + std::to_string(H) +
                   "],\"gain\":" + std::to_string(gain) + ",\"crops\":[";
  const int gap = zoom * 2, cw = cs * zoom, iw = 3 * cw + 2 * gap, ih = cw;
  for (size_t c = 0; c < picks.size(); ++c) {
    auto [cx, cy] = picks[c];
    const int x0 = std::clamp(cx - cs / 2, 0, W - cs), y0 = std::clamp(cy - cs / 2, 0, H - cs);
    std::vector<uint8_t> im(size_t(iw) * size_t(ih) * 3, 40);
    for (int panel = 0; panel < 3; ++panel) {
      const std::vector<uint8_t>& src = panel == 0 ? prod : panel == 1 ? g2v : diff;
      for (int yy = 0; yy < ih; ++yy)
        for (int xx = 0; xx < cw; ++xx) {
          const size_t sp = (size_t(y0 + yy / zoom) * size_t(W) + size_t(x0 + xx / zoom)) * 3;
          const size_t dp = (size_t(yy) * size_t(iw) + size_t(panel * (cw + gap) + xx)) * 3;
          for (int k = 0; k < 3; ++k) im[dp + size_t(k)] = src[sp + size_t(k)];
        }
    }
    // mark the worst pixel with a one-pixel outline in each panel (inside its zoomed cell)
    for (int panel = 0; panel < 3; ++panel) {
      const int ox = panel * (cw + gap) + (cx - x0) * zoom, oy = (cy - y0) * zoom;
      for (int t = 0; t < zoom; ++t)
        for (auto [xx, yy] : {std::pair{ox + t, oy}, std::pair{ox + t, oy + zoom - 1}, std::pair{ox, oy + t},
                              std::pair{ox + zoom - 1, oy + t}}) {
          const size_t dp = (size_t(yy) * size_t(iw) + size_t(xx)) * 3;
          im[dp] = 255, im[dp + 1] = 0, im[dp + 2] = 255;
        }
    }
    const std::string name = base + "_crop" + std::to_string(c + 1) + ".png";
    png_rgb(dir + "/" + name, iw, ih, im);
    const size_t p = size_t(cy) * size_t(W) + size_t(cx);
    js += std::string(c ? "," : "") + "{\"file\":\"" + name + "\",\"x\":" + std::to_string(cx) + ",\"y\":" +
          std::to_string(cy) + ",\"origin\":[" + std::to_string(x0) + "," + std::to_string(y0) + "],\"d\":" +
          std::to_string(fr.d.d[p]) + ",\"causes\":\"" + label_set(labels_of(fr.d.causes[p])) + "\",\"dominant\":\"" +
          gd::step_name(fr.d.dom[p]) + "\",\"prod\":[" + std::to_string(fr.rp[4 * p]) + "," +
          std::to_string(fr.rp[4 * p + 1]) + "," + std::to_string(fr.rp[4 * p + 2]) + "],\"g2\":[" +
          std::to_string(fr.d.g2[4 * p]) + "," + std::to_string(fr.d.g2[4 * p + 1]) + "," +
          std::to_string(fr.d.g2[4 * p + 2]) + "]}";
  }
  js += "]}";
  std::FILE* jf = std::fopen((dir + "/" + base + ".json").c_str(), "w");
  if (!jf) throw std::runtime_error("cannot write " + dir);
  std::fputs(js.c_str(), jf);
  std::fputc('\n', jf);
  std::fclose(jf);
  std::printf("%s\n", js.c_str());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: tier0n-g2-diff attr|pixel|view ...");
    const std::string cmd = argv[1];
    const Opts o = parse(argc, argv, 2);
    if (cmd == "attr") return cmd_attr(o);
    if (cmd == "pixel") return cmd_pixel(o);
    if (cmd == "view") return cmd_view(o);
    if (cmd == "truth") return cmd_truth(o);
    if (cmd == "render") return cmd_render(o);
    throw std::runtime_error("unknown command " + cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-g2-diff: %s\n", e.what());
    return 2;
  }
}
