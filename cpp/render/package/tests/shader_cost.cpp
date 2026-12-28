// What an author's shader takes of a GPU, against what the builder counted for it (BakedShader.operations, texture_reads):
// the numbers behind cost() in ../src/node.cpp and Work in palladion/shaderc/spirv.h. By hand, in no gate:
//   shader-cost write <file>   compiles the shaders below, where the compiler is
//   shader-cost time <file>    times them, on a quiet GPU under tools/measure (--hold-clocks on NVIDIA)
//   shader-cost make <spv> ... how long the driver takes to make a pipeline of each kernel, and then of the same again (it knows it by then); with PALLADION_GPU_FIGURES=1
//                              the registers and the instructions of what it made too (docs/gpu-figures.md), and __GL_SHADER_DISK_CACHE=0
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/shaderc/client.h"
#include "palladion/shaderc/spirv.h"
#include "timed_graph.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;
namespace wire = palladion::shaderc::wire;
using gpu::Access;

constexpr std::uint32_t kRounds = 9;

struct Case {
  const char* name;
  std::string text;
  std::uint32_t reach = 0;
};
std::string effect(const std::string& body, const std::string& outside = "", const std::string& fields = "") {
  return "import palladion.shader;\n" + outside + "struct E : IFrameEffect {\n struct Params { float a; float b; float3 ink; " + fields +
         " };\n static float4 eval(Params p, FramePoint at, float4 c, uint seed) {\n" + body + "\n }\n};\n";
}
std::string filter(const std::string& body) {
  return "import palladion.shader;\nstruct E : IFrameFilter {\n struct Params { float a; float b; };\n static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {\n" + body + "\n }\n};\n";
}
std::string loop(int rounds, const std::string& body) {
  return effect("float3 x = c.rgb;\nfor (int k = 0; k < " + std::to_string(rounds) + "; ++k) { " + body + " }\nreturn float4(x, c.a);");
}
std::string box(int r) {
  const std::string s = std::to_string(r);
  return filter("float4 sum = float4(0);\nfor (int y = -" + s + "; y <= " + s + "; ++y) for (int x = -" + s + "; x <= " + s + "; ++x) sum += frame.load(int2(x, y));\nreturn sum * p.a;");
}
const std::string kField = R"(static float field(float2 at, uint seed, uint n) {
    const float2 c = floor(at), f = at - c, t = f * f * (3.0 - 2.0 * f);
    const int2 i = int2(c);
    const float a = random(seed, n, int3(i, 0)), b = random(seed, n, int3(i + int2(1, 0), 0));
    const float d = random(seed, n, int3(i + int2(0, 1), 0)), e = random(seed, n, int3(i + 1, 0));
    return lerp(lerp(a, b, t.x), lerp(d, e, t.x), t.y);
}
)";
const std::string kVignette = R"(const float d = saturate(dot(at.position, at.position) * 0.02 * p.a);
    const float n = random(seed, 0, int3(int2(floor(at.position / 0.02)), 0)) - 0.5;
    return float4(lerp(c.rgb, p.ink, d * d) * (1.0 + n * p.b), c.a))";
const std::string kGrade = R"(float3 e = (encoded(c.rgb) - 0.5) * p.a + 0.5;
    e = e * p.b + p.ink;
    const float y = dot(e, float3(0.2126, 0.7152, 0.0722));
    return float4(linear(lerp(float3(y), e, p.a)), c.a))";

