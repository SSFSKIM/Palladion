// pld-w3d: W-3d (palladion/perf/w3d.h) replayed through the production frame pipeline, timed
// (FD16: S3's F2, F3, F4 and F9 rows on production code).
//
//   pld-w3d [--size 1080p|4k|WxH] [--frames N] [--steps N] [--transparency abuf_px_cs|tile] [--sync derived|oracle]
//           [--slots K] [--view NAME] [--entity] [--validation] [--backend metal|vulkan] [--png DIR [--png-frames a,b,...]]
//           [--passes all|NAME,NAME,...] [--no-profile] [--hash FILE [--png-frames a,b,...]]
//           [--hold F] [--no-overlay] [--opaque]   frame F every time; without its screen overlay; without its
//                                               translucent draws and cards (cpp/render/view3d/tests/one_step.cpp's shots)
//   pld-w3d --fixture NAME [--frames N] [...]   the same timing of a closed-form fixture (K4.b's registry), its
//                                               one frame rendered N times at its own size and preset
//   pld-w3d --flat scene|display [--size ...] [--steps N] [--view NAME] [...]   one opaque quad over the whole
//                                               frame, scene-referred (the view runs at every pixel) or
//                                               display-referred (no view runs). A view's cost: the composite's
//                                               time on `--flat scene` under it, less under test:reinhard-w4
//   pld-w3d --flat layers:N [...]                 N full-frame translucent scene-referred quads at distinct
//                                               depths: every covered sample's list is N long (the sorts'
//                                               shallow and deep cases)
//   pld-w3d --flat cards:N [...]                  N tilted display-referred cards over the frame at distinct
//                                               depths, each a translucent backing and a square on it (two
//                                               layers of one card at every pixel of the square; K6.g's
//                                               card-heavy case)
//   pld-w3d --flat overlay:N [...]                a 2D-only frame: N overlay rectangles at fractional positions
//                                               at every shutter step, half of them translucent, no Tier-1
//                                               content (Tier 0's resolve and the 2D composite alone)
//
// --hash FILE: for each frame of --png-frames, one JSON line of BLAKE3 hashes of everything the frame
// stores, taken in the untimed first pass (--hash renders the entity buffer, as --entity does): the
// 8-bit target and the entity buffer, Y5 (the overlay's records), and per shutter step every part of
// Y10 through the capture seam: ow, s, entity and depth; edge as whether the pixel's samples differ,
// and the store's record of each such pixel in pixel order (which slot a pixel takes depends on the
// order invocations reach an atomic, so the index itself is not hashed). With PLD_W3D_DUMP=DIR in the
// environment each step's ow, s, entity and depth are also written raw, packed rows, to
// DIR/f<frame>-s<step>-<name>.bin (a diagnosis of what two builds' differing hashes differ in). Two builds whose files are equal stored the same values (K6.f: the identity a change of
// shader code must keep).
//
// One JSON line a run: the pipelined rate over every frame (K frames in flight), the GPU time of a
// frame from the frame pipeline's own pair of timestamps around each recording (FrameOptions::profile:
// median, 90th percentile, and how many frames had it Measured or Missing; --no-profile writes none,
// the arm the timestamps' cost is read against), per pass with --passes (FrameOptions::passes: a pair
// around every instance of each named pass, FrameStats::passes; per frame the sum over its brackets,
// median and minimum over the frames, with the brackets read and missing), the expression pre-pass's
// evaluations per frame by evaluator, the CPU time of submit (median), the A-buffer's peak demand and
// the load average. Pass names are frame.h's pass_name: prepass, tier0, step3d, opaque, build,
// resolve, tile, tile_depth, composite. Each timestamp costs GPU time and, on Metal, orders the queue
// (frame.h, FrameOptions::passes), so a split is taken a few passes at a time and its figures are read
// against the same run's fps without --passes. Before the timed pass every frame is rendered once
// (pipelines, caches, pools at their size). Validation is off unless asked: a timed run under
// validation measures the validator.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include <map>
#include <memory>

#include "closedform_render.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/reference/closedform.h"
#include "palladion/perf/w3d.h"
#include "palladion/reference/image.h"
#include "palladion/render/frame/frame.h"
#include "palladion/rhi/rhi.h"

