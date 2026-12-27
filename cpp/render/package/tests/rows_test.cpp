// Rows by a shader on plain buffers: a type is compiled, opened from a package of itself alone and run, whole and in several dispatches,
// against the same rule worked out here.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/ir/container.h"
#include "palladion/ir/shader_source.h"
#include "palladion/render/package/rows.h"
#include "palladion/shaderc/client.h"

namespace palladion::render::package {
namespace {

namespace S = schema;
namespace W = shaderc::wire;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using V = std::array<double, 3>;

const std::string kInk = R"(import palladion.shader;
struct Ink : IDataRow {
    struct Params { Points skin; float lift; Points cloth; Eye eye; int3 turn; float by[20]; };
    struct Row { float3 place; float2 seen; int which; uint there; float4 sight; };
    static const uint run = 5;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        for (int i = 0; i < run; ++i) {
            const int n = int(at.run) * 5 + i;
            const PosedPoint a = p.skin.at(n - 2);
            if ((n + p.turn.y) % 7 == 0) continue;
            Row row;
            row.place = a.place + p.lift * p.by[n % 20] * a.normal + p.cloth.local(n / 3).place;
            const float3 seen = p.eye.seen(a.place);
            row.seen = seen.xy;
            row.which = n % 3 == 0 ? -n : int(at.runs) + int(p.skin.count);
            const EyeRay ray = p.eye.ray(seen.xy);
            row.sight = float4(ray.towards, dot(cross(a.place - ray.from, ray.towards), 1.0));
            row.there = n % 11 == 5 ? 0u : 1u;
            rows.put(i, row);
        }
    }
};
struct Still : IDataRow {
    struct Params {};
    struct Row { float x; };
    static const uint run = 1;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        Row row = { float(at.run) + 0.5 * random(seed, 1u, int3(int(at.run), 0, 0)) };
        rows.put(row);
    }
};
struct Gaps : IDataRow {
    struct Params {};
    struct Row { float3 place; int nth; };
    static const uint run = 2;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        Rows<Row> other;
        rows = other;  // whatever value of it, a call puts its own rows
        for (int i = 0; i < run; ++i)
            if (at.run != 4321u || i == 0) rows.put(i, { float3(float(at.run), 1.0, 2.0), i });
    }
};
)";

