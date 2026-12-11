// K5.e probe (evidence, never pushed): CPU-only. Per frame of a PDL at one scale: the strip build,
// the words and paints sizes GpuResolve::record packs, and the time of its pack (insert into a
// slot's words_host, slots rotating). Then a replay of VkDev::stage's chunk pool over the exact
// sequence pld-tier0-gpu replay stages (sustain loop, then the pipelined loop), with completion
// modelled as "every submission but the last `lag` complete at each collect".
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

using namespace palladion;
using namespace palladion::render::tier0;

static double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Pool {  // VkDev::stage / collect / submit's chunk bookkeeping
  struct Chunk { int id; uint64_t size, used; uint64_t serial; };
  std::vector<Chunk> chunks, freeChunks;
  std::deque<Chunk> busy;
  uint64_t serial = 0, done = 0, floor_done = 0;
  int ids = 0;
  uint64_t allocs = 0, alloc_bytes = 0;
  int lag = 0;
  void collect() {
    done = std::max(floor_done, serial > uint64_t(lag) ? serial - uint64_t(lag) : 0);
    while (!busy.empty() && busy.front().serial <= done) { freeChunks.push_back(busy.front()); busy.pop_front(); }
  }
  void stage(uint64_t size) {
    size = (size + 15) & ~uint64_t(15);
    if (chunks.empty() || chunks.back().used + size > chunks.back().size) {
      collect();
      Chunk c;
      auto it = std::find_if(freeChunks.begin(), freeChunks.end(), [&](const Chunk& f) { return f.size >= size; });
      if (it != freeChunks.end()) { c = *it; freeChunks.erase(it); }
      else { c = {++ids, std::max<uint64_t>(4ull << 20, size), 0, 0}; ++allocs; alloc_bytes += c.size; }
      c.used = 0;
      chunks.push_back(c);
    }
    chunks.back().used += size;
  }
  void submit() {
    ++serial;
    for (auto& c : chunks) { c.serial = serial; busy.push_back(c); }
    chunks.clear();
  }
};

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: k5e-probe FILE.pdl [scale] [threads]\n"); return 2; }
  perf::pdl::File file = perf::pdl::read(argv[1]);
  const float scale = argc > 2 ? std::stof(argv[2]) : 1.f;
  const int threads = argc > 3 ? std::stoi(argv[3]) : 0;
  ThreadPool pool(threads);
  StripBuilder builder(pool);
  const Config cfg{Mode::Hybrid64, 64, nullptr, 0.05f};
  StripBuffer sb;
  std::vector<uint64_t> words(file.frame_count), paints(file.frame_count);
  std::vector<std::vector<uint32_t>> host(3);
  std::vector<double> build_ms, pack_ms;
  for (uint32_t fr = 0; fr < file.frame_count; ++fr) {
    builder.build(perf::pdl::frame(file, fr, scale), cfg, sb);
    uint64_t w = sb.tiles.size() + sb.commands.size() + sb.data.size() + sb.simple.size() + sb.complex.size();
    words[fr] = w * 4;
    paints[fr] = sb.paints.size() * sizeof(Paint);
    auto& h = host[fr % 3];
    double t0 = now_ms();
    h.clear();
    for (const std::vector<uint32_t>* v : {&sb.tiles, &sb.commands, &sb.data, &sb.simple, &sb.complex}) h.insert(h.end(), v->begin(), v->end());
    double t1 = now_ms();
    build_ms.push_back(sb.stats.total_ms);
    pack_ms.push_back(t1 - t0);
    std::printf("{\"frame\": %u, \"words_bytes\": %llu, \"paints_bytes\": %llu, \"build_ms\": %.3f, \"pack_ms\": %.3f}\n", fr,
                (unsigned long long)words[fr], (unsigned long long)paints[fr], sb.stats.total_ms, t1 - t0);
  }
  // pld-tier0-gpu replay's staging sequence: samples (12) x sustain (20), then every frame once.
  const size_t n = file.frame_count, samples = std::min<size_t>(n, 12);
  for (int lag : {0, 1, 2, 3}) {
    Pool p;
    p.lag = lag;
    auto frame_upload = [&](uint32_t fr) { p.stage(words[fr]); if (paints[fr]) p.stage(paints[fr]); p.stage(256); p.submit(); };
    for (size_t k = 0; k < samples; ++k) {
      for (int r = 0; r < 20; ++r) frame_upload(uint32_t(k * n / samples));
      p.floor_done = p.serial;  // dev->wait(serials.back()) after each sample: everything completes
    }
    uint64_t a0 = p.allocs, b0 = p.alloc_bytes;
    std::string per;
    for (uint32_t fr = 0; fr < n; ++fr) {
      uint64_t before = p.allocs;
      frame_upload(fr);
      per += p.allocs > before ? "A" : ".";
    }
    std::printf("{\"lag\": %d, \"sustain_allocs\": %llu, \"sustain_alloc_mb\": %.1f, \"pipelined_allocs\": %llu, \"pipelined_alloc_mb\": %.1f, \"free_chunks_end\": %zu, \"pattern\": \"%s\"}\n",
                lag, (unsigned long long)a0, b0 / 1048576.0, (unsigned long long)(p.allocs - a0), (p.alloc_bytes - b0) / 1048576.0,
                p.freeChunks.size() + p.busy.size(), per.c_str());
  }
  auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
  std::printf("{\"build_ms_median\": %.3f, \"pack_ms_median\": %.3f, \"threads\": %d}\n", med(build_ms), med(pack_ms), pool.size());
}