namespace fr = palladion::render::frame;
namespace tier1 = palladion::render::tier1;
namespace rhi = palladion::rhi;
namespace w3d = palladion::perf::w3d;
namespace cf = palladion::reference::closedform;
namespace S = palladion::schema;
using palladion::ir::Hash;

namespace {

struct Args {
  uint32_t width = 1920, height = 1080, frames = 120, slots = 3, steps = 8;
  std::string transparency = "abuf_px_cs", sync = "derived", backend, png, view = "AgX", fixture, flat, hash;
  std::vector<uint32_t> png_frames = {0, 60};
  bool entity = false, validation = false, profile = true, overlay = true, opaque = false;
  int64_t hold = -1;
  uint32_t passes = 0;  // FrameOptions::passes
};

[[noreturn]] void usage(const std::string& why) {
  std::fprintf(stderr,
               "pld-w3d: %s\nusage: pld-w3d [--size 1080p|4k|WxH] [--frames N] [--steps N] [--transparency abuf_px_cs|tile] [--sync derived|oracle]\n"
               "               [--slots K] [--view NAME] [--entity] [--validation] [--backend metal|vulkan] [--png DIR [--png-frames a,b]]\n"
               "       pld-w3d --fixture NAME [--frames N] [...]\n"
               "       pld-w3d --flat scene|display|layers:N [--size ...] [--steps N] [--view NAME] [...]\n"
               "       [--hold F] [--no-overlay] [--opaque]\n"
               "       [--passes all|NAME,...] [--no-profile] [--hash FILE]\n",
               why.c_str());
  std::exit(2);
}

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string k = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(k + " needs a value");
      return argv[++i];
    };
    if (k == "--size") {
      const std::string v = value();
      if (v == "1080p") a.width = 1920, a.height = 1080;
      else if (v == "4k") a.width = 3840, a.height = 2160;
      else if (std::sscanf(v.c_str(), "%ux%u", &a.width, &a.height) != 2 || !a.width || !a.height) usage("bad size " + v);
    } else if (k == "--frames") a.frames = uint32_t(std::stoul(value()));
    else if (k == "--steps") a.steps = uint32_t(std::stoul(value()));
    else if (k == "--view") a.view = value();
    else if (k == "--fixture") a.fixture = value();
    else if (k == "--flat") a.flat = value();
    else if (k == "--transparency") a.transparency = value();
    else if (k == "--sync") a.sync = value();
    else if (k == "--slots") a.slots = uint32_t(std::stoul(value()));
    else if (k == "--backend") a.backend = value();
    else if (k == "--png") a.png = value();
    else if (k == "--hash") a.hash = value();
    else if (k == "--png-frames") {
      a.png_frames.clear();
      std::string v = value();
      for (size_t p = 0; p < v.size();) {
        const size_t q = v.find(',', p);
        const unsigned long long f = std::stoull(v.substr(p, q - p));
        if (f > UINT32_MAX) usage("--png-frames: frame " + v.substr(p, q - p) + " is out of range");
        a.png_frames.push_back(uint32_t(f));
        p = q == std::string::npos ? v.size() : q + 1;
      }
    } else if (k == "--passes") {
      const std::string v = value();
      if (v == "all") {
        a.passes = fr::kAllPasses;
        continue;
      }
      for (size_t p = 0; p < v.size();) {
        const size_t q = std::min(v.find(',', p), v.size());
        const std::string name = v.substr(p, q - p);
        bool found = false;
        for (size_t i = 0; i < fr::kPassCount; ++i)
          if (fr::pass_name(fr::Pass(i)) == name) a.passes |= fr::pass_bit(fr::Pass(i)), found = true;
        if (!found) usage("unknown pass " + name);
        p = q + 1;
      }
    } else if (k == "--no-profile") a.profile = false;
    else if (k == "--hold") a.hold = int64_t(std::stoul(value()));
    else if (k == "--no-overlay") a.overlay = false;
    else if (k == "--opaque") a.opaque = true;
    else if (k == "--entity") a.entity = true;
    else if (k == "--validation") a.validation = true;
    else usage("unknown argument " + k);
  }
  if (a.sync != "derived" && a.sync != "oracle") usage("--sync is derived or oracle");
  if (!a.flat.empty() && a.flat != "scene" && a.flat != "display" && a.flat.rfind("layers:", 0) != 0 && a.flat.rfind("overlay:", 0) != 0 &&
      a.flat.rfind("cards:", 0) != 0)
    usage("--flat is scene, display, layers:N, cards:N or overlay:N");
  if ((a.hold >= 0 || !a.overlay || a.opaque) && !(a.flat.empty() && a.fixture.empty())) usage("--hold, --no-overlay and --opaque edit W-3d only");
  if (!a.frames || !a.slots || !a.steps) usage("--frames, --steps and --slots are at least 1");
  if (!a.hash.empty()) {
    a.entity = true;  // a hash covers the entity buffer, so the frame renders it
    if (a.png_frames.empty()) usage("--hash needs at least one frame in --png-frames");
    for (uint32_t f : a.png_frames)
      if (f >= a.frames) usage("--hash: frame " + std::to_string(f) + " of --png-frames is past --frames");
  }
  return a;
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}
// A JSON number of milliseconds, or null when nothing was measured.
std::string ms_or_null(const std::vector<double>& v, double ms) {
  if (v.empty()) return "null";
  char b[32];
  std::snprintf(b, sizeof b, "%.4f", ms);
  return b;
}
double percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, size_t(p * double(v.size())))];
}