/// A package of nothing but the built types of kInk.
std::shared_ptr<const Package> package_of(const std::vector<std::string>& types) {
  std::vector<std::vector<std::uint8_t>> resources{ir::shader_source_bytes(std::vector<std::pair<std::string, std::string>>{{"ink.slang", kInk}}),
                                                   ir::shader_source_bytes(std::vector<std::pair<std::string, std::string>>{{"palladion/shader.slang", std::string(shaderc::published_module())}})};
  S::ScenePackageT pkg;
  pkg.schema_version = ir::kSchemaVersion;
  pkg.composition = std::make_unique<S::CompositionT>(), pkg.composition->nodes.push_back(std::make_unique<S::NodeT>());
  pkg.baked = std::make_unique<S::BakedT>();
  auto& build = *(pkg.baked->shader_build = std::make_unique<S::ShaderBuildT>());
  build.module_ = std::make_unique<S::ResourceRef>(1), build.generator = std::make_unique<S::Hash256>();
  for (const std::string& type : types) {
    W::RequestT q;
    q.compile = std::make_unique<W::CompileT>();
    q.compile->files.push_back(std::make_unique<W::FileT>());
    q.compile->files[0]->path = "ink.slang", q.compile->files[0]->text = kInk;
    q.compile->type_name = type, q.compile->rows = true, q.compile->metal = true, q.compile->frame_height = 8;
    const auto r = shaderc::Client::shared().ask(q);
    if (!r->compiled) return ADD_FAILURE() << "no answer", nullptr;
    const W::CompiledT& c = *r->compiled;
    for (const auto& m : c.messages) ADD_FAILURE() << m->line << ": " << m->text;
    if (c.codes.size() != 2) return ADD_FAILURE() << type << " has " << c.codes.size() << " codes", nullptr;
    auto& row = *pkg.baked->shaders.emplace_back(std::make_unique<S::BakedShaderT>());
    row.source = std::make_unique<S::ResourceRef>(0), row.type_name = type, row.point = S::ShaderPoint(c.point);
    row.run = c.run, row.operations = c.operations;
    for (const auto& [from, to] : {std::pair{&c.fields, &row.fields}, {&c.outputs, &row.outputs}})
      for (const auto& f : *from) {
        auto& o = *to->emplace_back(std::make_unique<S::ShaderFieldT>());
        o.name = f->name, o.type = S::ShaderFieldType(f->type), o.size = f->size, o.elements = f->elements;
      }
    for (const auto& code : c.codes) {
      S::ShaderBinaryT b;
      b.entry = code->entry, b.code = code->code;
      flatbuffers::FlatBufferBuilder fbb;
      fbb.Finish(S::ShaderBinary::Pack(fbb, &b));
      auto& o = *row.codes.emplace_back(std::make_unique<S::ShaderCodeT>());
      o.kernel = c.kernel, o.target = code->metal ? S::ShaderTarget::Metal : S::ShaderTarget::Spirv, o.code = std::make_unique<S::ResourceRef>(U(resources.size()));
      resources.emplace_back(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    }
  }
  std::vector<std::span<const std::uint8_t>> spans;
  std::vector<ir::Hash> hashes;
  for (const auto& r : resources) {
    auto& e = *pkg.resources.emplace_back(std::make_unique<S::ResourceEntryT>());
    spans.emplace_back(r), hashes.push_back(ir::blake3(r));
    e.hash = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(hashes.back().bytes.data(), 32)), e.size = r.size();
  }
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::ScenePackage::Pack(fbb, &pkg), S::ScenePackageIdentifier());
  ir::Diagnostics d;
  const auto file = ir::serialize_container({fbb.GetBufferPointer(), fbb.GetSize()}, spans, hashes, 0, ir::Hash{});
  const auto container = ir::parse_container(file, ir::Verify::Structure, d);
  for (const ir::Diagnostic& x : d.items()) ADD_FAILURE() << x.message;
  if (!container) return nullptr;
  return Package::open(*container);
}

/// What a run reads: every number of it, laid out as a frame would.
struct Mesh {
  std::vector<float> vertices;     // by the engine's number, kWide floats each
  std::vector<U> engine_of;
  PointsInput input;
  static constexpr U kWide = 9;
};
Mesh mesh(U count, bool turned, double seed) {
  Mesh m;
  m.input.count = count, m.input.stride = 4 * Mesh::kWide;
  for (U k = 0; k < count; ++k) {
    m.engine_of.push_back(turned ? (k * 7 + 3) % count : k);
    for (U c = 0; c < Mesh::kWide; ++c) m.vertices.push_back(float(std::sin(seed + 1.7 * k + 0.9 * c)));
  }
  const double a = 0.6 * seed;
  const float to[12] = {float(std::cos(a)), float(-std::sin(a)), 0, 1.5f, float(std::sin(a)), float(std::cos(a)), 0, -2, 0, 0, 2, 0.25f};
  std::copy_n(to, 12, m.input.to_row);
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) m.input.normal_to_row[3 * r + c] = to[4 * r + c] / (r == 2 ? 4.0f : 1.0f);
  return m;
}
struct Point {
  V place, normal;
};
Point point_of(const Mesh& m, int i, bool own) {
  const U at = m.engine_of[U(std::clamp(i, 0, int(m.input.count) - 1))] * Mesh::kWide;
  Point p, o;
  for (U c = 0; c < 3; ++c) p.place[c] = m.vertices[at + c], p.normal[c] = m.vertices[at + 3 + c];
  if (own) return p;
  double n = 0;
  for (U r = 0; r < 3; ++r) {
    o.place[r] = m.input.to_row[4 * r + 3], o.normal[r] = 0;
    for (U c = 0; c < 3; ++c) o.place[r] += double(m.input.to_row[4 * r + c]) * p.place[c], o.normal[r] += double(m.input.normal_to_row[3 * r + c]) * p.normal[c];
    n += o.normal[r] * o.normal[r];
  }
  for (double& x : o.normal) x /= std::sqrt(n);
  return o;
}

