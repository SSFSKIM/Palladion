// The shutter lookup (shaders/regions/shutter_lookup.slang) alone on a GPU: two views that the CPU study wrote (DUMP=1
// pld-motion-blur, perf/tools/motionblur), its picture against the study's, and the time of each of its passes.
//   PALLADION_LOOKUP_VIEWS=a.bin:b.bin  PALLADION_LOOKUP_ROUNDS=20  pld-shutter-lookup
#include "../../../gpu/tests/battery/battery.h"
#include "ocio_views.h"
#include "palladion/shaders/pld_motion_lookup_shaders.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <span>
#include <sstream>

namespace palladion::render::regions {
namespace {

using namespace gpu;
using gpu::battery::runGraph, gpu::battery::useOf;
using gpu::testing::Builder, gpu::testing::R, gpu::testing::RW, gpu::testing::W;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr u32 kTile = 16, kMost = 8, kGiven = 64, kKinds = 4, kList = 8 + 4 * kMost, kRef = 80;

struct Params {
  u32 w, h, tw, th;
  float apart, tolerance;
  u32 most, least, views, glass, fits, pad = 0;
};
struct Push {
  u64 tables = 0, p = 0, views = 0, own = 0, counts = 0, over = 0, given = 0, lists = 0, kinds = 0, overlay = 0, queue = 0;
  u32 flags = 0, which = 0;
  u64 picture = 0;
};
static_assert(sizeof(Push) == shaders::push::motion_lookup::g::size);
struct RefPush {
  u64 to = 0, pad = 0;
  u64 handle[8]{};
  float time[4]{};
};
static_assert(sizeof(RefPush) == shaders::push::motion_lookup::ref::size);

struct File {
  u32 w = 0, h = 0, glass = 0, tiles = 0;
  float knobs[4]{};
  float time[2][4]{};
  struct Plane { Format format; std::vector<char> bytes; };
  std::vector<Plane> planes[2];  // ow, s, motion, near, then the transparent layer's light, motion, near
  std::vector<float> picture;    // 0 to 255
};
File load(const std::string& path) {
  File f;
  std::ifstream in(path, std::ios::binary);
  std::array<u32, 6> head{};
  const auto get = [&](void* to, std::size_t n) {
    if (!in.read(static_cast<char*>(to), std::streamsize(n))) throw std::runtime_error("cannot read " + path);
  };
  get(head.data(), sizeof head);
  if (head[0] != 0x4c425348u || head[3] != 2) throw std::runtime_error(path + ": not two views");
  f.w = head[1], f.h = head[2], f.glass = head[4], f.tiles = head[5];
  get(f.knobs, sizeof f.knobs);
  const std::size_t n = std::size_t(f.w) * f.h;
  for (int k = 0; k < 2; ++k) {
    get(f.time[k], 12);
    using enum Format;
    std::vector<Format> formats{RGBA16Float, RGBA16Float, RG16Float, R32Float};
    if (f.glass) formats.insert(formats.end(), {RGBA16Float, RG16Float, R32Float});
    for (Format format : formats) {
      File::Plane p{format, std::vector<char>(n * (format == RGBA16Float ? 8 : 4))};
      get(p.bytes.data(), p.bytes.size());
      f.planes[k].push_back(std::move(p));
    }
  }
  f.picture.resize(n * 3);
  get(f.picture.data(), f.picture.size() * 4);
  return f;
}

double encode(double x) {
  x = std::clamp(x, 0., 1.);
  return 255 * (x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055);
}

struct Kernels {
  std::map<std::string, std::shared_ptr<Pipeline>> at;
  explicit Kernels(Device& d) {
    for (const char* e : {"csRefs", "csOwn", "csSweep", "csClear", "csAgain", "csLists", "csKinds", "csStill", "csPlain", "csGeneral", "csGlass"})
      EXPECT_TRUE(at[e] = d.computePipeline({shaders::motion_lookup(), e, e})) << e;
  }
  Pipeline* operator[](const char* e) const { return at.at(e).get(); }
};

// `fits`: how many motions may reach a tile before it is swept again; `most`: how many of them it lists, or the study's.
void lookup(Device& d, const Kernels& k, const File& f, const std::string& name, u32 rounds, bool timed, u32 fits = kGiven,
            u32 most = 0, std::vector<std::uint8_t>* picture_bytes = nullptr, bool inked = false) {
  const u32 tw = (f.w + kTile - 1) / kTile, th = (f.h + kTile - 1) / kTile, tiles = tw * th, layers = f.glass ? 2 : 1;
  const Params params{f.w, f.h, tw, th, f.knobs[0], f.knobs[2], most ? most : u32(f.knobs[1]), u32(f.knobs[3]), 2, f.glass, fits};
  u32 view = ~0u;
  const auto& ocio = frame::detail::kOcio;
  for (std::size_t i = 0; i < ocio.count; ++i)
    if (std::string(ocio.views[i].name).find("AgX") != std::string::npos) view = ocio.views[i].shader_id;
  ASSERT_NE(view, ~0u) << "no AgX view in this build";

  Builder b;
  std::vector<std::function<bool(List&, u32)>> record;
  const PassGraph* graph = nullptr;
  constexpr u32 C = kStageCompute;
  std::vector<std::pair<u32, std::span<const char>>> uploads;
  const auto upload = [&](std::span<const char> bytes) {
    const u32 s = b.stream(bytes.size());
    uploads.emplace_back(s, bytes);
    return s;
  };
  std::vector<char> tables(16 + ocio.table_floats * 4);
  std::memcpy(tables.data() + 16, ocio.table, ocio.table_floats * 4);
  const u32 tab = upload(tables), par = upload({reinterpret_cast<const char*>(&params), sizeof params});

  // A still overlay in stripes: clear, half there, opaque, and one whose coverage runs across it.
  const auto ink = [&](std::size_t p) {
    const std::size_t x = p % f.w, band = x / 48 % 4;
    const float a = band == 0 ? 0 : band == 1 ? .5f : band == 2 ? 1 : float(x % 48) / 48;
    return std::array<float, 4>{.8f * a, .3f * a, .1f * a, a};
  };
  std::vector<_Float16> records;
  u32 overlay = ~0u;
  if (inked) {
    records.resize(std::size_t(f.w) * f.h * 8);
    for (std::size_t p = 0; p < std::size_t(f.w) * f.h; ++p) {
      const auto o = ink(p);
      for (std::size_t j = 0; j < 8; ++j) records[p * 8 + j] = _Float16(o[std::min<std::size_t>(j, 3)]);
    }
    overlay = upload({reinterpret_cast<const char*>(records.data()), records.size() * 2});
  }

  std::vector<u32> textures[2];
  for (int v = 0; v < 2; ++v)
    for (const auto& p : f.planes[v]) {
      const u32 t = b.texture(kTexCopyDst | kTexSampled, p.format, f.w, f.h);
      b.copy(upload(p.bytes), t);
      record.push_back([](List& l, u32 pass) { return l.copy(pass, 0, 0, 0); });
      textures[v].push_back(t);
    }
  const u32 refs = b.scratch(2 * kRef);
  for (int v = 0; v < 2; ++v) {
    b.compute({{refs, v ? RW : W, C}});
    for (u32 t : textures[v]) b.g.uses.push_back({t, R, C}), ++b.g.passes.back().useCount;
    record.push_back([&, v](List& l, u32 pass) {
      auto* e = l.compute(pass);
      if (!e) return false;
      RefPush p;
      p.to = e->address(0) + u64(v) * kRef;
      const auto h = [&](std::size_t i) { return i < textures[v].size() ? e->handle(1 + u32(i)) : 0; };
      // ow, s, motion by layer, near by layer, glass
      const u64 all[8] = {h(0), h(1), h(2), h(5), h(3), h(6), h(4), 0};
      std::copy_n(all, 8, p.handle);
      std::copy_n(f.time[v], 3, p.time);
      e->dispatch(k["csRefs"], &p, sizeof p, 1);
      return e->end(), true;
    });
  }

  const u64 lists = u64(tiles) * 2 * 2 * 2;  // view, layer, near and far
  const u32 own = b.scratch(u64(tiles) * 4 * kList), counts = b.scratch(lists * 4), given = b.scratch(lists * kGiven * 4),
            over = b.scratch(16), list = b.scratch(lists * kList), kinds = b.scratch(u64(tiles) * 4), queue = b.scratch((4 + u64(tiles)) * kKinds * 4),
            picture = b.texture(kTexStorage | kTexCopySrc, Format::RGBA32Float, f.w, f.h);
  std::vector<std::pair<std::string, u32>> stamps;  // the stage that ends there
  const auto stamp = [&](const std::string& stage) {
    if (!timed) return;
    stamps.emplace_back(stage, b.timestamp());
    record.push_back([](List& l, u32 pass) { return l.timestamp(pass); });
  };
  const auto push = [&, view](const PassEncoder& e, u32 pass) {
    Push p;
    const PassDecl& decl = graph->passes[pass];
    for (u32 i = 0; i < decl.useCount; ++i) {
      const u32 slot = graph->uses[decl.firstUse + i].slot;
      for (const auto& [s, to] : {std::pair{tab, &p.tables}, {par, &p.p}, {refs, &p.views}, {own, &p.own}, {counts, &p.counts}, {over, &p.over},
                                  {given, &p.given}, {list, &p.lists}, {kinds, &p.kinds}, {queue, &p.queue}, {overlay, &p.overlay}})
        if (s == slot) *to = e.address(i);
      if (slot == picture) p.picture = e.handle(i);
    }
    p.flags = view << 8 | 1;
    return p;
  };
  // A pass that reads the views, and the dispatches `body` gives it.
  const auto pass = [&](std::vector<gpu::testing::U> uses, std::function<void(PassEncoder&, Push&, u32)> body) {
    uses.insert(uses.end(), {{par, R, C}, {refs, R, C}, {tab, R, C}});
    for (const auto& v : textures) for (u32 t : v) uses.push_back({t, R, C});
    if (inked) uses.push_back({overlay, R, C});
    b.compute({});
    for (const auto& u : uses) b.g.uses.push_back({u.slot, u.access, u.stages}), ++b.g.passes.back().useCount;
    record.push_back([&, body = std::move(body)](List& l, u32 at) {
      auto* e = l.compute(at);
      if (!e) return false;
      Push p = push(*e, at);
      body(*e, p, at);
      return e->end(), true;
    });
  };
  std::vector<u32> starts;  // a list for each round: one holds only so many timestamps
  for (u32 round = 0; round < rounds; ++round) {
    starts.push_back(u32(b.g.passes.size()));
    stamp("start");
    for (const auto& [slot, bytes] : {std::pair{counts, lists * 4}, {over, u64(16)}, {kinds, u64(tiles) * 4}, {queue, u64(16 * kKinds)}}) {
      b.fill(slot);
      record.push_back([bytes](List& l, u32 at) { return l.fill(at, 0, bytes, 0); });
    }
    const auto each = [layers](auto&& go) {
      for (u32 v = 0; v < 2; ++v) for (u32 layer = 0; layer < layers; ++layer) go(v * 2 + layer);
    };
    pass({{own, W, C}}, [&, each](PassEncoder& e, Push& p, u32) {
      each([&](u32 which) { p.which = which, e.dispatch(k["csOwn"], &p, sizeof p, tw, th); });
    });
    stamp("own motions");
    pass({{own, R, C}, {counts, RW, C}, {given, W, C}, {over, RW, C}, {kinds, RW, C}}, [&, each](PassEncoder& e, Push& p, u32) {
      each([&](u32 which) { p.which = which, e.dispatch(k["csSweep"], &p, sizeof p, (tiles + 63) / 64); });
    });
    for (const char* kernel : {"csClear", "csAgain"})
      pass({{own, R, C}, {counts, R, C}, {given, RW, C}, {kinds, RW, C}, {over, R, C | kStageIndirect}}, [&, each, kernel](PassEncoder& e, Push& p, u32 at) {
        each([&](u32 which) { p.which = which, e.dispatchIndirect(k[kernel], &p, sizeof p, useOf(*graph, at, over), 0); });
      });
    stamp("sweep");
    pass({{own, R, C}, {counts, R, C}, {given, R, C}, {list, W, C}}, [&, each](PassEncoder& e, Push& p, u32) {
      each([&](u32 which) { p.which = which, e.dispatch(k["csLists"], &p, sizeof p, tiles, 2); });
    });
    stamp("lists");
    pass({{own, R, C}, {list, R, C}, {kinds, RW, C}, {queue, RW, C}}, [&](PassEncoder& e, Push& p, u32) {
      e.dispatch(k["csKinds"], &p, sizeof p, (tiles + 63) / 64);
    });
    stamp("kinds");
    const char* const shade[] = {"csStill", "csPlain", "csGeneral", "csGlass"};
    for (u32 i = 0; i < kKinds; ++i) {
      if (i == 3 && !f.glass) continue;
      // The kinds write different pixels: apart only so that each has a time of its own.
      pass({{list, R, C}, {kinds, R, C}, {queue, R, C | kStageIndirect}, {picture, i ? RW : W, C}}, [&, i, shade](PassEncoder& e, Push& p, u32 at) {
        e.dispatchIndirect(k[shade[i]], &p, sizeof p, useOf(*graph, at, queue), 16 * i);
      });
      stamp(shade[i]);
    }
  }
  const u32 out = b.readback(u64(f.w) * f.h * 16), outQueue = b.readback(16 * kKinds), outCounts = b.readback(lists * 4);
  for (const auto& [from, to, bytes] : {std::tuple{picture, out, u64(0)}, {queue, outQueue, u64(16 * kKinds)}, {counts, outCounts, lists * 4}}) {
    b.copy(from, to);
    record.push_back([bytes](List& l, u32 at) { return l.copy(at, 0, 0, bytes); });
  }
  const PassGraph g = b.lists(starts).build();
  graph = &g;
  std::vector<u64> times;
  gpu::battery::RunOptions o;
  if (timed) o.stamps = &times;
  const auto got = runGraph(d, g, [&](List& l, u32 p, Frame&) { return record[p](l, p); }, {out, outQueue, outCounts}, o, [&](Frame& frame) {
    for (const auto& [slot, bytes] : uploads) std::memcpy(frame.stream(g.slots[slot].key, bytes.size()).bytes.data(), bytes.data(), bytes.size());
  });
  ASSERT_EQ(got.size(), 3u);
  const auto args = gpu::battery::words(got[1]);
  const auto many = gpu::battery::words(got[2]);
  std::printf("%s: tiles still %u, plain %u, general %u, glass %u; most given %u%s\n", name.c_str(), args[0], args[4], args[8],
              args[12], *std::ranges::max_element(many), *std::ranges::max_element(many) > fits ? ", so swept again" : "");
  if (picture_bytes) *picture_bytes = got[0];
  if (testkit::runsKernels(d)) {
    const auto* c = reinterpret_cast<const float*>(got[0].data());
    double sum = 0, worst = 0;
    std::size_t over1 = 0, over4 = 0, values = std::size_t(f.w) * f.h * 3, where = 0;
    for (std::size_t p = 0; p < std::size_t(f.w) * f.h; ++p)
      for (std::size_t j = 0; j < 3; ++j) {
        double want = f.picture[p * 3 + j];
        if (inked) {
          const std::size_t at = p * 8;
          want = 255. * double(records[at + j]) + (1 - double(records[at + 3])) * want;
        }
        const double e = std::fabs(encode(c[p * 4 + j]) - want);
        sum += e, over1 += e > 1, over4 += e > 4;
        if (!(e <= worst)) worst = e, where = p;
      }
    std::printf("%s: codes from the CPU's: mean %.4f, largest %.1f at (%zu, %zu), over 1: %.4f%%, over 4: %.4f%%\n", name.c_str(), sum / double(values),
                worst, where % f.w, where / f.w, 100. * double(over1) / double(values), 100. * double(over4) / double(values));
    if (!most && fits == kGiven) EXPECT_LT(sum / double(values), .001);
    if (const char* to = std::getenv("PALLADION_LOOKUP_PICTURES")) {  // ours, the study's, and eight times the difference
      const auto ppm = [&](const std::string& kind, auto&& value) {
        std::ofstream file(std::string(to) + "/" + name + "." + kind + ".ppm", std::ios::binary);
        file << "P6\n" << f.w << ' ' << f.h << "\n255\n";
        for (std::size_t p = 0; p < std::size_t(f.w) * f.h; ++p)
          for (std::size_t j = 0; j < 3; ++j) file.put(char(std::clamp(value(p, j) + .5, 0., 255.)));
      };
      const auto ours = [&](std::size_t p, std::size_t j) { return encode(c[p * 4 + j]); };
      const auto theirs = [&](std::size_t p, std::size_t j) { return double(f.picture[p * 3 + j]); };
      ppm("gpu", ours), ppm("cpu", theirs), ppm("diff", [&](std::size_t p, std::size_t j) { return 8 * std::fabs(ours(p, j) - theirs(p, j)); });
    }
  }
  if (!timed) return;
  ASSERT_EQ(times.size(), stamps.size());
  std::vector<std::string> order;
  std::map<std::string, std::vector<double>> ms;
  double total = 0;
  for (std::size_t i = 0; i < times.size(); ++i) {
    if (stamps[i].first == "start") {
      total = 0;
      continue;
    }
    const double t = double(times[i] - times[i - 1]) / 1e6;
    if (ms.find(stamps[i].first) == ms.end()) order.push_back(stamps[i].first);
    ms[stamps[i].first].push_back(t), total += t;
    if (i + 1 == times.size() || stamps[i + 1].first == "start") ms["total"].push_back(total);
  }
  order.push_back("total");
  std::printf("%s: ms, median (least)", name.c_str());
  for (const auto& stage : order) {
    auto& v = ms[stage];
    v.erase(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 3));  // the first rounds warm up
    std::ranges::sort(v);
    std::printf(" | %s %.3f (%.3f)", stage.c_str(), v[v.size() / 2], v.front());
  }
  std::printf("\n");
}

TEST(ShutterLookup, Views) {
  const char* paths = std::getenv("PALLADION_LOOKUP_VIEWS");
  if (!paths) GTEST_SKIP() << "PALLADION_LOOKUP_VIEWS names no views";
  const char* n = std::getenv("PALLADION_LOOKUP_ROUNDS");
  const bool timed = n != nullptr;
  auto o = testkit::options();
  PLD_GPU_OPEN(d, o);
  if (timed) ASSERT_TRUE(testkit::unvalidated(*d));
  const Kernels k(*d);
  ASSERT_FALSE(HasFailure());
  std::stringstream all(paths);
  for (std::string path; std::getline(all, path, ':');) {
    const std::string name = path.substr(path.rfind('/') + 1);
    const File f = load(path);
    if (!timed) {
      lookup(*d, k, f, name, 1, false);
      lookup(*d, k, f, name + " under an overlay", 1, false, kGiven, 0, nullptr, true);
      // Tiles forced over full: another picture, perhaps, but the same one each time.
      for (u32 fits : {1u, 8u}) {
        std::vector<std::uint8_t> first, again;
        const std::string row = name + " fits " + std::to_string(fits);
        for (auto* to : {&first, &again}) ASSERT_NO_FATAL_FAILURE(lookup(*d, k, f, row, 4, false, fits, 0, to));
        EXPECT_EQ(first, again) << row;
      }
      continue;
    }
    for (bool inked : {false, true})
      lookup(*d, k, f, inked ? name + " under an overlay" : name, u32(std::atoi(n)), true, kGiven, 0, nullptr, inked);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