std::string load_average() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  char b[96];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

// --hash: what a frame stores, copied through the capture seam into readback buffers and hashed after
// finish. Rows of a texture copy are 256-byte aligned; only each row's pixels are hashed.
class StoredHash {
 public:
  explicit StoredHash(rhi::Device& dev) : dev_(dev) {}
  ~StoredHash() { clear(); }
  StoredHash(const StoredHash&) = delete;
  StoredHash& operator=(const StoredHash&) = delete;

  fr::CaptureFn fn() {
    return [this](rhi::CommandEncoder& e, const fr::StepCapture& c) {
      if (c.step == 0 && c.overlay && c.overlay->overlay && c.overlay->steps) {
        y5_bytes_ = uint64_t(c.overlay->width) * c.overlay->height * 16 * c.overlay->steps;
        if (!y5_) y5_ = readback(y5_bytes_);
        e.copyBufferToBuffer(c.overlay->overlay, 0, y5_, 0, y5_bytes_);
      }
      if (!c.backdrop) return;
      if (steps_.size() <= c.step) steps_.resize(c.step + 1);
      Step& st = steps_[c.step];  // a re-render after an overflow copies again, over the same buffers
      const tier1::Resolved3D& y = *c.backdrop;
      st.w = y.width, st.h = y.height;
      rhi::Texture* const tex[5] = {y.ow, y.s, y.edge, y.entity, y.depth};
      for (int i = 0; i < 5; ++i) {
        st.row[i] = (st.w * kBpp[i] + 255) / 256 * 256;
        if (!st.tex[i]) st.tex[i] = readback(uint64_t(st.row[i]) * st.h);
        e.copyTextureToBuffer(tex[i], st.tex[i], 0, st.row[i]);
      }
      st.store_bytes = y.store->desc.size;
      if (st.store && st.store->desc.size < st.store_bytes) dev_.destroy(st.store), st.store = nullptr;
      if (!st.store) st.store = readback(st.store_bytes);
      e.copyBufferToBuffer(y.store, 0, st.store, 0, st.store_bytes);
    };
  }

