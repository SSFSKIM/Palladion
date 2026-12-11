// tier0n-g1: G1 (production's strip builder on the GPU) against production's CPU builder.
//
//   tier0n-g1 check FILE.pdl [--frames LIST|all|every:N] [--scales 1,2] [--wide 64] [--resolve]
//       per frame: G1's strip buffer against production's (same_content: every field, byte for byte); on a
//       difference, the first one named by tier0n::compare. --resolve also runs production's CPU mirror on both and
//       requires identical overlays. Exit 0 when every frame is identical.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "g1.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "tier0n/compare.h"

using namespace palladion;
using namespace palladion::render::tier0;

namespace {

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) v.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return v;
}

std::vector<uint32_t> frames_of(const std::string& spec, uint32_t n) {
  std::vector<uint32_t> f;
  if (spec == "all") {
    for (uint32_t i = 0; i < n; ++i) f.push_back(i);
  } else if (spec.rfind("every:", 0) == 0) {
    uint32_t k = uint32_t(std::stoul(spec.substr(6)));
    for (uint32_t i = 0; i < n; i += k) f.push_back(i);
  } else {
    for (auto& s : split(spec)) f.push_back(uint32_t(std::stoul(s)));
  }
  return f;
}

struct Args {
  std::string cmd, file, frames = "all", scales = "1";
  int wide = 64;
  bool resolve = false, validation = false;
};

int cmd_check(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  tier0n::gpu::Options o;
  o.validation = a.validation;
  auto dev = tier0n::gpu::vulkan(o);
  std::printf("device: %s | %s\n", dev->info().adapter.c_str(), dev->info().driver.c_str());
  tier0n::g1::Builder g1(*dev, file.paths);
  ThreadPool pool(0);
  StripBuilder prod(pool);
  int bad = 0, done = 0, retries = 0;
  for (auto& ss : split(a.scales)) {
    float scale = std::stof(ss);
    for (uint32_t f : frames_of(a.frames, file.frame_count)) {
      DisplayList dl = perf::pdl::frame(file, f, scale);
      Config cfg;
      cfg.wide_w = a.wide;
      StripBuffer want, got;
      prod.build(dl, cfg, want);
      tier0n::g1::Counts c;
      for (int attempt = 0;; ++attempt) {
        g1.set_frame(dl, cfg);
        auto* e = dev->begin();
        g1.record(e);
        dev->wait(dev->submit(e));
        if (!g1.finish(c)) break;
        ++retries;
        if (attempt > 8) throw std::runtime_error("g1: still overflowing after 8 retries");
      }
      g1.read(got);
      bool same = want.same_content(got);
      std::string why = same ? "" : tier0n::compare(want, got);
      if (!same && why.empty()) why = "same decoded content, different layout";
      std::string rv;
      if (a.resolve) {
        Overlay ow, og;
        resolve(want, pool, ow);
        resolve(got, pool, og);
        rv = tier0n::compare(ow, og);
      }
      bool ok = same && rv.empty();
      bad += !ok;
      ++done;
      std::printf("scale %s frame %u: %s%s%s | items %u segs<=%u pairs %u pieces %u data %u cmds %u complex %u\n",
                  ss.c_str(), f, ok ? "identical" : "DIFFERENT: ", why.c_str(), rv.empty() ? "" : (" overlay: " + rv).c_str(),
                  c.items, c.seg_bound, c.pairs, c.pieces, c.data, c.cmds, c.complex);
      std::fflush(stdout);
    }
  }
  std::printf("%d of %d frames identical (%d overflow retries)\n", done - bad, done, retries);
  return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    Args a;
    if (argc < 3) {
      std::fprintf(stderr, "usage: tier0n-g1 check FILE.pdl [--frames LIST] [--scales LIST] [--wide W] [--resolve]\n");
      return 2;
    }
    a.cmd = argv[1];
    a.file = argv[2];
    for (int i = 3; i < argc; ++i) {
      std::string s = argv[i];
      auto next = [&]() -> std::string {
        if (i + 1 >= argc) throw std::runtime_error(s + " needs a value");
        return argv[++i];
      };
      if (s == "--frames") a.frames = next();
      else if (s == "--scales") a.scales = next();
      else if (s == "--wide") a.wide = std::stoi(next());
      else if (s == "--resolve") a.resolve = true;
      else if (s == "--validation") a.validation = true;
      else throw std::runtime_error("unknown option " + s);
    }
    if (a.cmd == "check") return cmd_check(a);
    std::fprintf(stderr, "unknown command %s\n", a.cmd.c_str());
    return 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-g1: %s\n", e.what());
    return 2;
  }
}