double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V minus(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

struct Eyes {
  EyeInput input;
  bool parallel;
  V x, y, way, from;
  double wide, shift = 0.2;  // the lens stands beside the middle
  V seen(const V& p) const {
    const V q = minus(p, from);
    const double depth = dot(q, way), w = parallel ? 1 : depth;
    return {(wide * dot(q, x) + shift * w) / w, wide * dot(q, y) / w, depth};
  }
};
Eyes eye(bool parallel) {
  Eyes e;
  e.parallel = parallel, e.from = {4, -9, 3}, e.wide = parallel ? 0.2 : 1.8;
  const double r = std::sqrt(4 * 4 + 9 * 9 + 3 * 3);
  e.way = {-4 / r, 9 / r, -3 / r};
  const double s = std::hypot(e.way[0], e.way[1]);
  e.x = {e.way[1] / s, -e.way[0] / s, 0}, e.y = cross(e.x, e.way);
  const auto put = [&](int row, const V& v, double by, double more) {
    for (int c = 0; c < 3; ++c) e.input.projection[4 * row + c] = float(by * v[std::size_t(c)] + (parallel ? 0 : more * e.way[std::size_t(c)]));
    e.input.projection[4 * row + 3] = float(-by * dot(v, e.from) + (parallel ? more : -more * dot(e.way, e.from)));
  };
  put(0, e.x, e.wide, e.shift), put(1, e.y, e.wide, 0), put(2, e.way, 1, 0);
  if (parallel) e.input.projection[15] = 1;
  else put(3, e.way, 1, 0);
  for (int c = 0; c < 3; ++c) e.input.from[c] = float(parallel ? e.way[std::size_t(c)] : e.from[std::size_t(c)]);
  e.input.from[3] = parallel ? 0 : 1;
  return e;
}

/// Runs it, a dispatch for each two of `cuts` that follow one another, and gives the words of the columns.
std::vector<float> ran(gpu::Device& d, const Package& package, RowsRun run, const std::vector<Mesh>& meshes, const EyeInput& eye, const std::vector<float>& numbers,
                       const std::vector<std::array<U, 2>>& columns, const std::vector<RowsColumn>& bounds, std::uint64_t bytes, const std::vector<U>& cuts) {
  const Shader& shader = package.shaders()[run.code];
  const auto pipeline = d.computePipeline(rows_pipeline(shader));
  if (!pipeline) return ADD_FAILURE() << "no pipeline", std::vector<float>();
  enum Slot : U { kOut, kNumbers, kTold, kTables, kMeshes };
  gpu::PassGraph graph;
  std::vector<std::function<void(std::byte*)>> fill;
  const auto stream = [&](const void* data, std::size_t n) {
    graph.slots.push_back({.memory = gpu::Memory::Stream, .key = U(graph.slots.size() + 1), .bytes = std::max<std::size_t>(n, 16), .texture = {}});
    fill.push_back([data, n](std::byte* to) { std::memcpy(to, data, n); });
  };
  graph.slots.push_back({.memory = gpu::Memory::Scratch, .key = 1, .bytes = bytes, .texture = {}});
  stream(numbers.data(), 4 * numbers.size());
  for (const std::uint64_t n : {std::uint64_t(1024), rows_table_bytes(shader)}) {
    graph.slots.push_back({.memory = gpu::Memory::Stream, .key = U(graph.slots.size() + 1), .bytes = n, .texture = {}});
    graph.slots.back().recorded = true;
    fill.push_back({});
  }
  for (const Mesh& m : meshes) stream(m.vertices.data(), 4 * m.vertices.size()), stream(m.engine_of.data(), 4 * m.engine_of.size());
  const U used = U(graph.slots.size());
  for (U i = 0; i < used; ++i) graph.uses.push_back({i, i ? gpu::Access::Read : gpu::Access::Write, gpu::kStageCompute});
  graph.passes = {{gpu::PassKind::Compute, 0, used}, {gpu::PassKind::Copy, used, 2}};
  graph.slots.push_back({.memory = gpu::Memory::Readback, .key = 90, .bytes = bytes, .texture = {}});
  graph.uses.push_back({0, gpu::Access::Read, gpu::kStageCopy});
  graph.uses.push_back({used, gpu::Access::Write, gpu::kStageCopy});
  graph.lists = {{0, 2}}, graph.segments = {{0, 1}};
  const auto frame = tk::admit(d, graph);
  if (!frame) return {};
  for (U i = 1; i < used; ++i)
    if (fill[i - 1]) fill[i - 1](frame->stream(i + 1, graph.slots[i].bytes).bytes.data());
  auto rec = d.record(frame, graph);
  auto* e = rec->list(0)->compute(0);
  if (!e) return ADD_FAILURE() << rec->refusal(), std::vector<float>();
  const std::span<std::byte> told = e->stream(kTold);
  for (std::size_t m = 0; m < meshes.size(); ++m) {
    PointsInput p = meshes[m].input;
    p.positions = e->address(kMeshes + 2 * U(m));
    if (m == 0) p.engine_of = e->address(kMeshes + 1);
    std::memcpy(told.data() + m * sizeof p, &p, sizeof p);
  }
  std::memcpy(told.data() + 512, &eye, sizeof eye);
  std::vector<RowsColumn> to = bounds;
  for (std::size_t k = 0; k < to.size(); ++k)
    if (columns[k][1]) to[k].base = e->address(kOut) + columns[k][0], to[k].stride = columns[k][1];
  run.params = e->address(kNumbers), run.points = meshes.empty() ? 0 : e->address(kTold), run.eye = e->address(kTold) + 512, run.columns = to;
  std::string why;
  EXPECT_TRUE(supported(package, run, &why)) << why;
  for (std::size_t k = 0; k + 1 < cuts.size(); ++k) record(*e, pipeline.get(), package, run, {e->stream(kTables), e->address(kTables)}, cuts[k], cuts[k + 1]);
  e->end();
  EXPECT_TRUE(rec->list(0)->copy(1, 0, 0, bytes)) << rec->refusal();
  EXPECT_TRUE(rec->list(0)->end()) << rec->refusal();
  std::vector<float> out;
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    const auto data = raw->readback(used);
    out.resize(data.size() / 4);
    std::memcpy(out.data(), data.data(), out.size() * 4);
  });
  const gpu::SegmentRef part{rec, 0};
  const auto serial = d.submit({&part, 1});
  if (!serial) return ADD_FAILURE() << rec->refusal(), std::vector<float>();
  EXPECT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
  rec.reset();
  frame->release();
  return out;
}