  // One JSON object of the frame's hashes (after finish).
  std::string json(const fr::CpuFrame& frame) {
    static const char* const names[5] = {"ow", "s", "edge", "entity", "depth"};
    auto hex = [](std::span<const uint8_t> b) { return palladion::ir::blake3(b).hex(); };
    std::string o = "{\"rgba8\": \"" + hex(frame.rgba8) + "\", \"entity\": \"" +
                    hex({reinterpret_cast<const uint8_t*>(frame.entity.data()), frame.entity.size() * 4}) + "\"";
    o += ", \"y5\": " + (y5_ ? "\"" + hex({static_cast<const uint8_t*>(dev_.mapRead(y5_)), size_t(y5_bytes_)}) + "\"" : std::string("null"));
    o += ", \"steps\": [";
    for (size_t k = 0; k < steps_.size(); ++k) {
      const Step& st = steps_[k];
      o += k ? ", {" : "{";
      const size_t px = size_t(st.w) * st.h;
      for (int i = 0; i < 5; ++i) {
        const auto* p = static_cast<const uint8_t*>(dev_.mapRead(st.tex[i]));
        std::vector<uint8_t> packed(px * kBpp[i]);
        for (uint32_t r = 0; r < st.h; ++r) std::memcpy(&packed[size_t(r) * st.w * kBpp[i]], p + size_t(r) * st.row[i], size_t(st.w) * kBpp[i]);
        if (i != 2 && !dump.empty()) {
          std::FILE* df = std::fopen((dump + "-s" + std::to_string(k) + "-" + names[i] + ".bin").c_str(), "wb");
          if (!df || std::fwrite(packed.data(), 1, packed.size(), df) != packed.size()) throw std::runtime_error("PLD_W3D_DUMP: cannot write");
          std::fclose(df);
        }
        if (i != 2) {
          o += std::string(i ? ", " : "") + "\"" + names[i] + "\": \"" + hex(packed) + "\"";
          continue;
        }
        // edge: whether the pixel's samples differ, and the store's record of each such pixel
        const auto* store = static_cast<const uint8_t*>(dev_.mapRead(st.store));
        std::vector<uint8_t> differ(px), records;
        uint64_t named = 0;
        for (size_t q = 0; q < px; ++q) {
          uint32_t e;
          std::memcpy(&e, &packed[q * 4], 4);
          if (!e) continue;
          differ[q] = 1;
          ++named;
          const uint64_t at = uint64_t(e - 1) * 64;  // four samples of four words
          if (at + 64 > st.store_bytes) throw std::runtime_error("--hash: an edge names a record past the store");
          records.insert(records.end(), store + at, store + at + 64);
        }
        o += ", \"edge\": \"" + hex(differ) + "\", \"store\": \"" + hex(records) + "\", \"unresolved\": " + std::to_string(named);
      }
      o += "}";
    }
    return o + "]}";
  }

  std::string dump;  // PLD_W3D_DUMP's DIR/f<frame>, or empty

  void clear() {
    for (Step& st : steps_) {
      for (rhi::Buffer* b : st.tex)
        if (b) dev_.destroy(b);
      if (st.store) dev_.destroy(st.store);
    }
    steps_.clear();
    if (y5_) dev_.destroy(y5_);
    y5_ = nullptr;
  }

 private:
  static constexpr uint32_t kBpp[5] = {8, 8, 4, 4, 4};
  struct Step {
    rhi::Buffer* tex[5] = {};
    rhi::Buffer* store = nullptr;
    uint64_t store_bytes = 0;
    uint32_t row[5] = {};
    uint32_t w = 0, h = 0;
  };
  rhi::Buffer* readback(uint64_t bytes) {
    rhi::Buffer* b = dev_.createBuffer({std::max<uint64_t>(bytes, 16), rhi::kBufReadback | rhi::kBufCopyDst, "pld-w3d.hash"});
    if (!b) throw std::runtime_error("--hash: no readback buffer");
    return b;
  }
  rhi::Device& dev_;
  std::vector<Step> steps_;
  rhi::Buffer* y5_ = nullptr;
  uint64_t y5_bytes_ = 0;
};

}  // namespace

