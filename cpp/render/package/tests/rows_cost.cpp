// What a call that gives rows takes of a GPU, against what the builder counted for it: the numbers behind rows_cost() in
// ../src/rows.cpp. A call is one thread, so a dispatch lasts as long as its longest, and then by what all of them do. By hand, in no gate:
//   rows-cost write <file>   compiles the types below, where the compiler is
//   rows-cost time <file> [calls]   times them, each at up to so many calls, on a quiet GPU under tools/measure (--hold-clocks on NVIDIA)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/render/package/rows.h"
#include "palladion/shaderc/client.h"
#include "palladion/shaderc/kernels.h"
#include "timed_graph.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;
namespace wire = palladion::shaderc::wire;
namespace rows = palladion::render::package;
using gpu::Access;

constexpr std::uint32_t kPoints = 1 << 18;

struct Case {
  const char* name;
  std::string text;
};
std::string walk(int steps, const std::string& body) {
  return "import palladion.shader;\nstruct R : IDataRow {\n struct Params { Points skin; float a; float b; float3 ink; };\n struct Row { float3 x; };\n static const uint run = 1;\n"
         " static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {\n  float3 x = p.ink * float(at.run);\n  for (int k = 0; k < " + std::to_string(steps) + "; ++k) { " + body + " }\n  rows.put({ x });\n }\n};\n";
}
const std::vector<Case>& cases() {
  static const std::vector<Case> all = {
      {"16 products and sums", walk(16, "x = x * p.ink + p.b;")},
      {"1024 products and sums", walk(1024, "x = x * p.ink + p.b;")},
      {"65536 products and sums", walk(65536, "x = x * p.ink + p.b;")},
      {"16384 sines", walk(16384, "x = sin(x * p.a + p.b);")},
      {"16384 of random", walk(16384, "x.x += random(seed, uint(k), int3(int(at.run), k, int(x.x)));")},
      {"4096 roots and divisions", walk(4096, "x = sqrt(abs(x) + p.a) / (abs(x.yzx) + p.b);")},
      {"4096 points one after another", walk(4096, "x += p.skin.at(int(at.run) + k).place;")},
      {"4096 points far apart", walk(4096, "x += p.skin.at(int(random(seed, 0u, int3(int(at.run), k, 0)) * 262143.0)).place;")},
      {"4096 points, each found by the last", walk(4096, "x += p.skin.at(int(frac(abs(x.x) * 977.0) * 262143.0)).place;")},
  };
  return all;
}

int write(const char* path) {
  std::ofstream out(path, std::ios::binary);
  for (const Case& c : cases()) {
    wire::RequestT q;
    q.compile = std::make_unique<wire::CompileT>();
    q.compile->files.push_back(std::make_unique<wire::FileT>());
    q.compile->files[0]->path = "rows.slang", q.compile->files[0]->text = c.text;
    q.compile->type_name = "R", q.compile->rows = q.compile->metal = true, q.compile->frame_height = 8;
    const auto r = shaderc::Client::shared().ask(q);
    if (!r->compiled || r->compiled->codes.size() != 2) {
      std::printf("%s does not compile\n", c.name);
      if (r->compiled)
        for (const auto& m : r->compiled->messages) std::printf("  %u: %s\n", m->line, m->text.c_str());
      return 1;
    }
    flatbuffers::FlatBufferBuilder b;
    b.Finish(wire::Reply::Pack(b, r.get()));
    const std::uint32_t n = b.GetSize();
    out.write(reinterpret_cast<const char*>(&n), 4).write(reinterpret_cast<const char*>(b.GetBufferPointer()), n);
  }
  return out.good() ? 0 : 1;
}

struct Push {
  std::uint64_t params, points, eye, columns;
  std::uint32_t first, calls, runs, seed;
};