TEST(RowsGpu, AMakersRowsAreItsRuleHoweverItIsCut) {
  const auto package = package_of({"Ink"});
  ASSERT_TRUE(package);
  ASSERT_EQ(package->shaders().size(), 1u);
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  constexpr U kCalls = 77, kRows = 5 * kCalls;
  const std::vector<Mesh> meshes{mesh(301, true, 1), mesh(40, false, 2.5)};
  std::vector<float> numbers{0.75f, std::bit_cast<float>(3), std::bit_cast<float>(-2), std::bit_cast<float>(9)};
  for (int k = 0; k < 20; ++k) numbers.push_back(float(0.1 * k - 0.4));
  // Two columns lie one in the other's gaps, the rest by themselves.
  const std::vector<std::array<U, 2>> columns{{0, 20}, {12, 20}, {20 * kRows, 8}, {28 * kRows, 4}, {32 * kRows, 16}};
  std::vector<RowsColumn> bounds(5);
  for (RowsColumn& b : bounds)
    for (int c = 0; c < 4; ++c) b.least[c] = -1e6f, b.greatest[c] = 1e6f;
  bounds[0].least[1] = -2, bounds[0].greatest[2] = 0.5f;
  const std::uint64_t bytes = 48 * kRows;
  for (const bool parallel : {false, true}) {
    const Eyes looks = eye(parallel);
    RowsRun run;
    run.rows = kRows, run.seed = 5;
    const auto whole = ran(*d, *package, run, meshes, looks.input, numbers, columns, bounds, bytes, {0, 0});
    ASSERT_EQ(whole.size(), bytes / 4);
    U absent = 0;
    for (U n = 0; n < kRows; ++n) {
      SCOPED_TRACE("row " + std::to_string(n) + (parallel ? " of a parallel view" : ""));
      const float *row = whole.data() + 5 * n, *there = whole.data() + 7 * kRows + n, *sight = whole.data() + 8 * kRows + 4 * n;
      const float which = whole[5 * kRows + 2 * n];
      if ((int(n) - 2) % 7 == 0 || n % 11 == 5) {  // not put, or put as not there
        for (const float x : {row[0], row[1], row[2], row[3], row[4], which, *there, sight[0], sight[1], sight[2], sight[3]}) ASSERT_EQ(x, 0.0f);
        ++absent;
        continue;
      }
      ASSERT_EQ(*there, 1.0f);
      ASSERT_EQ(which, n % 3 == 0 ? -float(n) : float(kCalls + 301));
      const Point a = point_of(meshes[0], int(n) - 2, false), b = point_of(meshes[1], int(n / 3), true);
      for (U c = 0; c < 3; ++c) {
        const double x = a.place[c] + 0.75 * double(numbers[4 + n % 20]) * a.normal[c] + b.place[c];
        ASSERT_NEAR(row[c], std::clamp(x, double(bounds[0].least[c]), double(bounds[0].greatest[c])), 2e-6);
      }
      const V seen = looks.seen(a.place);
      ASSERT_NEAR(row[3], seen[0], 3e-6);
      ASSERT_NEAR(row[4], seen[1], 3e-6);
      V to = looks.way;
      if (!parallel) {
        to = minus(a.place, looks.from);
        const double l = std::sqrt(dot(to, to));
        for (double& x : to) x /= l;
      }
      for (U c = 0; c < 3; ++c) ASSERT_NEAR(sight[c], to[c], 2e-6);
      ASSERT_NEAR(sight[3], 0, 3e-5);  // the line of sight goes through the place
    }
    EXPECT_GT(absent, 50u);
    for (const std::vector<U>& cuts : {std::vector<U>{0, 32, 64, kCalls}, std::vector<U>{0, 1, 2, 50, 51, kCalls}}) {
      const bool all = cuts.size() == 4;  // else nobody wants what is seen
      auto wanted = columns;
      if (!all) wanted[1] = {0, 0};
      const auto parts = ran(*d, *package, run, meshes, looks.input, numbers, wanted, bounds, bytes, cuts);
      ASSERT_EQ(parts.size(), whole.size());
      for (U n = 0; n < kRows; ++n) {
        ASSERT_EQ(std::memcmp(&parts[5 * n], &whole[5 * n], all ? 20 : 12), 0) << n;
        ASSERT_EQ(std::memcmp(&parts[5 * kRows + 2 * n], &whole[5 * kRows + 2 * n], 4), 0) << n;
      }
      EXPECT_EQ(std::memcmp(&parts[7 * kRows], &whole[7 * kRows], 5 * 4 * kRows), 0);
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RowsGpu, OneThatReadsNothingGivesItsRows) {
  const auto package = package_of({"Still"});
  ASSERT_TRUE(package);
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  constexpr U kRows = 33 * 32 * 17;
  std::vector<RowsColumn> bounds(1);
  bounds[0].greatest[0] = 1e6f;
  RowsRun run;
  run.rows = kRows, run.seed = 5;
  const auto all = ran(*d, *package, run, {}, EyeInput{}, {}, {std::array<U, 2>{0, 4}}, bounds, 4 * kRows, {0, 0});
  ASSERT_EQ(all.size(), kRows);
  double sum = 0;
  for (U n = 0; n < kRows; ++n) {
    ASSERT_EQ(std::floor(all[n]), float(n));
    sum += all[n] - float(n);
  }
  EXPECT_NEAR(sum / kRows, 0.25, 0.01);
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RowsGpu, ARowThatNoTryMissedIsStillKnownAsAGap) {
  const auto package = package_of({"Gaps"});  // without a `there`: the build tries some calls and not each
  ASSERT_TRUE(package);
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  constexpr U kRows = 2 * 5000, kGap = 2 * 4321 + 1;
  std::vector<RowsColumn> bounds(2);
  for (RowsColumn& b : bounds)
    for (float& g : b.greatest) g = 1e6f;
  bounds[0].absent = std::numeric_limits<float>::quiet_NaN();
  RowsRun run;
  run.rows = kRows;
  const auto all = ran(*d, *package, run, {}, EyeInput{}, {}, {std::array<U, 2>{0, 12}, std::array<U, 2>{12 * kRows, 4}}, bounds, 16 * kRows, {0, 0});
  ASSERT_EQ(all.size(), 4 * kRows);
  for (U n = 0; n < kRows; ++n) {
    for (U c = 0; c < 3; ++c) ASSERT_EQ(std::isnan(all[3 * n + c]), n == kGap) << n;
    ASSERT_EQ(all[3 * kRows + n], n == kGap ? 0.0f : float(n % 2)) << n;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(Rows, WhatDoesNotFitARunIsNamed) {
  const auto package = package_of({"Ink", "Still"});
  ASSERT_TRUE(package);
  std::vector<RowsColumn> columns(5);
  RowsRun run;
  run.rows = 10, run.params = run.points = run.eye = 16, run.columns = columns;
  const auto why = [&](RowsRun r) {
    std::string s;
    EXPECT_FALSE(supported(*package, r, &s));
    return s;
  };
  std::string none;
  EXPECT_TRUE(supported(*package, run, &none)) << none;
  RowsRun r = run;
  r.rows = 12;
  EXPECT_NE(why(r).find("gives 5 rows at a call, and 12"), std::string::npos);
  r = run, r.points = 0;
  EXPECT_NE(why(r).find("no posed points"), std::string::npos);
  r = run, r.eye = 0;
  EXPECT_NE(why(r).find("no eye"), std::string::npos);
  r = run, r.params = 0;
  EXPECT_NE(why(r).find("no numbers"), std::string::npos);
  r = run, r.columns = std::span(columns).first(4);
  EXPECT_NE(why(r).find("5 columns, and 4"), std::string::npos);
  r = run, r.code = 2;
  EXPECT_NE(why(r).find("not number 2"), std::string::npos);
  std::vector<RowsColumn> narrow = columns;
  narrow[0].base = 64, narrow[0].stride = 8;
  r = run, r.columns = narrow;
  EXPECT_NE(why(r).find("column place"), std::string::npos);
  r = run, r.code = 1, r.columns = std::span(columns).first(1), r.params = r.points = r.eye = 0;
  EXPECT_TRUE(supported(*package, r, &none)) << none;
  // A thousandfold more rows cost a thousandfold more of what a card does at once, and a call no more than it did.
  const auto few = rows_counts(package->shaders()[0], 50), many = rows_counts(package->shaders()[0], 50'000);
  EXPECT_EQ(few[0].total, 10u);
  EXPECT_EQ(many[1].total, 1000 * few[1].total);
  EXPECT_EQ(many[3], few[3]);
}

}  // namespace
}  // namespace palladion::render::package