int main(
int argc, char** argv) try {
  const Args a = parse(argc, argv);
  using clock = std::chrono::steady_clock;
  auto seconds = [](clock::time_point t0) { return std::chrono::duration<double>(clock::now() - t0).count(); };

  const auto t_build = clock::now();
  w3d::Options wo;
  wo.frames = std::max(a.frames, uint32_t(a.hold + 1));
  wo.steps = a.steps;
  std::unique_ptr<w3d::Workload> work;
  std::vector<std::vector<uint8_t>> snapshots;
  std::vector<uint8_t> preset;
  const std::map<Hash, std::vector<uint8_t>>* res = nullptr;
  cf::Built fixture;
  std::map<Hash, std::vector<uint8_t>> card_paths;  // --flat cards:N's path
  if (!a.flat.empty()) {
    namespace kit = cf::kit;
    kit::Scene sc(a.width, a.height, a.steps);
    const bool scene = a.flat == "scene";
    if (a.flat.rfind("layers:", 0) == 0) {
      const uint32_t n = uint32_t(std::stoul(a.flat.substr(7)));
      if (n == 0 || n > 64) usage("--flat layers:N takes N from 1 to 64");
      for (uint32_t k = 0; k < n; ++k)
        sc.draw(sc.quad_mesh({0, 0, double(a.width), double(a.height)}, 10.0 + 0.5 * k), 1 + k, S::RadiometricDomain::SceneReferred, true,
                {0.2 + 0.05 * (k % 8), 0.3, 0.5 - 0.03 * (k % 8)}, 0.25, {0.1, 0.1, 0.1});
    } else if (a.flat.rfind("cards:", 0) == 0) {
      const uint32_t n = uint32_t(std::stoul(a.flat.substr(6)));
      if (n == 0 || n > 64) usage("--flat cards:N takes N from 1 to 64");
      S::PathDataT pd;  // the unit square
      pd.verbs = {uint8_t(S::PathVerb::MoveTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::LineTo), uint8_t(S::PathVerb::LineTo),
                  uint8_t(S::PathVerb::Close)};
      pd.points = {0, 0, 1, 0, 1, 1, 0, 1};
      flatbuffers::FlatBufferBuilder fbb;
      fbb.ForceDefaults(true);
      fbb.Finish(S::PathData::Pack(fbb, &pd));
      const std::vector<uint8_t> bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
      const Hash h = palladion::ir::blake3(bytes);
      card_paths.emplace(h, bytes);
      // Tilted about X by t radians, so depth varies down the frame: the plane rises towards the camera by
      // H tan t over the frame's height, at most 900 m so every card stays between the near and far planes
      // (0.5 and 1000 m); its bottom edge is 20 m away.
      const double W = a.width, H = a.height, t = std::atan(std::min(std::tan(0.5), 900.0 / H));
      for (uint32_t k = 0; k < n; ++k) {
        auto card = std::make_unique<S::InWorldCardT>();
        card->entity = 1 + k;
        card->domain = S::RadiometricDomain::DisplayReferred;
        // Plane units are pixels: x across, y up the tilted plane, which spans the frame's height on screen.
        const float m[16] = {1, 0, 0, 0, 0, float(std::cos(t)), float(std::sin(t)), 0, 0, float(-std::sin(t)), float(std::cos(t)), 0,
                             float(-W / 2 + 3.0 * k), float(-H / 2 + 2.0 * k), float(-20.0 - H * std::tan(t) - 0.5 * k), 1};
        card->plane.push_back(S::Mat4f(flatbuffers::span<const float, 16>(m)));
        const double hp = H / std::cos(t);
        auto glyph = [&](std::array<float, 6> map, std::array<float, 4> c, float opacity) {
          auto d = std::make_unique<S::Draw2DT>();
          S::PathGeometryT g;
          g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
          d->geometry.Set(std::move(g));
          d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(map.data(), 6));
          d->fill_rule = S::FillRule::NonZero;
          S::SolidPaintT paint;
          paint.color = std::make_unique<S::Vec4f>(c[0], c[1], c[2], c[3]);
          d->paint.Set(std::move(paint));
          d->opacity = opacity;
          card->draws.push_back(std::move(d));
        };
        glyph({float(W), 0, 0, float(hp), 0, 0}, {0.2f, 0.25f, 0.3f, 1}, 0.3f);
        glyph({float(W / 2), 0, 0, float(hp / 2), float(W / 4), float(hp / 4)}, {0.9f, 0.8f, 0.6f, 1}, 0.5f);
        sc.snapshot().tier1->cards.push_back(std::move(card));
      }
    } else if (a.flat.rfind("overlay:", 0) == 0) {
      const uint32_t n = uint32_t(std::stoul(a.flat.substr(8)));
      if (n == 0 || n > 100000) usage("--flat overlay:N takes N from 1 to 100000");
      uint64_t x = 20261210;  // a fixed LCG: the same rectangles every run
      auto u = [&] { x = x * 6364136223846793005ull + 1442695040888963407ull; return double(x >> 11) * 0x1.0p-53; };
      for (uint32_t k = 0; k < n; ++k) {
        const double x0 = u() * a.width, y0 = u() * a.height, w = 4 + u() * a.width / 6, h = 4 + u() * a.height / 6;
        const cf::Rgb c{u(), u(), u()};
        const double alpha = k % 2 ? 1.0 : 0.25 + 0.5 * u();
        for (uint32_t st = 0; st < a.steps; ++st)
          sc.overlay_rect(st, {x0 + 0.3 + 0.1 * st, y0 + 0.7, std::min<double>(a.width, x0 + w), std::min<double>(a.height, y0 + h)}, c, alpha, 1 + k);
      }
    } else {
      sc.draw(sc.quad_mesh({0, 0, double(a.width), double(a.height)}, 10.0), 1,
              scene ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred, false, {0.5, 0.4, 0.3}, 1,
              scene ? cf::Rgb{2.0, 1.5, 1.0} : cf::Rgb{0, 0, 0});
    }
    sc.finish(fixture, a.view, 4);
    for (auto& [h, b] : card_paths) fixture.resources.emplace(h, b);
    snapshots.assign(a.frames, fixture.snapshot);
    preset = fixture.preset;
    res = &fixture.resources;
  } else if (a.fixture.empty()) {
    work = std::make_unique<w3d::Workload>(wo);
    for (uint32_t f = 0; f < a.frames; ++f) {
      if (f && a.hold >= 0) {
        snapshots.push_back(snapshots.front());
        continue;
      }
      snapshots.push_back(work->snapshot(a.hold >= 0 ? uint32_t(a.hold) : f));
      if (a.overlay && !a.opaque) continue;
      std::unique_ptr<S::FrameSnapshotT> snap(flatbuffers::GetRoot<S::FrameSnapshot>(snapshots.back().data())->UnPack());
      if (!a.overlay) {
        snap->overlay->steps.resize(1);
        snap->overlay->steps.front()->draws.clear();
      }
      if (a.opaque) {
        std::erase_if(snap->tier1->draws, [](const auto& d) { return d->translucent; });
        snap->tier1->cards.clear();
      }
      flatbuffers::FlatBufferBuilder fbb;
      fbb.ForceDefaults(true);
      fbb.Finish(S::FrameSnapshot::Pack(fbb, snap.get()));
      snapshots.back().assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    }
    preset = work->preset(a.width, a.height, a.view);
    res = &work->resources();
  } else {
    const cf::Fixture* fx = nullptr;
    for (const cf::Fixture& f : cf::fixtures())
      if (f.name == a.fixture) fx = &f;
    if (!fx) usage("no fixture " + a.fixture);
    fixture = fx->build();
    snapshots.assign(a.frames, fixture.snapshot);
    preset = fixture.preset;
    res = &fixture.resources;
  }
  const double build_s = seconds(t_build);

  rhi::DeviceOptions o;
  o.validation = a.validation;
  o.sync = a.sync == "oracle" ? rhi::SyncMode::Oracle : rhi::SyncMode::Derived;
  o.onError = [](const char*) {};  // counted (errorCount), not printed: a message can name a local path
  rhi::Backend backend =
