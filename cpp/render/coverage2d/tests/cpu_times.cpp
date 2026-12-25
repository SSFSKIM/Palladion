// pld-n5-cpu-times HEIGHT[@FRAME] LAPS FILE...: what the CPU executor takes for a frame of each package (.pldn, or not built
// yet), one thread, the middle of LAPS, by its phases; and a digest of all that it wrote (records, ids, keys, counts), which a
// change that is only faster keeps. For direction, not as a result.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using namespace palladion::render::coverage2d;

uint64_t cpu_ns() {
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
}
uint64_t digest(const CpuStep& step) {
  uint64_t bits = 0xcbf29ce484222325u;
  const auto put = [&](uint64_t v) { bits = (bits ^ v) * 0x100000001b3u, bits ^= bits >> 29; };
  const Coverage v = step.view();
  for (uint32_t w : v.words) put(w);
  for (size_t t = 0; t < v.index.size(); ++t) {
    const Index& i = v.index[t];
    put(i.offset), put(i.length);
    for (const auto k : i.key) put(uint64_t(k));
    if (!i.length) continue;
    const TileCounts& c = step.counts()[t];
    for (uint64_t n : {uint64_t(c.entries), uint64_t(c.edged), uint64_t(c.simple), uint64_t(c.complex), uint64_t(c.levels), uint64_t(c.grouped), uint64_t(c.masks), uint64_t(c.deepest)}) put(n);
  }
  return bits;
}

void run(const std::filesystem::path& file, int height, long at, int laps) {
  std::ifstream in(file, std::ios::binary);
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
  ir::Diagnostics d;
  const auto must = [&](auto&& made) {
    if (made) return std::move(made);
    std::string all;
    for (const auto& x : d.items()) all += x.message + "; ";
    throw std::runtime_error(all);
  };
  if (file.extension() != ".pldn") bytes = must(ir::build_package(bytes, d))->file;
  const auto opened = must(scene::OpenedScene::open(std::move(bytes), d));
  const auto frame = must(scene::Worker(opened).describe(at, {1}, d));
  const auto& size = frame->view->frame_size;
  const int width = std::max(1, int(std::lround(double(height) * size[0] / size[1])));
  const CpuResources resources = [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  CpuExecutor by;
  for (size_t step = 0; step < frame->overlay.size(); ++step) {
    if (!frame->overlay[step]) continue;
    std::vector<uint64_t> whole;
    std::vector<std::array<uint64_t, 4>> phases;
    uint64_t made = 0;
    for (int lap = 0; lap < 2 * laps; ++lap) {
      CpuFrame f(frame, width, height, resources);
      CpuProfile p{};
      const auto start = cpu_ns();
      const CpuStep& s = f.sizes(step, by, lap % 2 ? &p : nullptr);
      const auto took = cpu_ns() - start;
      if (lap % 2) phases.push_back({p.geometry_ns, p.lists_ns, p.tiles_ns, p.pack_ns});
      else whole.push_back(took);
      if (!lap) made = digest(s);
    }
    const auto middle = [&](auto&& of) {
      std::vector<uint64_t> v;
      for (size_t i = 0; i < size_t(laps); ++i) v.push_back(of(i));
      std::ranges::nth_element(v, v.begin() + laps / 2);
      return double(v[size_t(laps / 2)]) / 1e6;
    };
    std::printf("%s frame=%ld step=%zu %dx%d draws=%zu ms=%.2f geometry=%.2f lists=%.2f tiles=%.2f pack=%.2f digest=%016llx\n", file.stem().c_str(), at, step, width, height,
                frame->overlay[step]->draws.size(), middle([&](size_t i) { return whole[i]; }), middle([&](size_t i) { return phases[i][0]; }), middle([&](size_t i) { return phases[i][1]; }),
                middle([&](size_t i) { return phases[i][2]; }), middle([&](size_t i) { return phases[i][3]; }), static_cast<unsigned long long>(made));
    std::fflush(stdout);
  }
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 4) throw std::runtime_error("usage: pld-n5-cpu-times HEIGHT[@FRAME] LAPS FILE...");
  const std::string size = argv[1];
  const auto at = size.find('@');
  for (int i = 3; i < argc; ++i) run(argv[i], std::stoi(size), at == std::string::npos ? 0 : std::stol(size.substr(at + 1)), std::max(1, std::stoi(argv[2])));
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-n5-cpu-times: %s\n", e.what());
  return 1;
}
