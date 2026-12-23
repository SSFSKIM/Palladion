// The GPU time of a frame that only reads kept pictures of its layers (coverage2d_layers.slang), and how far its pixels are
// from the CPU's. Alone on the machine, with the clocks held and without validation, as pld-n5-compose-times.
//
//   pld-n5-layers-gpu LAPS FILE...     each as pld-n5-layers keep:FILE wrote it
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#include "../../../gpu/tests/builder.h"
#include "layers_file.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"

using namespace palladion;
using render::coverage2d::layers_file::LayersFile;

int main(int argc, char** argv) try {
  if (argc < 3) throw std::invalid_argument("LAPS FILE...");
  const int laps = std::stoi(argv[1]);
  std::string why;
  const auto device = gpu::testkit::open(gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  struct Push {
    uint64_t rows, words, cells, pixels, words8, data8;
    uint32_t width, height, count, columns;
  };
  struct Arm {
    const char* entry;
    uint32_t x, y;
    std::shared_ptr<gpu::Pipeline> pipeline;
  };
  std::vector<Arm> arms{{"layers", 8, 8, {}}, {"layersNarrow", 8, 8, {}}, {"layersOneTap", 8, 8, {}}, {"layersNoRead", 8, 8, {}}};
  for (Arm& a : arms)
    if (!(a.pipeline = device->computePipeline({render::coverage2d::bin::shaders::coverage2d_layers(), a.entry, a.entry}))) throw std::runtime_error(a.entry);
  for (int n = 2; n < argc; ++n) {
    const LayersFile file = LayersFile::read(argv[n]);
    const uint32_t columns = (file.width + 15) / 16, down = (file.height + 15) / 16;
    using namespace gpu;
    using gpu::testing::R;
    using gpu::testing::W;
    gpu::testing::Builder b;
    std::vector<uint32_t> words8, data8;
    for (const uint32_t w : file.words) {
      namespace lf = render::coverage2d::layers_file;
      const uint32_t kind = w & 7;
      const auto* c = file.cells.data() + (w >> 4);
      words8.push_back((w & 15) | uint32_t(data8.size()) << 4);
      const auto wide = [&](const std::array<uint16_t, 4>& v) { data8.push_back(v[0] | uint32_t(v[1]) << 16), data8.push_back(v[2] | uint32_t(v[3]) << 16); };
      if (kind != lf::kFull) {
        const uint32_t n = kind == lf::kEmpty ? 0 : kind == lf::kOne ? 1 : (2u << (kind - lf::kEighth)) + 1;
        for (uint32_t i = 0; i < n * n; ++i) wide(c[i]);
        continue;
      }
      constexpr size_t kCells = (lf::kTile + 2 * lf::kBorder) * (lf::kTile + 2 * lf::kBorder);
      std::array<uint16_t, 4> lo = c[0], span = c[0];
      for (size_t i = 0; i < kCells; ++i) for (size_t k = 0; k < 4; ++k) lo[k] = std::min(lo[k], c[i][k]), span[k] = std::max(span[k], c[i][k]);
      for (size_t k = 0; k < 4; ++k) span[k] = uint16_t(span[k] - lo[k]);
      while (data8.size() % 4) data8.push_back(0);
      words8.back() = (w & 15) | uint32_t(data8.size()) << 4;
      wide(lo), wide(span);
      for (size_t i = 0; i < kCells; ++i) {
        uint32_t v = 0;
        for (size_t k = 0; k < 4; ++k) v |= (span[k] ? (uint32_t(c[i][k] - lo[k]) * 255 + span[k] / 2) / span[k] : 0) << 8 * k;
        data8.push_back(v);
      }
    }
    constexpr int kInputs = 5;
    const uint64_t sizes[kInputs] = {file.rows.size() * sizeof file.rows[0], file.words.size() * 4, file.cells.size() * 8, words8.size() * 4, data8.size() * 4};
    const void* data[kInputs] = {file.rows.data(), file.words.data(), file.cells.data(), words8.data(), data8.data()};
    uint32_t from[kInputs], held[kInputs];
    for (int i = 0; i < kInputs; ++i) from[i] = b.stream(sizes[i]), held[i] = b.scratch(sizes[i]);
    const uint64_t bytes = uint64_t(columns) * down * 256 * 8;
    const uint32_t pixels = b.scratch(bytes), back = b.readback(bytes * arms.size());
    for (int i = 0; i < kInputs; ++i) b.copy(from[i], held[i]);
    struct Lap {
      uint32_t before, after;
    };
    std::vector<std::vector<Lap>> times(arms.size());
    const auto draw = [&] { return b.compute({{held[0], R, kStageCompute}, {held[1], R, kStageCompute}, {held[2], R, kStageCompute}, {held[3], R, kStageCompute}, {held[4], R, kStageCompute}, {pixels, W, kStageCompute}}); };
    for (size_t a = 0; a < arms.size(); ++a) draw(), b.copy(pixels, back);
    for (int lap = 0; lap < laps; ++lap)
      for (auto& t : times) {
        const uint32_t before = b.timestamp();
        draw();
        t.push_back({before, b.timestamp()});
      }
    const auto graph = b.build();
    const auto f = testkit::admit(*device, graph);
    if (!f) throw std::runtime_error("not admitted");
    for (int i = 0; i < kInputs; ++i) std::memcpy(f->stream(graph.slots[from[i]].key, sizes[i]).bytes.data(), data[i], sizes[i]);
    auto rec = device->record(f, graph);
    std::vector<std::array<uint16_t, 4>> got;
    rec->onSegment([&, r = rec.get()](SegmentEvent&) {
      const auto s = r->readback(back);
      got.resize(s.size() / 8);
      std::memcpy(got.data(), s.data(), got.size() * 8);
    });
    auto* l = rec->list(0);
    uint32_t pass = 0;
    const auto check = [&](bool ok) { if (!ok) throw std::runtime_error("refused: " + std::string(rec->refusal())); };
    check(l);
    for (int i = 0; i < kInputs; ++i) check(l->copy(pass++, 0, 0, sizes[i]));
    const auto dispatch = [&](const Arm& a) {
      auto* e = l->compute(pass++);
      check(e);
      const Push push{e->address(0), e->address(1), e->address(2), e->address(5), e->address(3), e->address(4), file.width, file.height, uint32_t(file.rows.size()), columns};
      e->dispatch(a.pipeline.get(), &push, sizeof push, (file.width + a.x - 1) / a.x, (file.height + a.y - 1) / a.y, 1);
      e->end();
    };
    for (size_t a = 0; a < arms.size(); ++a) dispatch(arms[a]), check(l->copy(pass++, 0, a * bytes, bytes));
    for (int lap = 0; lap < laps; ++lap)
      for (const Arm& a : arms) check(l->timestamp(pass++)), dispatch(a), check(l->timestamp(pass++));
    check(l->end());
    const SegmentRef sr{rec, 0};
    const auto serial = device->submit({&sr, 1});
    if (!serial) throw std::runtime_error("submit refused");
    device->wait(serial);
    std::printf("%s: %u x %u, %zu layers, %.1f MB, %.1f with 8 bits in the full tiles\n", argv[n], file.width, file.height, file.rows.size(), double(sizes[1] + sizes[2]) * 1e-6, double(sizes[3] + sizes[4]) * 1e-6);
    for (size_t a = 0; a < arms.size(); ++a) {
      std::vector<double> ms;
      for (const Lap& t : times[a]) {
        const auto x = rec->timestamp(t.before), y = rec->timestamp(t.after);
        if (x && y) ms.push_back(double(*y - *x) * 1e-6);
      }
      std::ranges::sort(ms);
      double sum = 0;
      int most = 0;
      uint64_t over = 0;
      for (uint32_t y = 0; y < file.height; ++y)
        for (uint32_t x = 0; x < file.width; ++x) {
          const auto& p = got.at(a * bytes / 8 + 256 * (size_t(y / 16) * columns + x / 16) + 16 * (y % 16) + x % 16);
          int off = 0;
          for (size_t i = 0; i < 4; ++i) off = std::max(off, std::abs(int(p[i]) - int(file.expected[size_t(y) * file.width + x][i])));
          sum += off, most = std::max(most, off), over += off > 257;
        }
      if (!ms.empty()) std::printf("  %-12s least %.3f median %.3f ms;", arms[a].entry, ms.front(), ms[ms.size() / 2]);
      std::printf(" off by %.4f of 255 in the mean, %.2f at most, %llu pixels by more than 1\n", sum / 257 / double(file.expected.size()), most / 257., (unsigned long long)over);
    }
    std::fflush(stdout);
    f->release();
  }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