#ifdef __APPLE__
      rhi::Backend::Metal;
#else
      rhi::Backend::Vulkan;
#endif
  if (a.backend == "metal") backend = rhi::Backend::Metal;
  else if (a.backend == "vulkan") backend = rhi::Backend::Vulkan;
  else if (!a.backend.empty()) usage("unknown backend " + a.backend);
  auto dev = rhi::createDevice(backend, o);
  if (!dev) throw std::runtime_error("no device");
  if (a.validation && !dev->caps().validation) throw std::runtime_error("validation is not active");

  fr::FrameOptions fo;
  fo.profile = a.profile;  // FrameStats::gpu_ns
  fo.passes = a.passes;    // FrameStats::passes
  fo.slots = a.slots;
  fr::FrameRenderer r(*dev, fr::testing::resolve(preset, dev->caps(), a.transparency), fo);
  const bool hashing = !a.hash.empty();
  std::unique_ptr<StoredHash> hasher;
  std::FILE* hash_file = nullptr;
  if (hashing) {
    hash_file = std::fopen(a.hash.c_str(), "w");
    if (!hash_file) throw std::runtime_error("--hash: cannot write " + a.hash);
  }
  auto kept = [&](uint32_t f) { return std::find(a.png_frames.begin(), a.png_frames.end(), f) != a.png_frames.end(); };
  auto input = [&](uint32_t f) {
    fr::FrameInput in;
    in.snapshot = snapshots[f];
    in.resources = [res](const Hash& h) -> std::span<const uint8_t> {
      auto it = res->find(h);
      return it == res->end() ? std::span<const uint8_t>() : std::span<const uint8_t>(it->second);
    };
    in.entity = a.entity;
    return in;
  };

  // One pass over every frame, K in flight; the frame's stats as finish reports them.
  std::vector<fr::FrameStats> stats(a.frames);
  auto pass = [&](bool first) {
    std::deque<std::pair<fr::Ticket, uint32_t>> queue;
    auto drain_one = [&] {
      const auto [ticket, f] = queue.front();
      queue.pop_front();
      const fr::FrameOutput out = r.finish(ticket);
      stats[f] = out.stats;
      if (first && kept(f) && (!a.png.empty() || hashing)) {
        const fr::CpuFrame c = r.read(out);
        if (!a.png.empty()) {
          palladion::reference::ImageU8 img;
          img.width = int(c.width), img.height = int(c.height), img.channels = 4;
          img.v = c.rgba8;
          palladion::reference::write_png((std::filesystem::path(a.png) / ("w3d-" + a.transparency + "-" + std::to_string(f) + ".png")).string(), img);
        }
        if (hashing && hasher) {
          if (const char* d = std::getenv("PLD_W3D_DUMP")) hasher->dump = std::string(d) + "/f" + std::to_string(f);
          std::fprintf(hash_file, "{\"frame\": %u, \"transparency\": \"%s\", \"steps\": %u, \"hashes\": %s}\n", f, a.transparency.c_str(),
                       a.steps, hasher->json(c).c_str());
          hasher->clear();
        }
      }
    };
    for (uint32_t f = 0; f < a.frames; ++f) {
      if (queue.size() == a.slots) drain_one();
      fr::FrameInput in = input(f);
      if (first && hashing && kept(f)) {
        // One frame's capture at a time: what is in flight drains first, so the buffers are this frame's.
        while (!queue.empty()) drain_one();
        if (!hasher) hasher = std::make_unique<StoredHash>(*dev);
        in.capture = hasher->fn();
        queue.emplace_back(r.submit(in), f);
        drain_one();
        continue;
      }
      queue.emplace_back(r.submit(in), f);
    }
    while (!queue.empty()) drain_one();
  };
  if (!a.png.empty()) std::filesystem::create_directories(a.png);
  const auto t_warm = clock::now();
  pass(true);
  if (hash_file) {
    const bool failed = std::ferror(hash_file) != 0;
    if (std::fclose(hash_file) != 0 || failed) throw std::runtime_error("--hash: cannot write " + a.hash);
  }
  hasher.reset();
  const double warm_s = seconds(t_warm);
  const rhi::SyncCounters sync0 = dev->syncCounters();
  const auto t_run = clock::now();
  pass(false);
  const double run_s = seconds(t_run);
  const rhi::SyncCounters sync1 = dev->syncCounters();
  auto per_frame = [&](uint64_t a1, uint64_t a0) { return double(a1 - a0) / a.frames; };

  std::vector<double> gpu, cpu;
  std::vector<std::vector<double>> pass_ms(fr::kPassCount);
  std::vector<uint64_t> pass_measured(fr::kPassCount), pass_missing(fr::kPassCount);
  uint64_t gpu_measured = 0, gpu_missing = 0, prepass_tape = 0, prepass_kernel = 0;
  uint64_t renders = 0, nodes = 0, unresolved = 0;
  uint32_t layers = 0, bands = 0;
  uint64_t tier1_bytes = 0;
  for (const fr::FrameStats& s : stats) {
    if (s.gpu_time == fr::GpuTime::Measured) gpu.push_back(double(s.gpu_ns) * 1e-6), ++gpu_measured;
    if (s.gpu_time == fr::GpuTime::Missing) ++gpu_missing;
    for (size_t i = 0; i < fr::kPassCount; ++i) {
      const fr::PassTime& t = s.passes[i];
      // A frame's figure for a pass is the sum over its brackets, kept only when none of them was missing.
      if (t.measured && !t.missing) pass_ms[i].push_back(double(t.ns) * 1e-6);
      pass_measured[i] += t.measured;
      pass_missing[i] += t.missing;
    }
    prepass_tape += s.prepass_tape;
    prepass_kernel += s.prepass_kernel;
    cpu.push_back(double(s.cpu_submit_ns) * 1e-6);
    renders += s.renders;
    nodes = std::max(nodes, s.nodes);
    unresolved = std::max(unresolved, s.unresolved);
    layers = std::max(layers, s.max_layers);
    bands = std::max(bands, s.bands);
    tier1_bytes = std::max(tier1_bytes, s.tier1_bytes);
  }
  std::string passes;
  for (size_t i = 0; i < fr::kPassCount; ++i) {
    if (!(a.passes & fr::pass_bit(fr::Pass(i)))) continue;
    const std::vector<double>& v = pass_ms[i];
    char b[256];
    std::snprintf(b, sizeof b, "%s\"%s\": {\"ms_median\": %s, \"ms_min\": %s, \"frames\": %zu, \"measured\": %llu, \"missing\": %llu}",
                  passes.empty() ? "" : ", ", std::string(fr::pass_name(fr::Pass(i))).c_str(), ms_or_null(v, median(v)).c_str(),
                  ms_or_null(v, v.empty() ? 0.0 : *std::min_element(v.begin(), v.end())).c_str(), v.size(),
                  (unsigned long long)pass_measured[i], (unsigned long long)pass_missing[i]);
    passes += b;
  }
  const w3d::Summary sm = work ? work->summary() : w3d::Summary{};
  const S::PresetSettings& ps = *flatbuffers::GetRoot<S::Preset>(preset.data())->settings();
  std::printf(
      "{\"workload\": \"%s\", \"backend\": \"%s\", \"view\": \"%s\", \"transparency\": \"%s\", \"sync\": \"%s\", \"slots\": %u, \"width\": %u, "
      "\"height\": %u, \"frames\": %u, \"steps\": %u, \"entity\": %s, \"validation\": %s, \"fps\": %.2f, \"ms_per_frame\": %.3f, "
      "\"profile\": %s, \"gpu_ms_median\": %s, \"gpu_ms_p90\": %s, \"gpu_ms_min\": %s, \"gpu_ms_max\": %s, \"gpu_measured\": %llu, "
      "\"gpu_missing\": %llu, \"passes\": {%s}, \"prepass_tape_per_frame\": %.2f, \"prepass_kernel_per_frame\": %.2f, "
      "\"barriers_per_frame\": %.1f, \"layout_changes_per_frame\": %.1f, \"cpu_submit_ms_median\": %.3f, \"renders\": %llu, \"nodes_max\": %llu, "
      "\"unresolved_max\": %llu, \"layers_max\": %u, \"bands_max\": %u, \"tier1_mib\": %.1f, \"draws\": %u, \"cards\": %u, \"glyphs\": %u, "
      "\"triangles\": %llu, \"build_s\": %.2f, \"warm_s\": %.2f, \"backend_messages\": %llu, \"load\": %s}\n",
      !a.flat.empty() ? (a.flat == "scene" ? "flat scene" : a.flat == "display" ? "flat display" : a.flat.c_str()) : a.fixture.empty() ? "W-3d" : a.fixture.c_str(), rhi::backendName(backend), ps.view_transform()->c_str(), a.transparency.c_str(),
      a.sync.c_str(), a.slots, ps.output_width(), ps.output_height(), a.frames, ps.shutter_steps(),
      a.entity ? "true" : "false", a.validation ? "true" : "false", double(a.frames) / run_s, run_s * 1e3 / a.frames,
      a.profile ? "true" : "false", ms_or_null(gpu, median(gpu)).c_str(), ms_or_null(gpu, percentile(gpu, 0.9)).c_str(),
      ms_or_null(gpu, gpu.empty() ? 0.0 : *std::min_element(gpu.begin(), gpu.end())).c_str(),
      ms_or_null(gpu, gpu.empty() ? 0.0 : *std::max_element(gpu.begin(), gpu.end())).c_str(), (unsigned long long)gpu_measured,
      (unsigned long long)gpu_missing, passes.c_str(), double(prepass_tape) / a.frames, double(prepass_kernel) / a.frames, per_frame(sync1.barriers, sync0.barriers),
      per_frame(sync1.layoutTransitions, sync0.layoutTransitions), median(cpu), (unsigned long long)renders, (unsigned long long)nodes, (unsigned long long)unresolved, layers,
      bands, double(tier1_bytes) / (1024.0 * 1024.0), sm.draws, sm.cards, sm.glyphs, (unsigned long long)(sm.triangles_opaque + sm.triangles_translucent), build_s, warm_s,
      (unsigned long long)dev->errorCount(), load_average().c_str());
  return dev->errorCount() ? 1 : 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-w3d: %s\n", e.what());
  return 1;
}