const std::vector<Case>& cases() {
  static const std::vector<Case> all = {
      {"copy", effect("return c;")},
      {"vignette, grain", effect(kVignette + ";")},
      {"vignette, values in memory", effect(kVignette + " + p.more[5];", "", "float4 more[6];")},
      {"grade", effect(kGrade + ";")},
      {"grade, values in memory", effect(kGrade + " + p.more[5];", "", "float4 more[6];")},
      {"18 octaves of noise", effect("float v = 0.0, w = 0.5; float2 q = at.position * p.a;\nfor (int k = 0; k < 18; ++k) { v += w * field(q, seed, k); q *= 2.03; w *= 0.55; }\nreturn float4(c.rgb * (0.5 + v), c.a);", kField)},
      {"24 fields kept at once", effect(R"(float layer[24]; float total = 0.0;
    [ForceUnroll] for (int k = 0; k < 24; ++k) { layer[k] = field(at.position * p.a * (1.0 + 0.37 * float(k)), seed, uint(k)); total += layer[k]; }
    const float mean = total / 24.0; float3 sum = float3(0);
    [ForceUnroll] for (int j = 0; j < 24; ++j) { const float w = layer[j] - mean; sum += w * abs(w) * float3(layer[(j + 5) % 24], layer[(j + 11) % 24], layer[(j + 17) % 24]); }
    return float4(c.rgb * (1.0 + p.b * sum), c.a);)", kField)},
      {"256 products and sums", loop(256, "x = x * p.ink + p.b;")},
      {"64 of random", loop(64, "x.x += random(seed, uint(k), int3(at.pixel, int(x.x)));")},
      {"64 sines", loop(64, "x = sin(x * p.a + p.b);")},
      {"64 powers", loop(64, "x = pow(abs(x) + p.a, p.b);")},
      {"64 divisions", loop(64, "x = p.ink / (abs(x) + p.a);")},
      {"64 roots", loop(64, "x = sqrt(abs(x) + p.a);")},
      {"3 x 3 loads", box(1), 1},
      {"9 x 9 loads", box(4), 4},
      {"25 x 25 loads", box(12), 12},
      {"64 loads far apart", filter("float4 sum = float4(0);\nfor (int k = 0; k < 64; ++k) sum += frame.load(int2((float2(random(seed, 0, int3(at.pixel, k)), random(seed, 1, int3(at.pixel, k))) - 0.5) * 400.0));\nreturn sum * p.a;"), 200},
  };
  return all;
}

int write(const char* path) {
  std::ofstream out(path, std::ios::binary);
  for (const Case& c : cases()) {
    wire::RequestT q;
    q.compile = std::make_unique<wire::CompileT>();
    q.compile->files.push_back(std::make_unique<wire::FileT>());
    q.compile->files[0]->path = "look.slang", q.compile->files[0]->text = c.text;
    q.compile->type_name = "E", q.compile->metal = true, q.compile->frame_height = 8;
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

int time(const char* path) {
  std::ifstream in(path, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(in)), {});
  std::string why;
  gpu::DeviceOptions options = testkit::options();
  auto d = testkit::open(options, &why);
  if (!d || !testkit::unvalidated(*d)) return std::printf("no device without validation: %s\n", why.c_str()), 1;
  std::vector<std::unique_ptr<wire::ReplyT>> all;
  std::vector<std::shared_ptr<gpu::Pipeline>> pipes;
  std::size_t at = 0;
  for (const Case& c : cases()) {
    std::uint32_t n = 0;
    std::memcpy(&n, bytes.data() + at, 4);
    std::vector<std::uint8_t> one(bytes.begin() + std::ptrdiff_t(at + 4), bytes.begin() + std::ptrdiff_t(at + 4 + n));
    all.push_back(std::unique_ptr<wire::ReplyT>(flatbuffers::GetRoot<wire::Reply>(one.data())->UnPack()));
    at += 4 + n;
    auto m = std::make_shared<gpu::ShaderModule>();
    for (const auto& code : all.back()->compiled->codes)
      if (code->metal) m->msl.assign(reinterpret_cast<const char*>(code->code.data()), code->code.size());
      else m->spirv.assign(code->code.begin(), code->code.end());
    m->id = std::string("shader-cost.") + std::to_string(all.size()), m->noContract = true;
    gpu::ShaderEntry e;
    e.name = all.back()->compiled->codes[0]->entry, e.threads[0] = e.threads[1] = 8;
    m->entries = {e};
    pipes.push_back(d->computePipeline({m, e.name, c.name}));
    if (!pipes.back()) return std::printf("no pipeline of %s\n", c.name), 1;
  }
  for (const auto& [w, h] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}}) {
    std::vector<std::vector<double>> got(cases().size());
    // As many of each as take 20 ms, or a GPU that lowers its clock when it has little to do is timed at that.
    std::vector<std::uint32_t> times(cases().size(), 4);
    for (std::uint32_t round = 0; round <= kRounds; ++round)
      for (std::size_t k = 0; k < cases().size(); ++k) {
        const wire::CompiledT& c = *all[k]->compiled;
        std::uint32_t words = 0;
        for (const auto& f : c.fields) words += std::uint32_t(f->size) * f->elements;
        words += words & 1;
        const bool far = 4 * words > 80;
        Graph g;
        const std::uint32_t a = g.texture(gpu::Format::RGBA16Float, w, h), o = g.texture(gpu::Format::RGBA16Float, w, h), v = far ? g.bytes(4 * words, gpu::Memory::Stream) : 0;
        const auto C = gpu::kStageCompute;
        const auto pass = [&](std::uint32_t from, std::uint32_t to) {
          std::vector<gpu::UseDecl> u{{to, Access::Write, C}};
          if (from != to) u.push_back({from, Access::Read, C});
          if (far) u.push_back({v, Access::Read, C});
          g.pass(gpu::PassKind::Compute, u);
        };
        pass(a, a);  // what it reads is written first
        g.pass(gpu::PassKind::Timestamp, {});
        for (std::uint32_t r = 0; r < times[k]; ++r) pass(a, o);
        g.pass(gpu::PassKind::Timestamp, {});
        const gpu::PassGraph pg = g.done();
        std::vector<float> values(words, 0.7f);
        for (std::size_t x = 5; x < values.size(); ++x) values[x] = 0;
        const Taken<double> t = time_graph(*d, pg, [&](gpu::List&, std::uint32_t p, gpu::PassEncoder* e) {
          if (p == 0) return;
          std::array<std::uint32_t, 32> push{0, 0, w, h, w, h, 77, cases()[k].reach};
          std::size_t to = 8;
          const auto put = [&](std::uint64_t x) { std::memcpy(&push[to], &x, 8), to += 2; };
          if (far) put(e->address(2));
          else std::memcpy(&push[to], values.data(), 4 * words), to += words;
          put(e->handle(0)), put(e->handle(1));
          e->dispatch(pipes[k].get(), push.data(), std::uint32_t(4 * to), (w + 7) / 8, (h + 7) / 8);
        }, [&](gpu::Frame& f) {
          if (far) std::memcpy(f.stream(pg.slots[v].key, 4 * words).bytes.data(), values.data(), 4 * words);
        });
        if (!t.value) return std::printf("%s: %s\n", cases()[k].name, t.error.c_str()), 1;
        if (round) got[k].push_back(*t.value / times[k]);
        else times[k] = std::uint32_t(std::clamp(2e7 / (*t.value / times[k]), 1.0, 100.0));
      }
    const double pixels = double(w) * h;
    double base = 0;
    std::printf("%ux%u%28s %10s %6s %8s %8s %10s\n", w, h, "", "operations", "reads", "least us", "median", "fs each");
    for (std::size_t k = 0; k < cases().size(); ++k) {
      auto& v = got[k];
      std::sort(v.begin(), v.end());
      const double ns = v.front(), all_of = double(all[k]->compiled->operations) + shaderc::Work::kReadAsOperations * double(all[k]->compiled->texture_reads);
      if (!k) base = ns;
      std::printf("%-37s %10llu %6llu %8.1f %8.1f %10.0f\n", cases()[k].name, (unsigned long long)all[k]->compiled->operations, (unsigned long long)all[k]->compiled->texture_reads, ns / 1e3, v[v.size() / 2] / 1e3,
                  k ? (ns - base) / pixels / all_of * 1e6 : 0.0);
    }
  }
  return testkit::noErrors(*d) ? 0 : 1;
}

