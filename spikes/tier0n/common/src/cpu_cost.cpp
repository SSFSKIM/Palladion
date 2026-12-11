// tier0n-judge-cpucost FILE.pdl [--every N] [--scale S] [--repeat R]: what the lifted identity rule could buy a CPU
// builder, in core-ms a frame (the offline CPU path runs one frame per core). One thread each, arms interleaved with
// their order rotating every repeat: production's StripBuilder, FXP's builder (float32 setup: no binary64), FXP's
// builder (binary64 setup), and C0+'s FastBuilder (production's function, restructured). Medians over frames of the
// per-frame median. Untimed unless run under tools/measure.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/cpu/fast.h"
#include "tier0n/fxp.h"

using namespace palladion;
namespace t0 = palladion::render::tier0;

namespace {
double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v[v.size() / 2];
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return std::fprintf(stderr, "usage: tier0n-judge-cpucost FILE.pdl [--every N] [--scale S] [--repeat R]\n"), 2;
  int every = 10, repeat = 5;
  float scale = 1;
  for (int i = 2; i + 1 < argc; i += 2) {
    std::string k = argv[i];
    if (k == "--every") every = std::stoi(argv[i + 1]);
    else if (k == "--scale") scale = std::stof(argv[i + 1]);
    else if (k == "--repeat") repeat = std::stoi(argv[i + 1]);
  }
  const perf::pdl::File file = perf::pdl::read(argv[1]);
  t0::ThreadPool one(1);
  t0::StripBuilder prod(one);
  tier0n::fxp::FxpBuilder fxp(one);
  tier0n::cpu::FastBuilder fast(1);
  const char* names[4] = {"production", "fxp_float_setup", "fxp_binary64_setup", "c0plus"};
  std::vector<std::vector<double>> per(4);
  t0::StripBuffer sb;
  for (uint32_t f = 0; f < file.frame_count; f += uint32_t(std::max(1, every))) {
    const t0::DisplayList dl = perf::pdl::frame(file, f, scale);
    std::vector<std::vector<double>> t(4);
    for (int r = 0; r < repeat; ++r)
      for (int k = 0; k < 4; ++k) {
        const int arm = (k + r) % 4;
        const double t0 = now_ms();
        if (arm == 0) prod.build(dl, t0::Config{}, sb);
        else if (arm == 1) fxp.build(dl, t0::Config{}, sb, 8, true);
        else if (arm == 2) fxp.build(dl, t0::Config{}, sb, 8, false);
        else fast.build(dl, t0::Config{}, sb);
        t[size_t(arm)].push_back(now_ms() - t0);
      }
    for (int k = 0; k < 4; ++k) per[size_t(k)].push_back(median(t[size_t(k)]));
  }
  const std::string name = std::string(argv[1]).substr(std::string(argv[1]).find_last_of('/') + 1);
  const double base = median(per[0]);
  std::printf("{\"workload\": \"%s\", \"scale\": %g, \"frames\": %zu, \"repeat\": %d, \"threads\": 1", name.c_str(), double(scale),
              per[0].size(), repeat);
  for (int k = 0; k < 4; ++k) std::printf(", \"%s_ms\": %.3f, \"%s_ratio\": %.3f", names[k], median(per[size_t(k)]), names[k], median(per[size_t(k)]) / base);
  std::printf("}\n");
  return 0;
}