int time(const char* path, std::uint32_t most) {
  std::ifstream in(path, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(in)), {});
  std::string why;
  gpu::DeviceOptions options = testkit::options();
  auto d = testkit::open(options, &why);
  if (!d || !testkit::unvalidated(*d)) return std::printf("no device without validation: %s\n", why.c_str()), 1;
  std::printf("%-37s %10s %6s %8s %10s %10s %12s %14s\n", "", "operations", "reads", "calls", "least us", "median", "ns an op", "fs an op of all");
  std::size_t at = 0;
  for (const Case& c : cases()) {
    std::uint32_t n = 0;
    std::memcpy(&n, bytes.data() + at, 4);
    std::vector<std::uint8_t> one(bytes.begin() + std::ptrdiff_t(at + 4), bytes.begin() + std::ptrdiff_t(at + 4 + n));
    const std::unique_ptr<wire::ReplyT> reply(flatbuffers::GetRoot<wire::Reply>(one.data())->UnPack());
    at += 4 + n;
    auto m = std::make_shared<gpu::ShaderModule>();
    for (const auto& code : reply->compiled->codes)
      if (code->metal) m->msl.assign(reinterpret_cast<const char*>(code->code.data()), code->code.size());
      else m->spirv.assign(code->code.begin(), code->code.end());
    m->id = "rows-cost." + std::to_string(at), m->noContract = true;
    gpu::ShaderEntry e;
    e.name = reply->compiled->codes[0]->entry, e.threads[0] = shaderc::kRowsGroup;
    m->entries = {e};
    const auto pipe = d->computePipeline({m, e.name, c.name});
    if (!pipe) return std::printf("no pipeline of %s\n", c.name), 1;
    const double operations = double(reply->compiled->operations), reads = double(reply->compiled->texture_reads);
    for (const std::uint32_t calls : {1u, 32u, 1024u, 32768u, 1048576u}) {
      if (calls > most || operations * calls > 6e11) continue;
      Graph g;
      const std::uint32_t out = g.bytes(12ull * calls), values = g.bytes(64, gpu::Memory::Stream), mesh = g.bytes(24ull * kPoints, gpu::Memory::Stream), told = g.bytes(1024, gpu::Memory::Stream);
      g.g.slots[told].recorded = true;
      const auto C = gpu::kStageCompute;
      const std::vector<gpu::UseDecl> uses{{out, Access::Write, C}, {values, Access::Read, C}, {mesh, Access::Read, C}, {told, Access::Read, C}};
      g.pass(gpu::PassKind::Compute, uses);
      g.pass(gpu::PassKind::Timestamp, {});
      std::uint32_t times = 1;
      std::vector<double> got;
      Graph first = g;
      first.pass(gpu::PassKind::Compute, uses), first.pass(gpu::PassKind::Timestamp, {});
      gpu::PassGraph pg = first.done();
      for (std::uint32_t round = 0; round <= 7; ++round) {
        const Taken<double> t = time_graph(*d, pg, [&](gpu::List&, std::uint32_t p, gpu::PassEncoder* enc) {
          const auto to = enc->stream(told);
          if (p == 0) {
            rows::PointsInput points;
            points.positions = enc->address(mesh), points.count = kPoints, points.stride = 24;
            rows::RowsColumn column;
            column.base = enc->address(out), column.stride = 12;
            for (int k = 0; k < 4; ++k) column.least[k] = -1e30f, column.greatest[k] = 1e30f;
            std::memcpy(to.data(), &points, sizeof points), std::memcpy(to.data() + 512, &column, sizeof column);
          }
          const Push push{enc->address(values), enc->address(told), 0, enc->address(told) + 512, 0, calls, calls, 7};
          const std::uint32_t groups = (calls + shaderc::kRowsGroup - 1) / shaderc::kRowsGroup;
          enc->dispatch(pipe.get(), &push, sizeof push, std::min(groups, shaderc::kRowsAcross), (groups + shaderc::kRowsAcross - 1) / shaderc::kRowsAcross);
        }, [&](gpu::Frame& f) {
          const float v[] = {0.7f, 0.3f, 0.61f, 0.52f, 0.43f};
          std::memcpy(f.stream(pg.slots[values].key, 64).bytes.data(), v, sizeof v);
          auto to = f.stream(pg.slots[mesh].key, 24ull * kPoints).bytes;
          float* x = reinterpret_cast<float*>(to.data());
          for (std::uint32_t k = 0; k < 6 * kPoints; ++k) x[k] = float(k % 97) * 0.01f;
        });
        if (!t.value) return std::printf("%s: %s\n", c.name, t.error.c_str()), 1;
        if (round) {
          got.push_back(*t.value / times);
          continue;
        }
        times = std::uint32_t(std::clamp(1e7 / *t.value, 1.0, 100.0));
        Graph many = g;
        for (std::uint32_t r = 0; r < times; ++r) many.pass(gpu::PassKind::Compute, uses);
        many.pass(gpu::PassKind::Timestamp, {});
        pg = many.done();
      }
      std::ranges::sort(got);
      std::printf("%-37s %10.0f %6.0f %8u %10.1f %10.1f %12.3f %14.1f\n", c.name, operations, reads, calls, got.front() / 1e3, got[got.size() / 2] / 1e3, got.front() / operations, got.front() * 1e6 / operations / calls);
      std::fflush(stdout);
    }
  }
  return testkit::noErrors(*d) ? 0 : 1;
}

}  // namespace
}  // namespace palladion::graph::check

int main(int argc, char** argv) {
  using namespace palladion::graph::check;
  if (argc == 3 && std::string(argv[1]) == "write") return write(argv[2]);
  if (argc >= 3 && std::string(argv[1]) == "time") return time(argv[2], argc > 3 ? std::uint32_t(std::stoul(argv[3])) : 1u << 20);
  return std::printf("rows-cost write|time <file> [calls]\n"), 2;
}