int make(int count, char** paths) {
  std::string why;
  auto d = testkit::open(testkit::options(), &why);
  if (!d || !testkit::unvalidated(*d)) return std::printf("no device without validation: %s\n", why.c_str()), 1;
  for (int k = 0; k < count; ++k) {
    std::ifstream in(paths[k], std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), {});
    if (bytes.size() < 20) return std::printf("%s is no kernel\n", paths[k]), 1;
    std::vector<double> took;
    for (int n = 0; n < 5; ++n) {
      auto m = std::make_shared<gpu::ShaderModule>();
      m->spirv.assign(bytes.begin(), bytes.end());
      m->id = std::string(paths[k]) + "." + std::to_string(n), m->noContract = true;
      gpu::ShaderEntry e;
      e.name = "csPackage", e.threads[0] = e.threads[1] = 8;
      m->entries = {e};
      const auto began = std::chrono::steady_clock::now();
      const auto made = d->computePipeline({m, e.name, m->id.c_str()});
      took.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
      if (!made) return std::printf("no pipeline of %s\n", paths[k]), 1;
    }
    const double first = took[0];
    std::sort(took.begin(), took.end());
    std::printf("%-60s %8zu bytes %9.1f ms, and %.1f again\n", paths[k], bytes.size(), first, took[2]);
    std::fflush(stdout);
  }
  return 0;
}

}  // namespace
}  // namespace palladion::graph::check

int main(int argc, char** argv) {
  using namespace palladion::graph::check;
  if (argc == 3 && std::string(argv[1]) == "write") return write(argv[2]);
  if (argc == 3 && std::string(argv[1]) == "time") return time(argv[2]);
  if (argc >= 3 && std::string(argv[1]) == "make") return make(argc - 2, argv + 2);
  return std::printf("shader-cost write|time <file>, make <spv> ...\n"), 2;
}
